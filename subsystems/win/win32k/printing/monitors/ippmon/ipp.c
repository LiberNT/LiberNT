/*
 * PROJECT:     LiberNT Internet Printing Port Monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPP message codec and HTTP transport
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include "retry.h"
#include "pwg.h"

#define IPP_TAG_OPERATION_ATTRIBUTES 0x01
#define IPP_TAG_JOB_ATTRIBUTES 0x02
#define IPP_TAG_END_OF_ATTRIBUTES 0x03
#define IPP_TAG_PRINTER_ATTRIBUTES 0x04
#define IPP_TAG_INTEGER 0x21
#define IPP_TAG_RESOLUTION 0x32
#define IPP_TAG_BOOLEAN 0x22
#define IPP_TAG_ENUM 0x23
#define IPP_TAG_NAME_WITHOUT_LANGUAGE 0x42
#define IPP_TAG_KEYWORD 0x44
#define IPP_TAG_URI 0x45
#define IPP_TAG_CHARSET 0x47
#define IPP_TAG_NATURAL_LANGUAGE 0x48
#define IPP_TAG_MIME_MEDIA_TYPE 0x49

#define IPP_OP_PRINT_JOB 0x0002
#define IPP_OP_CANCEL_JOB 0x0008
#define IPP_OP_GET_JOB_ATTRIBUTES 0x0009
#define IPP_OP_GET_PRINTER_ATTRIBUTES 0x000b

typedef struct _IPP_WRITER
{
    PBYTE Data;
    DWORD Length;
    DWORD Capacity;
    BOOL Failed;
} IPP_WRITER, *PIPP_WRITER;

typedef struct _IPP_VALUE_LIST
{
    PSTR Values;
    DWORD Length;
    DWORD Capacity;
    DWORD Count;
} IPP_VALUE_LIST, *PIPP_VALUE_LIST;

static VOID
IppWriteBytes(PIPP_WRITER Writer, const VOID *Data, DWORD Length)
{
    DWORD Capacity;
    PBYTE NewData;

    if (Writer->Failed)
        return;
    if (Length > 0xffffffff - Writer->Length)
    {
        Writer->Failed = TRUE;
        return;
    }
    if (Writer->Length + Length > Writer->Capacity)
    {
        Capacity = Writer->Capacity ? Writer->Capacity : 1024;
        while (Capacity < Writer->Length + Length)
        {
            if (Capacity > 0x40000000)
            {
                Writer->Failed = TRUE;
                return;
            }
            Capacity *= 2;
        }
        NewData = DllAllocSplMem(Capacity);
        if (!NewData)
        {
            Writer->Failed = TRUE;
            return;
        }
        if (Writer->Data)
        {
            CopyMemory(NewData, Writer->Data, Writer->Length);
            DllFreeSplMem(Writer->Data);
        }
        Writer->Data = NewData;
        Writer->Capacity = Capacity;
    }

    CopyMemory(Writer->Data + Writer->Length, Data, Length);
    Writer->Length += Length;
}

static VOID
IppWriteU8(PIPP_WRITER Writer, BYTE Value)
{
    IppWriteBytes(Writer, &Value, sizeof(Value));
}

static VOID
IppWriteU16(PIPP_WRITER Writer, WORD Value)
{
    BYTE Data[2];

    Data[0] = (BYTE)(Value >> 8);
    Data[1] = (BYTE)Value;
    IppWriteBytes(Writer, Data, sizeof(Data));
}

static VOID
IppWriteU32(PIPP_WRITER Writer, DWORD Value)
{
    BYTE Data[4];

    Data[0] = (BYTE)(Value >> 24);
    Data[1] = (BYTE)(Value >> 16);
    Data[2] = (BYTE)(Value >> 8);
    Data[3] = (BYTE)Value;
    IppWriteBytes(Writer, Data, sizeof(Data));
}

static DWORD
IppAsciiLength(PCSTR Value)
{
    DWORD Length = 0;

    while (Value[Length])
        Length++;
    return Length;
}

static VOID
IppWriteStringAttribute(PIPP_WRITER Writer, BYTE Tag, PCSTR Name, PCSTR Value)
{
    DWORD NameLength = IppAsciiLength(Name);
    DWORD ValueLength = IppAsciiLength(Value);

    if (NameLength > 0x7fff || ValueLength > 0x7fff)
    {
        Writer->Failed = TRUE;
        return;
    }

    IppWriteU8(Writer, Tag);
    IppWriteU16(Writer, (WORD)NameLength);
    IppWriteBytes(Writer, Name, NameLength);
    IppWriteU16(Writer, (WORD)ValueLength);
    IppWriteBytes(Writer, Value, ValueLength);
}

static VOID
IppWriteAdditionalString(PIPP_WRITER Writer, BYTE Tag, PCSTR Value)
{
    DWORD ValueLength = IppAsciiLength(Value);

    if (ValueLength > 0x7fff)
    {
        Writer->Failed = TRUE;
        return;
    }

    IppWriteU8(Writer, Tag);
    IppWriteU16(Writer, 0);
    IppWriteU16(Writer, (WORD)ValueLength);
    IppWriteBytes(Writer, Value, ValueLength);
}

static VOID
IppWriteBooleanAttribute(PIPP_WRITER Writer, PCSTR Name, BOOL Value)
{
    BYTE BooleanValue = Value ? 1 : 0;
    DWORD NameLength = IppAsciiLength(Name);

    IppWriteU8(Writer, IPP_TAG_BOOLEAN);
    IppWriteU16(Writer, (WORD)NameLength);
    IppWriteBytes(Writer, Name, NameLength);
    IppWriteU16(Writer, 1);
    IppWriteBytes(Writer, &BooleanValue, 1);
}

static VOID
IppWriteIntegerAttribute(PIPP_WRITER Writer, PCSTR Name, DWORD Value)
{
    DWORD NameLength = IppAsciiLength(Name);

    IppWriteU8(Writer, IPP_TAG_INTEGER);
    IppWriteU16(Writer, (WORD)NameLength);
    IppWriteBytes(Writer, Name, NameLength);
    IppWriteU16(Writer, 4);
    IppWriteU32(Writer, Value);
}

static DWORD
IppMonWideToUtf8(PCWSTR Wide, PSTR *Utf8)
{
    int Length;

    *Utf8 = NULL;
    Length = WideCharToMultiByte(CP_UTF8, 0, Wide, -1, NULL, 0, NULL, NULL);
    if (Length <= 0)
        return GetLastError();

    *Utf8 = DllAllocSplMem(Length);
    if (!*Utf8)
        return ERROR_NOT_ENOUGH_MEMORY;

    if (!WideCharToMultiByte(CP_UTF8, 0, Wide, -1, *Utf8, Length, NULL, NULL))
    {
        DWORD Error = GetLastError();
        DllFreeSplMem(*Utf8);
        *Utf8 = NULL;
        return Error;
    }

    return ERROR_SUCCESS;
}

static DWORD
IppMonBeginRequest(PIPP_WRITER Writer, WORD OperationId, DWORD RequestId)
{
    ZeroMemory(Writer, sizeof(*Writer));
    IppWriteU8(Writer, 1);
    IppWriteU8(Writer, 1);
    IppWriteU16(Writer, OperationId);
    IppWriteU32(Writer, RequestId);
    IppWriteU8(Writer, IPP_TAG_OPERATION_ATTRIBUTES);
    IppWriteStringAttribute(Writer, IPP_TAG_CHARSET, "attributes-charset", "utf-8");
    IppWriteStringAttribute(Writer, IPP_TAG_NATURAL_LANGUAGE, "attributes-natural-language", "en");
    return Writer->Failed ? ERROR_NOT_ENOUGH_MEMORY : ERROR_SUCCESS;
}

static DWORD
IppMonFinishRequest(PIPP_WRITER Writer, PBYTE *Data, PDWORD Length)
{
    IppWriteU8(Writer, IPP_TAG_END_OF_ATTRIBUTES);
    if (Writer->Failed)
    {
        if (Writer->Data)
            DllFreeSplMem(Writer->Data);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    *Data = Writer->Data;
    *Length = Writer->Length;
    return ERROR_SUCCESS;
}

static DWORD
IppMonBuildGetAttributesRequest(PCSTR PrinterUri, DWORD RequestId, PBYTE *Data, PDWORD Length)
{
    static PCSTR const Requested[] =
    {
        "document-format-supported",
        "pwg-raster-document-resolution-supported",
        "pwg-raster-document-type-supported",
        "pwg-raster-document-sheet-back",
        "sides-supported",
        "pclm-source-resolution-supported",
        "pclm-compression-method-preferred",
        "pclm-strip-height-supported",
        "media-supported",
        "media-default",
        "printer-state-reasons"
    };
    IPP_WRITER Writer;
    DWORD Error;
    DWORD i;

    Error = IppMonBeginRequest(&Writer, IPP_OP_GET_PRINTER_ATTRIBUTES, RequestId);
    if (Error != ERROR_SUCCESS)
        return Error;

    IppWriteStringAttribute(&Writer, IPP_TAG_URI, "printer-uri", PrinterUri);
    IppWriteStringAttribute(&Writer, IPP_TAG_NAME_WITHOUT_LANGUAGE, "requesting-user-name", "SYSTEM");
    IppWriteStringAttribute(&Writer, IPP_TAG_KEYWORD, "requested-attributes", Requested[0]);
    for (i = 1; i < ARRAYSIZE(Requested); i++)
        IppWriteAdditionalString(&Writer, IPP_TAG_KEYWORD, Requested[i]);

    return IppMonFinishRequest(&Writer, Data, Length);
}

static DWORD
IppMonBuildPrintJobRequest(PCSTR PrinterUri, DWORD RequestId, PCSTR JobNameUtf8, PCSTR Format,
                           const PWG_PROFILE *Pwg,
                           PBYTE *Data, PDWORD Length)
{
    IPP_WRITER Writer;
    DWORD Error;

    Error = IppMonBeginRequest(&Writer, IPP_OP_PRINT_JOB, RequestId);
    if (Error != ERROR_SUCCESS)
        return Error;

    IppWriteStringAttribute(&Writer, IPP_TAG_URI, "printer-uri", PrinterUri);
    IppWriteStringAttribute(&Writer, IPP_TAG_NAME_WITHOUT_LANGUAGE, "requesting-user-name", "SYSTEM");
    IppWriteStringAttribute(&Writer, IPP_TAG_NAME_WITHOUT_LANGUAGE, "job-name", JobNameUtf8);
    IppWriteStringAttribute(&Writer, IPP_TAG_MIME_MEDIA_TYPE, "document-format", Format);
    IppWriteBooleanAttribute(&Writer, "ipp-attribute-fidelity", TRUE);
    if (Pwg->Media)
    {
        static PCSTR const Sides[] = {"one-sided", "two-sided-long-edge", "two-sided-short-edge"};
        IppWriteU8(&Writer, IPP_TAG_JOB_ATTRIBUTES);
        IppWriteStringAttribute(&Writer, IPP_TAG_KEYWORD, "media", Pwg->Media);
        IppWriteStringAttribute(&Writer, IPP_TAG_KEYWORD, "sides", Sides[Pwg->Sides]);
    }

    return IppMonFinishRequest(&Writer, Data, Length);
}

static DWORD
IppMonBuildJobOperationRequest(WORD OperationId, PCSTR PrinterUri, DWORD JobId,
                               DWORD RequestId, PBYTE *Data, PDWORD Length)
{
    static PCSTR const Requested[] =
    {
        "job-id",
        "job-state",
        "job-uri"
    };
    IPP_WRITER Writer;
    DWORD Error;
    DWORD i;

    Error = IppMonBeginRequest(&Writer, OperationId, RequestId);
    if (Error != ERROR_SUCCESS)
        return Error;

    /* Target the already configured endpoint because a device-supplied job-uri host need not resolve here. */
    IppWriteStringAttribute(&Writer, IPP_TAG_URI, "printer-uri", PrinterUri);
    IppWriteIntegerAttribute(&Writer, "job-id", JobId);
    IppWriteStringAttribute(&Writer, IPP_TAG_NAME_WITHOUT_LANGUAGE, "requesting-user-name", "SYSTEM");

    if (OperationId == IPP_OP_GET_JOB_ATTRIBUTES)
    {
        IppWriteStringAttribute(&Writer, IPP_TAG_KEYWORD, "requested-attributes", Requested[0]);
        for (i = 1; i < ARRAYSIZE(Requested); i++)
            IppWriteAdditionalString(&Writer, IPP_TAG_KEYWORD, Requested[i]);
    }

    return IppMonFinishRequest(&Writer, Data, Length);
}

static BOOL
IppListAppend(PIPP_VALUE_LIST List, const BYTE *Value, DWORD Length)
{
    DWORD Capacity;
    PSTR NewValues;
    DWORD i;

    if (!Length || Length > 1023)
        return TRUE;

    for (i = 0; i < Length; i++)
    {
        if (Value[i] < 0x20 || Value[i] > 0x7e)
            return TRUE;
    }

    if (List->Length + Length + 1 > List->Capacity)
    {
        Capacity = List->Capacity ? List->Capacity : 256;
        while (Capacity < List->Length + Length + 1)
            Capacity *= 2;
        NewValues = DllAllocSplMem(Capacity);
        if (!NewValues)
            return FALSE;
        if (List->Values)
        {
            CopyMemory(NewValues, List->Values, List->Length);
            DllFreeSplMem(List->Values);
        }
        List->Values = NewValues;
        List->Capacity = Capacity;
    }

    CopyMemory(List->Values + List->Length, Value, Length);
    List->Length += Length;
    List->Values[List->Length++] = 0;
    List->Count++;
    return TRUE;
}

static VOID
IppListFree(PIPP_VALUE_LIST List)
{
    if (List->Values)
        DllFreeSplMem(List->Values);
    ZeroMemory(List, sizeof(*List));
}

static WORD
IppReadU16(const BYTE *Data)
{
    return (WORD)((Data[0] << 8) | Data[1]);
}

static DWORD
IppReadU32(const BYTE *Data)
{
    return ((DWORD)Data[0] << 24) | ((DWORD)Data[1] << 16) | ((DWORD)Data[2] << 8) | Data[3];
}

static PWSTR
IppMonAsciiToWide(PCSTR Value)
{
    DWORD Length = IppAsciiLength(Value);
    PWSTR Wide;
    DWORD i;

    Wide = DllAllocSplMem((Length + 1) * sizeof(WCHAR));
    if (!Wide)
        return NULL;
    for (i = 0; i < Length; i++)
        Wide[i] = (BYTE)Value[i];
    Wide[Length] = 0;
    return Wide;
}

static VOID
IppMonReadPwg(PIPPMON_RESPONSE Response, PCSTR Name, BYTE Tag, const BYTE *Value, WORD Length)
{
    CHAR Keyword[32];
    if (!_stricmp(Name, "pwg-raster-document-resolution-supported") &&
        Tag == IPP_TAG_RESOLUTION && Length == 9 && Value[8] == 3 &&
        IppReadU32(Value) == 300 && IppReadU32(Value + 4) == 300)
        Response->Pwg300 = TRUE;
    if (Tag != IPP_TAG_KEYWORD || Length >= sizeof(Keyword) || memchr(Value, 0, Length))
        return;
    CopyMemory(Keyword, Value, Length);
    Keyword[Length] = 0;
    if (!_stricmp(Name, "pwg-raster-document-type-supported"))
    {
        Response->PwgGray |= !strcmp(Keyword, "sgray_8");
        Response->PwgRgb |= !strcmp(Keyword, "srgb_8");
    }
    else if (!_stricmp(Name, "sides-supported"))
    {
        Response->Simplex |= !strcmp(Keyword, "one-sided");
        Response->LongEdge |= !strcmp(Keyword, "two-sided-long-edge");
        Response->ShortEdge |= !strcmp(Keyword, "two-sided-short-edge");
    }
    else if (!_stricmp(Name, "pwg-raster-document-sheet-back"))
    {
        static PCSTR const Back[] = {"normal", "flipped", "rotated", "manual-tumble"};
        DWORD I;
        for (I = 0; I < ARRAYSIZE(Back); ++I)
            if (!strcmp(Keyword, Back[I]))
            {
                Response->Back = I;
                Response->HaveBack = TRUE;
            }
    }
}

static DWORD
IppMonParseResponse(const BYTE *Data, DWORD Length, PIPPMON_RESPONSE Response)
{
    DWORD Position;
    DWORD CurrentGroup = 0;
    BOOL Ended = FALSE;
    CHAR CurrentName[128];
    DWORD CurrentNameLength = 0;
    IPP_VALUE_LIST Formats = {0};
    IPP_VALUE_LIST Media = {0};
    IPP_VALUE_LIST Reasons = {0};

    ZeroMemory(Response, sizeof(*Response));
    ZeroMemory(CurrentName, sizeof(CurrentName));

    if (Length < 8 || Data[0] != 1 || Data[1] > 1)
        return ERROR_INVALID_DATA;

    Response->StatusCode = IppReadU16(Data + 2);
    Response->RequestId = IppReadU32(Data + 4);
    Position = 8;

    while (Position < Length)
    {
        BYTE Tag = Data[Position++];
        DWORD NameLength;
        DWORD ValueLength;
        const BYTE *Name;
        const BYTE *Value;

        if (Tag == IPP_TAG_END_OF_ATTRIBUTES)
        {
            Ended = TRUE;
            break;
        }
        if (Tag < 0x10)
        {
            CurrentGroup = Tag;
            CurrentNameLength = 0;
            continue;
        }
        if (Position + 2 > Length)
            goto Invalid;
        NameLength = IppReadU16(Data + Position);
        Position += 2;
        if (NameLength > Length - Position || Position + NameLength + 2 > Length)
            goto Invalid;
        Name = Data + Position;
        Position += NameLength;
        ValueLength = IppReadU16(Data + Position);
        Position += 2;
        if (ValueLength > Length - Position)
            goto Invalid;
        Value = Data + Position;
        Position += ValueLength;

        if (NameLength)
        {
            if (memchr(Name, 0, NameLength))
                goto Invalid;
            CurrentNameLength = min(NameLength, sizeof(CurrentName) - 1);
            CopyMemory(CurrentName, Name, CurrentNameLength);
            CurrentName[CurrentNameLength] = 0;
        }
        else if (!CurrentNameLength)
        {
            continue;
        }

        if (CurrentGroup == IPP_TAG_PRINTER_ATTRIBUTES)
        {
            IppMonReadPwg(Response, CurrentName, Tag, Value, ValueLength);
            if (!_stricmp(CurrentName, "pclm-source-resolution-supported") &&
                Tag == IPP_TAG_RESOLUTION && ValueLength == 9 && Value[8] == 3 &&
                IppReadU32(Value) == 600 && IppReadU32(Value + 4) == 600)
                Response->Pclm600 = TRUE;
            if (!_stricmp(CurrentName, "pclm-compression-method-preferred") &&
                Tag == IPP_TAG_KEYWORD && ValueLength == 3 && !_strnicmp((PCSTR)Value, "rle", 3))
                Response->PclmRle = TRUE;
            if (!_stricmp(CurrentName, "pclm-strip-height-supported") &&
                Tag == IPP_TAG_INTEGER && ValueLength == 4)
            {
                if (IppReadU32(Value) == 64)
                    Response->Pclm64 = TRUE;
                if (IppReadU32(Value) == 128)
                    Response->Pclm128 = TRUE;
            }
            if (Tag == IPP_TAG_MIME_MEDIA_TYPE && !_stricmp(CurrentName, "document-format-supported") &&
                !IppListAppend(&Formats, Value, ValueLength))
                goto NoMemory;
            if (!_stricmp(CurrentName, "media-default") && ValueLength < sizeof(Response->DefaultMedia))
            {
                CopyMemory(Response->DefaultMedia, Value, ValueLength);
                Response->DefaultMedia[ValueLength] = 0;
            }
            if (Tag == IPP_TAG_KEYWORD && !_stricmp(CurrentName, "media-supported") &&
                !IppListAppend(&Media, Value, ValueLength))
                goto NoMemory;
            if (!_stricmp(CurrentName, "printer-state-reasons") &&
                !IppListAppend(&Reasons, Value, ValueLength))
                goto NoMemory;
        }
        else if (CurrentGroup == IPP_TAG_JOB_ATTRIBUTES)
        {
            if (!_stricmp(CurrentName, "job-id") && Tag == IPP_TAG_INTEGER && ValueLength == 4)
                Response->JobId = IppReadU32(Value);
            else if (!_stricmp(CurrentName, "job-state") && Tag == IPP_TAG_ENUM && ValueLength == 4)
                Response->JobState = IppReadU32(Value);
            else if (!_stricmp(CurrentName, "job-uri") && Tag == IPP_TAG_URI && ValueLength &&
                     ValueLength <= IPPMON_URI_VALUE_MAX)
            {
                CHAR JobUri[IPPMON_URI_VALUE_MAX + 1];

                CopyMemory(JobUri, Value, ValueLength);
                JobUri[ValueLength] = 0;
                if (!Response->JobUri)
                    Response->JobUri = IppMonAsciiToWide(JobUri);
            }
        }
    }

    if (!Ended)
        goto Invalid;

    Response->DocumentFormats = Formats.Values;
    Response->DocumentFormatCount = Formats.Count;
    Response->MediaSupported = Media.Values;
    Response->MediaSupportedCount = Media.Count;
    Response->PrinterStateReasons = Reasons.Values;
    Response->PrinterStateReasonCount = Reasons.Count;
    return ERROR_SUCCESS;

NoMemory:
    IppListFree(&Formats);
    IppListFree(&Media);
    IppListFree(&Reasons);
    IppMonFreeResponse(Response);
    return ERROR_NOT_ENOUGH_MEMORY;

Invalid:
    IppListFree(&Formats);
    IppListFree(&Media);
    IppListFree(&Reasons);
    IppMonFreeResponse(Response);
    return ERROR_INVALID_DATA;
}

VOID
IppMonFreeResponse(PIPPMON_RESPONSE Response)
{
    if (!Response)
        return;
    if (Response->DocumentFormats)
        DllFreeSplMem(Response->DocumentFormats);
    if (Response->MediaSupported)
        DllFreeSplMem(Response->MediaSupported);
    if (Response->PrinterStateReasons)
        DllFreeSplMem(Response->PrinterStateReasons);
    if (Response->JobUri)
        DllFreeSplMem(Response->JobUri);
    ZeroMemory(Response, sizeof(*Response));
}

static BOOL
IppMonIsAsciiUri(PCWSTR Uri)
{
    DWORD i;

    for (i = 0; Uri[i]; i++)
    {
        if (Uri[i] >= 0x7f || Uri[i] <= 0x20)
            return FALSE;
    }
    return TRUE;
}

static WCHAR
IppLowerAscii(WCHAR Character)
{
    if (Character >= L'A' && Character <= L'Z')
        return Character - L'A' + L'a';
    return Character;
}

static BOOL
IppSchemeMatches(PCWSTR Uri, PCWSTR Scheme)
{
    DWORD i;

    for (i = 0; Scheme[i]; i++)
    {
        if (IppLowerAscii(Uri[i]) != Scheme[i])
            return FALSE;
    }
    return TRUE;
}

DWORD
IppMonParseUri(PCWSTR Uri, PIPPMON_ENDPOINT_ADDRESS Address)
{
    DWORD Length;
    DWORD AuthorityStart;
    DWORD AuthorityEnd;
    DWORD HostStart;
    DWORD HostEnd;
    DWORD PortStart = 0;
    DWORD PortEnd = 0;
    DWORD PathStart;
    DWORD i;
    DWORD Port = 631;
    BOOL Secure;
    WCHAR Canonical[IPPMON_URI_CHARS];

    ZeroMemory(Address, sizeof(*Address));

    if (!Uri)
        return ERROR_INVALID_PARAMETER;
    Length = wcslen(Uri);
    if (!Length || Length >= IPPMON_URI_CHARS || !IppMonIsAsciiUri(Uri))
        return ERROR_INVALID_NAME;

    if (IppSchemeMatches(Uri, L"ipps"))
        Secure = TRUE;
    else if (IppSchemeMatches(Uri, L"ipp"))
        Secure = FALSE;
    else
        return ERROR_INVALID_NAME;

    AuthorityStart = Secure ? 7 : 6;
    if (Length <= AuthorityStart || Uri[Secure ? 4 : 3] != L':' ||
        Uri[AuthorityStart - 2] != L'/' || Uri[AuthorityStart - 1] != L'/')
        return ERROR_INVALID_NAME;

    for (AuthorityEnd = AuthorityStart; AuthorityEnd < Length; AuthorityEnd++)
    {
        if (Uri[AuthorityEnd] == L'/')
            break;
        if (Uri[AuthorityEnd] == L'?' || Uri[AuthorityEnd] == L'#')
            return ERROR_INVALID_NAME;
    }

    if (AuthorityEnd == AuthorityStart)
        return ERROR_INVALID_NAME;

    if (Uri[AuthorityStart] == L'[')
    {
        HostStart = AuthorityStart + 1;
        for (HostEnd = HostStart; HostEnd < AuthorityEnd && Uri[HostEnd] != L']'; HostEnd++)
            ;
        if (HostEnd == AuthorityEnd || HostEnd == HostStart)
            return ERROR_INVALID_NAME;
        if (HostEnd + 1 < AuthorityEnd)
        {
            if (Uri[HostEnd + 1] != L':')
                return ERROR_INVALID_NAME;
            PortStart = HostEnd + 2;
            PortEnd = AuthorityEnd;
        }
    }
    else
    {
        DWORD Colon = 0;
        DWORD ColonCount = 0;

        for (i = AuthorityStart; i < AuthorityEnd; i++)
        {
            if (Uri[i] == L':')
            {
                Colon = i;
                ColonCount++;
            }
            if (Uri[i] == L'@')
                return ERROR_INVALID_NAME;
        }
        if (ColonCount > 1)
            return ERROR_INVALID_NAME;
        if (ColonCount)
        {
            HostEnd = Colon;
            PortStart = Colon + 1;
            PortEnd = AuthorityEnd;
        }
        else
        {
            HostEnd = AuthorityEnd;
        }
        HostStart = AuthorityStart;
    }

    if (!HostEnd || HostEnd <= HostStart || HostEnd - HostStart >= ARRAYSIZE(Address->HostName))
        return ERROR_INVALID_NAME;

    if (PortStart)
    {
        DWORD Value = 0;

        if (PortEnd == PortStart)
            return ERROR_INVALID_NAME;
        for (i = PortStart; i < PortEnd; i++)
        {
            if (Uri[i] < L'0' || Uri[i] > L'9')
                return ERROR_INVALID_NAME;
            Value = Value * 10 + Uri[i] - L'0';
            if (Value > 65535)
                return ERROR_INVALID_NAME;
        }
        if (!Value)
            return ERROR_INVALID_NAME;
        Port = Value;
    }

    for (i = HostStart; i < HostEnd; i++)
    {
        if (Uri[i] <= 0x20 || Uri[i] == 0x7f || Uri[i] == L'/')
            return ERROR_INVALID_NAME;
        Address->HostName[i - HostStart] = Uri[i];
    }
    Address->HostName[HostEnd - HostStart] = 0;

    PathStart = AuthorityEnd;
    if (PathStart == Length)
    {
        Address->ObjectPath[0] = L'/';
        Address->ObjectPath[1] = 0;
    }
    else
    {
        DWORD PathLength = Length - PathStart;

        if (PathLength >= ARRAYSIZE(Address->ObjectPath))
            return ERROR_INVALID_NAME;
        for (i = PathStart; i < Length; i++)
        {
            if (Uri[i] == L'?' || Uri[i] == L'#')
                return ERROR_INVALID_NAME;
        }
        CopyMemory(Address->ObjectPath, Uri + PathStart, PathLength * sizeof(WCHAR));
        Address->ObjectPath[PathLength] = 0;
    }

    if (Length >= ARRAYSIZE(Canonical))
        return ERROR_INVALID_NAME;
    for (i = 0; i < Length; i++)
    {
        WCHAR Character = Uri[i];
        if (i < (DWORD)(Secure ? 7 : 6) || (i >= HostStart && i < HostEnd))
            Character = IppLowerAscii(Character);
        Canonical[i] = (CHAR)Character;
    }
    Canonical[Length] = 0;
    for (i = 0; i < Length; i++)
        Address->PrinterUriA[i] = (CHAR)Canonical[i];
    Address->PrinterUriA[Length] = 0;

    Address->Port = (INTERNET_PORT)Port;
    Address->Secure = Secure;
    return ERROR_SUCCESS;
}

static BOOL
IppMonJobStopRequested(PIPPMON_PORT Port)
{
    DWORD Status;

    if (!Port || !IppMonGetJobStatus(Port->Printer, Port->JobId, &Status))
        return FALSE;

    /* JOB_STATUS_PRINTED is the legacy JOB_CONTROL_CANCEL form in the local spooler. */
    return (Status & (JOB_STATUS_DELETING | JOB_STATUS_DELETED |
                      JOB_STATUS_PRINTED)) != 0;
}

static BOOL
IppMonValidIppContentType(PCWSTR ContentType)
{
    static WCHAR Expected[] = L"application/ipp";
    DWORD Length = ARRAYSIZE(Expected) - 1;

    if (_wcsnicmp(ContentType, Expected, Length))
        return FALSE;
    return !ContentType[Length] || ContentType[Length] == L';' ||
           ContentType[Length] == L' ' || ContentType[Length] == L'\t';
}

typedef struct _IPPMON_ASYNC_HTTP
{
    CRITICAL_SECTION Section;
    HANDLE CompletionEvent;
    HANDLE ClosingEvent;
    HINTERNET Request;
    BOOL OperationPending;
    BOOL CancelCloseRequested;
    BOOL RequestCloseIssued;
    BOOL CallbackArmed;
    DWORD OperationError;
    DWORD OperationBytes;
    DWORD IoResult;
} IPPMON_ASYNC_HTTP, *PIPPMON_ASYNC_HTTP;

static VOID
IppMonAsyncComplete(PIPPMON_ASYNC_HTTP Async, DWORD Error, DWORD Bytes)
{
    BOOL Signal = FALSE;

    EnterCriticalSection(&Async->Section);
    if (Async->OperationPending)
    {
        Async->OperationPending = FALSE;
        Async->OperationError = Error;
        Async->OperationBytes = Bytes;
        Signal = TRUE;
    }
    LeaveCriticalSection(&Async->Section);

    if (Signal)
        SetEvent(Async->CompletionEvent);
}

static VOID CALLBACK
IppMonHttpCallback(HINTERNET Internet, DWORD_PTR Context, DWORD InternetStatus,
                   PVOID StatusInformation, DWORD StatusInformationLength)
{
    PIPPMON_ASYNC_HTTP Async = (PIPPMON_ASYNC_HTTP)Context;

    UNREFERENCED_PARAMETER(Internet);

    switch (InternetStatus)
    {
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
            IppMonAsyncComplete(Async, ERROR_SUCCESS, 0);
            break;

        case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE:
            IppMonAsyncComplete(Async, ERROR_SUCCESS,
                                StatusInformation && StatusInformationLength >= sizeof(DWORD) ?
                                *(PDWORD)StatusInformation : 0);
            break;

        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
            IppMonAsyncComplete(Async, ERROR_SUCCESS, StatusInformationLength);
            break;

        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        {
            PWINHTTP_ASYNC_RESULT Result = (PWINHTTP_ASYNC_RESULT)StatusInformation;
            DWORD Error = ERROR_WINHTTP_CONNECTION_ERROR;

            if (Result && StatusInformationLength >= sizeof(*Result) && Result->dwError)
                Error = Result->dwError;
            IppMonAsyncComplete(Async, Error, 0);
            break;
        }

        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
            SetEvent(Async->ClosingEvent);
            break;

        default:
            break;
    }
}

static DWORD
IppMonAsyncInitialize(PIPPMON_ASYNC_HTTP Async)
{
    DWORD Error = ERROR_SUCCESS;

    ZeroMemory(Async, sizeof(*Async));
    InitializeCriticalSection(&Async->Section);
    Async->CompletionEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    Async->ClosingEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!Async->CompletionEvent || !Async->ClosingEvent)
    {
        Error = GetLastError();
        if (Async->CompletionEvent)
            CloseHandle(Async->CompletionEvent);
        if (Async->ClosingEvent)
            CloseHandle(Async->ClosingEvent);
        DeleteCriticalSection(&Async->Section);
    }
    return Error;
}

static VOID
IppMonAsyncUninitialize(PIPPMON_ASYNC_HTTP Async)
{
    CloseHandle(Async->CompletionEvent);
    CloseHandle(Async->ClosingEvent);
    DeleteCriticalSection(&Async->Section);
}

static VOID
IppMonAsyncBeginOperation(PIPPMON_ASYNC_HTTP Async)
{
    ResetEvent(Async->CompletionEvent);

    EnterCriticalSection(&Async->Section);
    Async->OperationPending = TRUE;
    Async->OperationError = ERROR_SUCCESS;
    Async->OperationBytes = 0;
    Async->IoResult = 0;
    LeaveCriticalSection(&Async->Section);
}

static DWORD
IppMonAsyncFailOperation(PIPPMON_ASYNC_HTTP Async, DWORD Error)
{
    EnterCriticalSection(&Async->Section);
    Async->OperationPending = FALSE;
    LeaveCriticalSection(&Async->Section);
    return Error;
}

static DWORD
IppMonAsyncWaitOperation(PIPPMON_ASYNC_HTTP Async, PIPPMON_PORT Port,
                         BOOL AbortOnStop, PDWORD BytesTransferred)
{
    for (;;)
    {
        DWORD Error;
        DWORD Bytes;
        BOOL Pending;

        EnterCriticalSection(&Async->Section);
        Pending = Async->OperationPending;
        Error = Async->OperationError;
        Bytes = Async->OperationBytes;
        LeaveCriticalSection(&Async->Section);

        if (!Pending)
        {
            if (Async->CancelCloseRequested)
                return ERROR_PRINT_CANCELLED;
            if (BytesTransferred)
                *BytesTransferred = Bytes;
            return Error;
        }

        if (AbortOnStop && Port && !Async->CancelCloseRequested && IppMonJobStopRequested(Port))
        {
            Async->CancelCloseRequested = TRUE;
            if (!Async->RequestCloseIssued)
            {
                if (WinHttpCloseHandle(Async->Request))
                    Async->RequestCloseIssued = TRUE;
                else
                    ERR("Failed to close cancelled HTTP request, error %lu\n", GetLastError());
            }
        }

        WaitForSingleObject(Async->CompletionEvent, 20);
    }
}

static DWORD
IppMonAsyncSendRequest(PIPPMON_ASYNC_HTTP Async, HINTERNET Request, PCWSTR Headers,
                       DWORD HeadersLength, DWORD TotalLength, PIPPMON_PORT Port)
{
    IppMonAsyncBeginOperation(Async);
    if (!WinHttpSendRequest(Request, Headers, HeadersLength, WINHTTP_NO_REQUEST_DATA, 0,
                            TotalLength, 0))
    {
        return IppMonAsyncFailOperation(Async, GetLastError());
    }
    return IppMonAsyncWaitOperation(Async, Port, TRUE, NULL);
}

static DWORD
IppMonAsyncWriteData(PIPPMON_ASYNC_HTTP Async, HINTERNET Request, const BYTE *Data,
                     DWORD Length, PIPPMON_PORT Port, PDWORD Written)
{
    *Written = 0;
    IppMonAsyncBeginOperation(Async);
    if (!WinHttpWriteData(Request, Data, Length, &Async->IoResult))
    {
        return IppMonAsyncFailOperation(Async, GetLastError());
    }
    return IppMonAsyncWaitOperation(Async, Port, TRUE, Written);
}

static DWORD
IppMonAsyncWriteAll(PIPPMON_ASYNC_HTTP Async, HINTERNET Request, const BYTE *Data,
                    DWORD Length, PIPPMON_PORT Port, PDWORD WrittenTotal)
{
    DWORD Written;

    *WrittenTotal = 0;
    while (*WrittenTotal < Length)
    {
        DWORD Error = IppMonAsyncWriteData(Async, Request, Data + *WrittenTotal,
                                           Length - *WrittenTotal, Port, &Written);
        if (Error != ERROR_SUCCESS)
            return Error;
        if (!Written)
            return ERROR_WRITE_FAULT;
        *WrittenTotal += Written;
    }

    return ERROR_SUCCESS;
}

static DWORD
IppMonAsyncReceiveResponse(PIPPMON_ASYNC_HTTP Async, HINTERNET Request)
{
    IppMonAsyncBeginOperation(Async);
    if (!WinHttpReceiveResponse(Request, NULL))
    {
        return IppMonAsyncFailOperation(Async, GetLastError());
    }

    /* Once the complete body has been written, the response is the only way to
     * learn the remote job identity. Keep waiting for it even if the local job
     * is cancelled here; the caller uses the returned job-id to send Cancel-Job. */
    return IppMonAsyncWaitOperation(Async, NULL, FALSE, NULL);
}

static DWORD
IppMonAsyncReadData(PIPPMON_ASYNC_HTTP Async, HINTERNET Request, PBYTE Buffer,
                    DWORD Length, PDWORD Read)
{
    *Read = 0;
    IppMonAsyncBeginOperation(Async);
    if (!WinHttpReadData(Request, Buffer, Length, &Async->IoResult))
    {
        return IppMonAsyncFailOperation(Async, GetLastError());
    }
    return IppMonAsyncWaitOperation(Async, NULL, FALSE, Read);
}

static VOID
IppMonAsyncCloseRequest(PIPPMON_ASYNC_HTTP Async)
{
    BOOL CloseResult = TRUE;

    if (!Async->Request)
        return;

    if (!Async->RequestCloseIssued)
    {
        CloseResult = WinHttpCloseHandle(Async->Request);
        if (CloseResult)
            Async->RequestCloseIssued = TRUE;
        else
            ERR("Failed to close HTTP request, error %lu\n", GetLastError());
    }

    if (Async->RequestCloseIssued && CloseResult && Async->CallbackArmed)
        WaitForSingleObject(Async->ClosingEvent, INFINITE);
    Async->Request = NULL;
}

static DWORD
IppMonSendRequest(PIPPMON_HANDLE Monitor, PIPPMON_ENDPOINT_ADDRESS Address,
                  DWORD Timeout, const BYTE *Prefix, DWORD PrefixLength,
                  HANDLE DocumentFile, ULONGLONG DocumentSize,
                  PIPPMON_PORT Port, PBYTE *ResponseData, PDWORD ResponseLength)
{
    static PCWSTR AcceptTypes[] = { L"application/ipp", NULL };
    static WCHAR Headers[] = L"Content-Type: application/ipp\r\n";
    HINTERNET Connect = NULL;
    HINTERNET Request = NULL;
    IPPMON_ASYNC_HTTP Async;
    DWORD_PTR Context;
    DWORD Error;
    DWORD TotalLength;
    DWORD Written;
    DWORD Status = 0;
    DWORD StatusSize = sizeof(Status);
    WCHAR ContentType[128];
    DWORD ContentTypeSize = sizeof(ContentType);
    PBYTE Response = NULL;
    DWORD Length = 0;
    DWORD Capacity = 8192;
    ULONGLONG TotalSize;
    LARGE_INTEGER Zero;

    *ResponseData = NULL;
    *ResponseLength = 0;

    TotalSize = PrefixLength + DocumentSize;
    if (TotalSize > 0xffffffff)
        return ERROR_INSUFFICIENT_BUFFER;
    TotalLength = (DWORD)TotalSize;

    if (Port && IppMonJobStopRequested(Port))
        return ERROR_PRINT_CANCELLED;

    Error = IppMonAsyncInitialize(&Async);
    if (Error != ERROR_SUCCESS)
        return Error;

    Connect = WinHttpConnect(Monitor->HttpSession, Address->HostName, Address->Port, 0);
    if (!Connect)
    {
        Error = GetLastError();
        goto Done;
    }

    Request = WinHttpOpenRequest(Connect, L"POST", Address->ObjectPath, NULL,
                                 WINHTTP_NO_REFERER, AcceptTypes,
                                 Address->Secure ? WINHTTP_FLAG_SECURE : 0);
    if (!Request)
    {
        Error = GetLastError();
        goto Done;
    }
    Async.Request = Request;

    Context = (DWORD_PTR)&Async;
    if (!WinHttpSetOption(Request, WINHTTP_OPTION_CONTEXT_VALUE, &Context, sizeof(Context)))
    {
        Error = GetLastError();
        goto Done;
    }
    if (WinHttpSetStatusCallback(Request, IppMonHttpCallback,
                                 WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS |
                                 WINHTTP_CALLBACK_FLAG_HANDLES, 0) == WINHTTP_INVALID_STATUS_CALLBACK)
    {
        Error = GetLastError();
        goto Done;
    }
    Async.CallbackArmed = TRUE;

    /* WinHttpSetTimeouts alone can leave the longer response-header
     * timeout in effect when the printer accepts the upload but goes silent. */
    if (!WinHttpSetTimeouts(Request, Timeout, Timeout, Timeout, Timeout) ||
        !WinHttpSetOption(Request, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &Timeout, sizeof(Timeout)))
    {
        Error = GetLastError();
        goto Done;
    }

    Error = IppMonAsyncSendRequest(&Async, Request, Headers, (DWORD)-1, TotalLength, Port);
    if (Error != ERROR_SUCCESS)
        goto Done;

    Error = IppMonAsyncWriteAll(&Async, Request, Prefix, PrefixLength, Port, &Written);
    if (Error != ERROR_SUCCESS)
        goto Done;

    if (DocumentFile != INVALID_HANDLE_VALUE && DocumentSize)
    {
        BYTE Buffer[65536];
        ULONGLONG Remaining = DocumentSize;

        Zero.QuadPart = 0;
        if (!SetFilePointerEx(DocumentFile, Zero, NULL, FILE_BEGIN))
        {
            Error = GetLastError();
            goto Done;
        }

        while (Remaining)
        {
            DWORD ToRead = (DWORD)min(Remaining, (ULONGLONG)sizeof(Buffer));
            DWORD Read;
            DWORD WrittenTotal;

            if (Port && IppMonJobStopRequested(Port))
            {
                Error = ERROR_PRINT_CANCELLED;
                goto Done;
            }

            if (!ReadFile(DocumentFile, Buffer, ToRead, &Read, NULL))
            {
                Error = GetLastError();
                goto Done;
            }
            if (Read != ToRead)
            {
                Error = ERROR_READ_FAULT;
                goto Done;
            }
            Error = IppMonAsyncWriteAll(&Async, Request, Buffer, Read, Port, &WrittenTotal);
            if (Error != ERROR_SUCCESS)
                goto Done;
            Remaining -= Read;
        }
    }

    Error = IppMonAsyncReceiveResponse(&Async, Request);
    if (Error != ERROR_SUCCESS)
        goto Done;

    if (!WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             NULL, &Status, &StatusSize, NULL))
    {
        Error = GetLastError();
        goto Done;
    }
    if (Status != HTTP_STATUS_OK)
    {
        if (Status == HTTP_STATUS_NOT_FOUND)
            Error = ERROR_PRINTER_NOT_FOUND;
        else if (Status == HTTP_STATUS_DENIED || Status == HTTP_STATUS_FORBIDDEN)
            Error = ERROR_ACCESS_DENIED;
        else
            Error = ERROR_WINHTTP_INVALID_SERVER_RESPONSE;
        goto Done;
    }

    if (!WinHttpQueryHeaders(Request, WINHTTP_QUERY_CONTENT_TYPE, NULL, ContentType,
                             &ContentTypeSize, NULL) ||
        !IppMonValidIppContentType(ContentType))
    {
        Error = ERROR_WINHTTP_INVALID_SERVER_RESPONSE;
        goto Done;
    }

    Response = DllAllocSplMem(Capacity);
    if (!Response)
    {
        Error = ERROR_NOT_ENOUGH_MEMORY;
        goto Done;
    }

    for (;;)
    {
        DWORD Read = 0;
        DWORD Available;

        if (Length == Capacity)
        {
            PBYTE NewResponse;

            if (Capacity >= IPPMON_RESPONSE_MAX_BYTES)
            {
                Error = ERROR_WINHTTP_INVALID_SERVER_RESPONSE;
                goto Done;
            }
            Capacity *= 2;
            NewResponse = DllAllocSplMem(Capacity);
            if (!NewResponse)
            {
                Error = ERROR_NOT_ENOUGH_MEMORY;
                goto Done;
            }
            CopyMemory(NewResponse, Response, Length);
            DllFreeSplMem(Response);
            Response = NewResponse;
        }

        Available = min(Capacity - Length, 16384);
        Error = IppMonAsyncReadData(&Async, Request, Response + Length, Available, &Read);
        if (Error != ERROR_SUCCESS)
            goto Done;
        if (!Read)
            break;
        Length += Read;
    }

    *ResponseData = Response;
    *ResponseLength = Length;
    Response = NULL;

Done:
    if (Response)
        DllFreeSplMem(Response);
    IppMonAsyncCloseRequest(&Async);
    if (Connect)
        WinHttpCloseHandle(Connect);
    IppMonAsyncUninitialize(&Async);
    return Error;
}

DWORD
IppMonNextRequestId(PIPPMON_HANDLE Monitor)
{
    LONG OldValue;
    LONG NewValue;

    do
    {
        OldValue = Monitor->RequestId;
        NewValue = OldValue >= 0x7ffffffe || OldValue < 0 ? 1 : OldValue + 1;
    } while (InterlockedCompareExchange(&Monitor->RequestId, NewValue, OldValue) != OldValue);

    return (DWORD)NewValue;
}

static DWORD
IppStatusToError(DWORD StatusCode)
{
    if (StatusCode < 0x0100)
        return ERROR_SUCCESS;

    switch (StatusCode)
    {
        case 0x0401:
        case 0x0402:
        case 0x0403:
            return ERROR_ACCESS_DENIED;
        case 0x0405:
            return ERROR_TIMEOUT;
        case 0x0406:
            return ERROR_PRINTER_NOT_FOUND;
        case 0x040a:
        case 0x040b:
        case 0x040f:
            return ERROR_UNSUPPORTED_TYPE;
        case 0x0502:
        case 0x0505:
            return ERROR_DEVICE_NOT_CONNECTED;
        default:
            return ERROR_IO_DEVICE;
    }
}

static DWORD
IppMonExchange(PIPPMON_HANDLE Monitor, PIPPMON_ENDPOINT_ADDRESS Address,
               PBYTE Request, DWORD RequestLength, DWORD RequestId,
               DWORD Timeout, HANDLE DocumentFile, ULONGLONG DocumentSize,
               PIPPMON_PORT Port, PIPPMON_RESPONSE Response)
{
    PBYTE ResponseData = NULL;
    DWORD ResponseLength = 0;
    DWORD Error;

    Error = IppMonSendRequest(Monitor, Address, Timeout, Request, RequestLength,
                              DocumentFile, DocumentSize, Port, &ResponseData, &ResponseLength);
    if (Error == ERROR_SUCCESS)
    {
        Error = IppMonParseResponse(ResponseData, ResponseLength, Response);
        if (Error == ERROR_SUCCESS && Response->RequestId != RequestId)
        {
            IppMonFreeResponse(Response);
            Error = ERROR_INVALID_DATA;
        }
    }

    if (ResponseData)
        DllFreeSplMem(ResponseData);
    return Error;
}

DWORD
IppMonProbeEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PrinterUri, PIPPMON_RESPONSE Response)
{
    IPPMON_ENDPOINT_ADDRESS Address;
    PBYTE Request = NULL;
    DWORD RequestLength = 0;
    DWORD RequestId;
    DWORD Error;

    Error = IppMonParseUri(PrinterUri, &Address);
    if (Error != ERROR_SUCCESS)
        return Error;

    RequestId = IppMonNextRequestId(Monitor);
    Error = IppMonBuildGetAttributesRequest(Address.PrinterUriA, RequestId, &Request, &RequestLength);
    if (Error == ERROR_SUCCESS)
        Error = IppMonExchange(Monitor, &Address, Request, RequestLength, RequestId,
                               IPPMON_PROBE_TIMEOUT_MS, INVALID_HANDLE_VALUE, 0, NULL, Response);

    if (Request)
        DllFreeSplMem(Request);
    if (Error == ERROR_SUCCESS)
        Error = IppStatusToError(Response->StatusCode);
    return Error;
}

static DWORD
IppMonJobOperation(PIPPMON_HANDLE Monitor, PIPPMON_ENDPOINT_ADDRESS Address,
                   WORD OperationId, DWORD JobId, PIPPMON_RESPONSE Response)
{
    PBYTE Request = NULL;
    DWORD RequestLength = 0;
    DWORD RequestId;
    DWORD Error;

    if (!JobId)
        return ERROR_INVALID_PARAMETER;

    RequestId = IppMonNextRequestId(Monitor);
    Error = IppMonBuildJobOperationRequest(OperationId, Address->PrinterUriA, JobId,
                                           RequestId, &Request, &RequestLength);
    if (Error == ERROR_SUCCESS)
    {
        Error = IppMonExchange(Monitor, Address, Request, RequestLength, RequestId,
                               IPPMON_JOB_TIMEOUT_MS, INVALID_HANDLE_VALUE, 0, NULL, Response);
    }

    if (Request)
        DllFreeSplMem(Request);
    if (Error == ERROR_SUCCESS)
        Error = IppStatusToError(Response->StatusCode);
    return Error;
}

DWORD
IppMonCancelJob(PIPPMON_HANDLE Monitor, PIPPMON_ENDPOINT_ADDRESS Address, DWORD JobId)
{
    IPPMON_RESPONSE Response;
    DWORD Error;

    ZeroMemory(&Response, sizeof(Response));
    Error = IppMonJobOperation(Monitor, Address, IPP_OP_CANCEL_JOB, JobId, &Response);
    IppMonFreeResponse(&Response);
    return Error;
}

DWORD
IppMonGetJobAttributes(PIPPMON_HANDLE Monitor, PIPPMON_ENDPOINT_ADDRESS Address,
                       DWORD JobId, PIPPMON_RESPONSE Response)
{
    return IppMonJobOperation(Monitor, Address, IPP_OP_GET_JOB_ATTRIBUTES, JobId, Response);
}

static DWORD
IppMonPwgMedia(PIPPMON_RESPONSE Response)
{
    DWORD Mask = 0;
    PCSTR Values = Response->MediaSupported;
    DWORD Count = Response->MediaSupportedCount;
    if (!Response->Pwg300 || (!Response->PwgGray && !Response->PwgRgb) || !Response->Simplex ||
        !IppMonAsciiListContains(Response->DocumentFormats, Response->DocumentFormatCount, "image/pwg-raster"))
        return 0;
    if (IppMonAsciiListContains(Values, Count, "iso_a4_210x297mm"))
        Mask |= PWG_A4;
    if (IppMonAsciiListContains(Values, Count, "na_letter_8.5x11in"))
        Mask |= PWG_LETTER;
    if (IppMonAsciiListContains(Values, Count, "na_legal_8.5x14in"))
        Mask |= PWG_LEGAL;
    return Mask;
}

static DWORD
IppMonPwgSettings(PIPPMON_PORT Port, PIPPMON_RESPONSE Caps, PWG_PROFILE *Pwg)
{
    DWORD Needed = 0, Error = ERROR_SUCCESS;
    PJOB_INFO_2W Job;
    PDEVMODEW Mode;
    Pwg->MediaMask = IppMonPwgMedia(Caps);
    Pwg->Channels = Caps->PwgRgb ? 3 : 1;
    Pwg->Back = Caps->Back;
    GetJobW(Port->Printer, Port->JobId, 2, NULL, 0, &Needed);
    if (!Needed || Needed > 1024 * 1024)
        return ERROR_INVALID_DATA;
    Job = malloc(Needed);
    if (!Job)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!GetJobW(Port->Printer, Port->JobId, 2, (PBYTE)Job, Needed, &Needed))
        Error = GetLastError();
    else if (Job->pDevMode)
    {
        Mode = Job->pDevMode;
        if (Mode->dmFields & DM_COLOR)
        {
            if (Mode->dmColor == DMCOLOR_MONOCHROME && Caps->PwgGray)
                Pwg->Channels = 1;
            else if (Mode->dmColor != DMCOLOR_COLOR || !Caps->PwgRgb)
                Error = ERROR_UNSUPPORTED_TYPE;
        }
        if ((Mode->dmFields & DM_DUPLEX) && Mode->dmDuplex != DMDUP_SIMPLEX)
        {
            if (Caps->HaveBack && Mode->dmDuplex == DMDUP_VERTICAL && Caps->LongEdge)
                Pwg->Sides = PWG_LONG;
            else if (Caps->HaveBack && Mode->dmDuplex == DMDUP_HORIZONTAL && Caps->ShortEdge)
                Pwg->Sides = PWG_SHORT;
            else
                Error = ERROR_UNSUPPORTED_TYPE;
        }
    }
    free(Job);
    return Error;
}

DWORD
IppMonSelectFormat(PIPPMON_RESPONSE Response, PDWORD StripHeight)
{
    if (StripHeight)
        *StripHeight = 0;
    if (IppMonAsciiListContains(Response->DocumentFormats, Response->DocumentFormatCount, "application/pdf"))
        return ERROR_SUCCESS;
    if (IppMonPwgMedia(Response))
        return ERROR_SUCCESS;
    if (!Response->Pclm600 || !Response->PclmRle || (!Response->Pclm64 && !Response->Pclm128) ||
        !IppMonAsciiListContains(Response->DocumentFormats, Response->DocumentFormatCount, "application/PCLm"))
        return ERROR_UNSUPPORTED_TYPE;
    if (StripHeight)
        *StripHeight = Response->Pclm128 ? 128 : 64;
    return ERROR_SUCCESS;
}

/* Replace only the monitor's private document. Retries then rewind the same bytes. */
static DWORD
IppMonConvertRaster(HANDLE File, PULONGLONG Size, DWORD StripHeight, PWG_PROFILE *Pwg)
{
    PRINT_BUFFER Input = {0}, Output = {0};
    LARGE_INTEGER Zero = {0};
    DWORD Bytes, Error = ERROR_SUCCESS;

    if (!*Size || *Size > 64ULL * 1024 * 1024)
        return ERROR_INVALID_DATA;
    Input.Length = (size_t)*Size;
    Input.Data = malloc(Input.Length);
    if (!Input.Data)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!SetFilePointerEx(File, Zero, NULL, FILE_BEGIN) ||
        !ReadFile(File, Input.Data, (DWORD)Input.Length, &Bytes, NULL))
        Error = GetLastError();
    else if (Bytes != Input.Length ||
             !(StripHeight ? PclmConvert(&Input, &Output, StripHeight) : PwgConvert(&Input, &Output, Pwg)))
        Error = ERROR_INVALID_DATA;
    else if (!SetFilePointerEx(File, Zero, NULL, FILE_BEGIN) ||
             !WriteFile(File, Output.Data, (DWORD)Output.Length, &Bytes, NULL))
        Error = GetLastError();
    else if (Bytes != Output.Length)
        Error = ERROR_WRITE_FAULT;
    else if (!SetEndOfFile(File) || !FlushFileBuffers(File))
        Error = GetLastError();
    else
        *Size = Output.Length;
    free(Output.Data);
    free(Input.Data);
    return Error;
}

DWORD
IppMonSubmitDocument(PIPPMON_HANDLE Monitor, PIPPMON_ENDPOINT_ADDRESS Address,
                     PIPPMON_PORT Port, PCWSTR JobName, HANDLE DocumentFile,
                     ULONGLONG DocumentSize, PIPPMON_RESPONSE Response)
{
    PSTR JobNameUtf8 = NULL;
    PBYTE Request = NULL;
    DWORD RequestLength = 0;
    DWORD RequestId;
    DWORD Error;

    DWORD StripHeight = 0;
    PWG_PROFILE Pwg = {0};

    if (Port && Port->ProbeRaster)
    {
        IPPMON_RESPONSE Capabilities = {0};
        Error = IppMonProbeEndpoint(Monitor, Port->PrinterUri, &Capabilities);
        if (!Error)
            Error = IppMonSelectFormat(&Capabilities, &StripHeight);
        if (!Error && !StripHeight &&
            !IppMonAsciiListContains(Capabilities.DocumentFormats, Capabilities.DocumentFormatCount, "application/pdf"))
            Error = IppMonPwgSettings(Port, &Capabilities, &Pwg);
        IppMonFreeResponse(&Capabilities);
        if (Error)
            return Error;
        if (StripHeight || Pwg.MediaMask)
        {
            if (IppMonJobStopRequested(Port))
                return ERROR_PRINT_CANCELLED;
            Error = IppMonConvertRaster(DocumentFile, &DocumentSize, StripHeight, &Pwg);
            if (Error)
                return Error;
        }
    }

    Error = IppMonWideToUtf8(JobName && *JobName ? JobName : L"LiberNT Document", &JobNameUtf8);
    if (Error != ERROR_SUCCESS)
        return Error;

    RequestId = IppMonNextRequestId(Monitor);
    Error = IppMonBuildPrintJobRequest(Address->PrinterUriA, RequestId, JobNameUtf8,
                                       Pwg.Media ? "image/pwg-raster" : StripHeight ? "application/PCLm" : "application/pdf",
                                       &Pwg,
                                       &Request, &RequestLength);
    if (Error == ERROR_SUCCESS)
    {
        DWORD Attempt;

        for (Attempt = 0; ; Attempt++)
        {
            if (IppMonJobStopRequested(Port))
            {
                Error = ERROR_PRINT_CANCELLED;
                break;
            }

            Error = IppMonExchange(Monitor, Address, Request, RequestLength, RequestId,
                                   IPPMON_JOB_TIMEOUT_MS, DocumentFile, DocumentSize, Port, Response);
            if (Error != ERROR_SUCCESS)
            {
                /* A transport failure leaves delivery ambiguous: the device may
                 * have accepted the job, so automatic resubmission could print
                 * it twice. Never retry without a definitive answer. */
                break;
            }

            if (Response->StatusCode < 0x0100 && IppMonJobStopRequested(Port))
            {
                DWORD CancelError = ERROR_SUCCESS;

                /* The accepted remote job can no longer be uncreated by aborting the upload. */
                if (Response->JobId)
                    CancelError = IppMonCancelJob(Monitor, Address, Response->JobId);
                if (CancelError != ERROR_SUCCESS)
                    ERR("Cancel-Job for remote job %lu failed with error %lu\n",
                        Response->JobId, CancelError);

                Error = ERROR_PRINT_CANCELLED;
                break;
            }

            if (Response->StatusCode != IPP_STATUS_SERVER_ERROR_BUSY)
                break;
            if (Response->JobId || Attempt >= IPPMON_BUSY_RETRY_COUNT)
                break;

            /* server-error-busy is a definitive rejection: no remote job
             * exists, so resubmitting the unmodified request cannot duplicate
             * one. RFC 8011 appendix B.1.5.8 expects the client to try again;
             * the retry stays bounded so a stuck printer still surfaces a
             * visible error. The exchange rewinds the document before every
             * attempt, so the bytes leaving the machine are identical. */
            IppMonFreeResponse(Response);
            {
                DWORD Seed = GetTickCount() ^ GetCurrentThreadId() ^ (RequestId * 2654435761u);
                DWORD Delay = IppMonBusyDelay(Attempt, Seed);

                while (Delay && !IppMonJobStopRequested(Port))
                {
                    DWORD Slice = min(Delay, 100);
                    Sleep(Slice);
                    Delay -= Slice;
                }
            }
        }
    }

    if (Error == ERROR_SUCCESS && Response->StatusCode < 0x0100 && !Response->JobId)
    {
        IppMonFreeResponse(Response);
        Error = ERROR_INVALID_DATA;
    }
    if (Error == ERROR_SUCCESS)
        Error = IppStatusToError(Response->StatusCode);

    if (JobNameUtf8)
        DllFreeSplMem(JobNameUtf8);
    if (Request)
        DllFreeSplMem(Request);
    return Error;
}

DWORD
IppMonAsciiListToMultiSz(PCSTR Values, DWORD Count, PWSTR *MultiSz)
{
    DWORD i;
    DWORD Chars = 1;
    PCSTR Value = Values;
    PWSTR Result;
    PWSTR Out;

    *MultiSz = NULL;
    for (i = 0; i < Count; i++)
    {
        DWORD Length = strlen(Value);
        Chars += Length + 1;
        Value += Length + 1;
    }

    Result = DllAllocSplMem((Chars + 1) * sizeof(WCHAR));
    if (!Result)
        return ERROR_NOT_ENOUGH_MEMORY;
    ZeroMemory(Result, (Chars + 1) * sizeof(WCHAR));

    Value = Values;
    Out = Result;
    for (i = 0; i < Count; i++)
    {
        DWORD Length = strlen(Value);
        DWORD j;

        for (j = 0; j < Length; j++)
            Out[j] = (BYTE)Value[j];
        Out += Length;
        *Out++ = 0;
        Value += Length + 1;
    }
    *Out = 0;

    *MultiSz = Result;
    return ERROR_SUCCESS;
}

BOOL
IppMonAsciiListContains(PCSTR Values, DWORD Count, PCSTR Needle)
{
    DWORD i;
    PCSTR Value = Values;

    for (i = 0; i < Count; i++)
    {
        DWORD Length = strlen(Value);
        if (!_stricmp(Value, Needle))
            return TRUE;
        Value += Length + 1;
    }

    return FALSE;
}

typedef struct _IPPMON_MEDIA_CANDIDATE
{
    PCSTR IppeName;
    PCWSTR CanonicalName;
} IPPMON_MEDIA_CANDIDATE;

typedef struct _IPPMON_MEDIA_PROFILE
{
    const IPPMON_MEDIA_CANDIDATE *Candidates;
    DWORD CandidateCount;
} IPPMON_MEDIA_PROFILE;

static const IPPMON_MEDIA_CANDIDATE LetterMedia[] =
{
    { "na_letter_8.5x11in", L"na_letter_8.5x11in" },
    { "na-letter", L"na_letter_8.5x11in" },
    { "letter", L"na_letter_8.5x11in" }
};

static const IPPMON_MEDIA_CANDIDATE LegalMedia[] =
{
    { "na_legal_8.5x14in", L"na_legal_8.5x14in" },
    { "na-legal", L"na_legal_8.5x14in" },
    { "legal", L"na_legal_8.5x14in" }
};

static const IPPMON_MEDIA_CANDIDATE A3Media[] =
{
    { "iso_a3_297x420mm", L"iso_a3_297x420mm" },
    { "iso-a3", L"iso_a3_297x420mm" },
    { "a3", L"iso_a3_297x420mm" }
};

static const IPPMON_MEDIA_CANDIDATE A4Media[] =
{
    { "iso_a4_210x297mm", L"iso_a4_210x297mm" },
    { "iso-a4", L"iso_a4_210x297mm" },
    { "a4", L"iso_a4_210x297mm" }
};

static const IPPMON_MEDIA_CANDIDATE A5Media[] =
{
    { "iso_a5_148x210mm", L"iso_a5_148x210mm" },
    { "iso-a5", L"iso_a5_148x210mm" },
    { "a5", L"iso_a5_148x210mm" }
};

static const IPPMON_MEDIA_PROFILE MediaProfiles[] =
{
    { LetterMedia, ARRAYSIZE(LetterMedia) },
    { LegalMedia, ARRAYSIZE(LegalMedia) },
    { A3Media, ARRAYSIZE(A3Media) },
    { A4Media, ARRAYSIZE(A4Media) },
    { A5Media, ARRAYSIZE(A5Media) }
};

DWORD
IppMonIntersectMedia(PCSTR Values, DWORD Count, PCSTR DefaultMedia, PWSTR *MultiSz)
{
    DWORD Chars = 1;
    DWORD Matched = 0;
    DWORD i;
    DWORD j;
    const IPPMON_MEDIA_CANDIDATE *Chosen[ARRAYSIZE(MediaProfiles)];
    PWSTR Result;
    PWSTR Out;

    *MultiSz = NULL;
    for (i = 0; i < ARRAYSIZE(MediaProfiles); i++)
    {
        Chosen[i] = NULL;
        for (j = 0; j < MediaProfiles[i].CandidateCount; j++)
        {
            if (IppMonAsciiListContains(Values, Count, MediaProfiles[i].Candidates[j].IppeName))
            {
                Chosen[i] = &MediaProfiles[i].Candidates[j];
                break;
            }
        }
        if (Chosen[i])
        {
            Chars += wcslen(Chosen[i]->CanonicalName) + 1;
            Matched++;
            if (!_stricmp(Chosen[i]->IppeName, DefaultMedia))
            {
                const IPPMON_MEDIA_CANDIDATE *First = Chosen[0];
                Chosen[0] = Chosen[i];
                Chosen[i] = First;
            }
        }
    }

    if (!Matched)
        return ERROR_UNSUPPORTED_TYPE;

    Result = DllAllocSplMem((Chars + 1) * sizeof(WCHAR));
    if (!Result)
        return ERROR_NOT_ENOUGH_MEMORY;

    Out = Result;
    for (i = 0; i < ARRAYSIZE(MediaProfiles); i++)
    {
        if (Chosen[i])
        {
            DWORD Length = wcslen(Chosen[i]->CanonicalName);
            CopyMemory(Out, Chosen[i]->CanonicalName, Length * sizeof(WCHAR));
            Out += Length;
            *Out++ = 0;
        }
    }
    *Out = 0;

    *MultiSz = Result;
    return ERROR_SUCCESS;
}
