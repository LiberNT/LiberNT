/*
 * PROJECT:     LiberNT PowerShell script signatures
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Subject interface package for the signature block of PowerShell files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>

#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <mssip.h>

#define NDEBUG
#include <debug.h>
#include <libernt/capialgid.h>

#define PS_LINE_LENGTH 64
#define PS_MAXIMUM_FILE_SIZE (256 * 1024 * 1024)
#define PS_NOT_FOUND ((SIZE_T)-1)
#define PS_FILE_SAMPLE 32

typedef struct _PS_FILE_TYPE
{
    PCWSTR Extension;
    PCSTR Prefix;
    PCSTR Suffix;
} PS_FILE_TYPE;

typedef struct _PS_SCRIPT
{
    const PS_FILE_TYPE *Type;
    PBYTE Data;
    SIZE_T Units;
    SIZE_T UnitSize;
    UINT CodePage;
    BOOLEAN Allocated;
} PS_SCRIPT;

static GUID PsSubject = { 0x603BCC1F, 0x4B59, 0x4E08, { 0xB7, 0x24, 0xD2, 0xC6, 0x29, 0x7E, 0xF3, 0x51 } };

static const PS_FILE_TYPE PsFileTypes[] =
{
    { L".ps1", "# ", "" },
    { L".psm1", "# ", "" },
    { L".psd1", "# ", "" },
    { L".ps1xml", "<!-- ", " -->" },
    { L".psc1", "<!-- ", " -->" },
    { L".cdxml", "<!-- ", " -->" },
    { L".mof", "/* ", " */" },
};

static const CHAR PsBegin[] = "SIG # Begin signature block";
static const CHAR PsEnd[] = "SIG # End signature block";
static const CHAR PsBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/= ";

static const BYTE PsSipInfo[] =
{
    0x30, 0x26, 0x02, 0x03, 0x01, 0x00, 0x00, 0x04, 0x10, 0x1F, 0xCC, 0x3B, 0x60, 0x59, 0x4B, 0x08,
    0x4E, 0xB7, 0x24, 0xD2, 0xC6, 0x29, 0x7E, 0xF3, 0x51, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02,
    0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00
};

static const PS_FILE_TYPE *
PsFindFileType(
    _In_opt_ PCWSTR FileName)
{
    PCWSTR Extension;
    ULONG Index;

    if (!FileName || !(Extension = wcsrchr(FileName, L'.')))
        return NULL;
    for (Index = 0; Index < ARRAYSIZE(PsFileTypes); Index++)
    {
        if (!_wcsicmp(Extension, PsFileTypes[Index].Extension))
            return &PsFileTypes[Index];
    }
    return NULL;
}

static WCHAR
PsUnit(
    _In_ const PS_SCRIPT *Script,
    _In_ SIZE_T Index)
{
    ASSERT(Index < Script->Units);
    if (Script->UnitSize == sizeof(WCHAR))
        return Script->Data[Index * 2] | (Script->Data[Index * 2 + 1] << 8);
    ASSERT(Script->UnitSize == sizeof(CHAR));
    return Script->Data[Index];
}

static BOOLEAN
PsMatch(
    _In_ const PS_SCRIPT *Script,
    _Inout_ PSIZE_T Position,
    _In_ PCSTR Text)
{
    SIZE_T Index = *Position;

    ASSERT(Index <= Script->Units);
    for (; *Text; Text++, Index++)
    {
        if (Index == Script->Units || PsUnit(Script, Index) != (UCHAR)*Text)
            return FALSE;
    }
    *Position = Index;
    return TRUE;
}

static BOOLEAN
PsMatchMarker(
    _In_ const PS_SCRIPT *Script,
    _Inout_ PSIZE_T Position,
    _In_ PCSTR Marker)
{
    return PsMatch(Script, Position, Script->Type->Prefix) &&
           PsMatch(Script, Position, Marker) &&
           PsMatch(Script, Position, Script->Type->Suffix);
}

static BOOLEAN
PsIsLineBreak(
    _In_ const PS_SCRIPT *Script,
    _In_ SIZE_T Index)
{
    return PsUnit(Script, Index) == L'\r' || PsUnit(Script, Index) == L'\n';
}

/* The signature takes the line break in front of it with it. Windows counts two characters there whatever they are. */
static SIZE_T
PsContentUnits(
    _In_ const PS_SCRIPT *Script,
    _Out_ PSIZE_T AfterBegin)
{
    SIZE_T Begin;

    for (Begin = 0; Begin < Script->Units; Begin++)
    {
        *AfterBegin = Begin;
        if ((!Begin || PsIsLineBreak(Script, Begin - 1)) && PsMatchMarker(Script, AfterBegin, PsBegin))
        {
            ASSERT(*AfterBegin > Begin && *AfterBegin <= Script->Units);
            return Begin >= 2 ? Begin - 2 : Begin;
        }
    }
    *AfterBegin = PS_NOT_FOUND;
    return Script->Units;
}

/* The message is read from the first signature that has CR LF on both sides of its first line. */
static SIZE_T
PsFindBlock(
    _In_ const PS_SCRIPT *Script,
    _Out_ PSIZE_T FirstLine)
{
    SIZE_T Position;

    for (Position = 0; Position < Script->Units; Position++)
    {
        *FirstLine = Position;
        if (PsMatch(Script, FirstLine, "\r\n") && PsMatchMarker(Script, FirstLine, PsBegin) &&
            PsMatch(Script, FirstLine, "\r\n"))
        {
            return Position;
        }
    }
    *FirstLine = PS_NOT_FOUND;
    return PS_NOT_FOUND;
}

static BOOLEAN
PsIsPlainUtf16(
    _In_reads_(Size) const BYTE *Data,
    _In_ SIZE_T Size)
{
    INT Flags = IS_TEXT_UNICODE_ASCII16 | IS_TEXT_UNICODE_NULL_BYTES | IS_TEXT_UNICODE_REVERSE_ASCII16 |
                IS_TEXT_UNICODE_ILLEGAL_CHARS | IS_TEXT_UNICODE_ODD_LENGTH;

    ASSERT(Size <= PS_MAXIMUM_FILE_SIZE);
    if (!Size)
        return FALSE;
    IsTextUnicode(Data, (INT)Size, &Flags);
    return (Flags & (IS_TEXT_UNICODE_ASCII16 | IS_TEXT_UNICODE_NULL_BYTES)) &&
           !(Flags & (IS_TEXT_UNICODE_REVERSE_ASCII16 | IS_TEXT_UNICODE_ILLEGAL_CHARS | IS_TEXT_UNICODE_ODD_LENGTH));
}

static BOOLEAN
PsIsPlainUtf8(
    _In_reads_(Size) const BYTE *Data,
    _In_ SIZE_T Size)
{
    SIZE_T Index;

    for (Index = 0; Index < Size; Index++)
    {
        if (Data[Index] >= 0x80)
            return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (PCSTR)Data, (INT)Size, NULL, 0) != 0;
    }
    return FALSE;
}

/* Windows takes the encoding of a file from its first 32 bytes, whatever follows them. */
static BOOL
PsSetContents(
    _Inout_ PS_SCRIPT *Script,
    _In_reads_(Size) PBYTE Data,
    _In_ SIZE_T Size,
    _In_ BOOLEAN IsFile)
{
    SIZE_T Sample = IsFile ? min(Size, PS_FILE_SAMPLE) : Size;
    BOOLEAN HasMark = Size >= 2 && Data[0] == 0xFF && Data[1] == 0xFE;

    ASSERT(Size <= PS_MAXIMUM_FILE_SIZE);
    Script->Data = Data;
    Script->UnitSize = sizeof(CHAR);
    Script->Units = Size;
    Script->CodePage = CP_ACP;
    if ((Size >= 2 && Data[0] == 0xFE && Data[1] == 0xFF) || (HasMark && Size % sizeof(WCHAR)))
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (HasMark || (Size % sizeof(WCHAR) == 0 && PsIsPlainUtf16(Data, Sample)))
    {
        Script->UnitSize = sizeof(WCHAR);
        Script->Units = Size / sizeof(WCHAR);
    }
    else if ((Size >= 3 && Data[0] == 0xEF && Data[1] == 0xBB && Data[2] == 0xBF) || PsIsPlainUtf8(Data, Sample))
    {
        Script->CodePage = CP_UTF8;
    }
    return TRUE;
}

static BOOLEAN
PsIsHandle(
    _In_opt_ HANDLE File)
{
    return File && File != INVALID_HANDLE_VALUE;
}

static HANDLE
PsOpenSubject(
    _In_ const SIP_SUBJECTINFO *Subject,
    _In_ DWORD Access)
{
    if (PsIsHandle(Subject->hFile))
        return Subject->hFile;
    return CreateFileW(Subject->pwsFileName, Access, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
}

static VOID
PsCloseSubject(
    _In_ const SIP_SUBJECTINFO *Subject,
    _In_ HANDLE File)
{
    DWORD Error = GetLastError();

    if (File != Subject->hFile)
        CloseHandle(File);
    SetLastError(Error);
}

static BOOL
PsReadScript(
    _In_ HANDLE File,
    _Inout_ PS_SCRIPT *Script)
{
    LARGE_INTEGER Size;
    LARGE_INTEGER Start;
    DWORD Read;
    PBYTE Data;

    if (!GetFileSizeEx(File, &Size))
        return FALSE;
    if (Size.QuadPart > PS_MAXIMUM_FILE_SIZE)
    {
        SetLastError(ERROR_FILE_TOO_LARGE);
        return FALSE;
    }
    Data = HeapAlloc(GetProcessHeap(), 0, Size.LowPart + 1);
    if (!Data)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Script->Data = Data;
    Script->Allocated = TRUE;
    Start.QuadPart = 0;
    if (!SetFilePointerEx(File, Start, NULL, FILE_BEGIN) || !ReadFile(File, Data, Size.LowPart, &Read, NULL))
        return FALSE;
    if (Read != Size.LowPart)
    {
        SetLastError(ERROR_HANDLE_EOF);
        return FALSE;
    }
    return PsSetContents(Script, Data, Read, TRUE);
}

static VOID
PsFreeScript(
    _Inout_ PS_SCRIPT *Script)
{
    DWORD Error = GetLastError();

    if (Script->Allocated)
        HeapFree(GetProcessHeap(), 0, Script->Data);
    Script->Allocated = FALSE;
    Script->Data = NULL;
    SetLastError(Error);
}

static BOOL
PsCheckSubject(
    _In_opt_ const SIP_SUBJECTINFO *Subject,
    _Out_ PS_SCRIPT *Script)
{
    ZeroMemory(Script, sizeof(*Script));
    if (!Subject || !Subject->pgSubjectType || !IsEqualGUID(Subject->pgSubjectType, &PsSubject) ||
        !(Script->Type = PsFindFileType(Subject->pwsFileName)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return TRUE;
}

static BOOL
PsLoadScript(
    _In_ const SIP_SUBJECTINFO *Subject,
    _Out_ PS_SCRIPT *Script)
{
    HANDLE File;
    BOOL Success;

    if (!PsCheckSubject(Subject, Script))
        return FALSE;
    if (Subject->dwUnionChoice == MSSIP_ADDINFO_BLOB)
    {
        if (!Subject->psBlob || (Subject->psBlob->cbMemObject && !Subject->psBlob->pbMemObject) ||
            Subject->psBlob->cbMemObject > PS_MAXIMUM_FILE_SIZE)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        return PsSetContents(Script, Subject->psBlob->pbMemObject, Subject->psBlob->cbMemObject, FALSE);
    }

    File = PsOpenSubject(Subject, GENERIC_READ);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = PsReadScript(File, Script);
    PsCloseSubject(Subject, File);
    if (!Success)
        PsFreeScript(Script);
    return Success;
}

static BOOL
PsHashContent(
    _In_ const PS_SCRIPT *Script,
    _In_ SIZE_T Units,
    _In_ HCRYPTHASH Hash)
{
    PWSTR Text;
    INT Length;
    BOOL Success;
    DWORD Error;

    ASSERT(Units <= Script->Units);
    if (!Units)
        return TRUE;
    if (Script->UnitSize == sizeof(WCHAR))
        return CryptHashData(Hash, Script->Data, (DWORD)(Units * sizeof(WCHAR)), 0);

    Length = MultiByteToWideChar(Script->CodePage, 0, (PCSTR)Script->Data, (INT)Units, NULL, 0);
    if (!Length)
        return FALSE;
    Text = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!Text)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Success = MultiByteToWideChar(Script->CodePage, 0, (PCSTR)Script->Data, (INT)Units, Text, Length) == Length &&
              CryptHashData(Hash, (PBYTE)Text, Length * sizeof(WCHAR), 0);
    Error = GetLastError();
    HeapFree(GetProcessHeap(), 0, Text);
    SetLastError(Error);
    return Success;
}

/* Everything behind the hashed content has to be the signature that the message is read from. */
static BOOL
PsCheckTail(
    _In_ const PS_SCRIPT *Script,
    _In_ SIZE_T Units,
    _In_ SIZE_T Position)
{
    SIZE_T Block;
    SIZE_T Next;

    ASSERT(Units < Position);
    ASSERT(Position <= Script->Units);
    Block = PsFindBlock(Script, &Next);
    if (Block != PS_NOT_FOUND && Block != Units)
    {
        ASSERT(Block > Units);
        SetLastError(TRUST_E_BAD_DIGEST);
        return FALSE;
    }

    for (;;)
    {
        while (Position < Script->Units && !PsIsLineBreak(Script, Position))
            Position++;
        while (Position < Script->Units && PsIsLineBreak(Script, Position))
            Position++;
        if (Position == Script->Units)
        {
            SetLastError(ERROR_BAD_FORMAT);
            return FALSE;
        }
        Next = Position;
        if (PsMatchMarker(Script, &Next, PsEnd))
            break;
        Next = Position;
        if (!PsMatch(Script, &Next, Script->Type->Prefix))
        {
            SetLastError(TRUST_E_BAD_DIGEST);
            return FALSE;
        }
    }
    for (; Next < Script->Units; Next++)
    {
        if (!PsIsLineBreak(Script, Next))
        {
            SetLastError(TRUST_E_BAD_DIGEST);
            return FALSE;
        }
    }
    return TRUE;
}

static BOOL
PsHashSubject(
    _In_ const SIP_SUBJECTINFO *Subject,
    _In_ HCRYPTHASH Hash)
{
    PS_SCRIPT Script;
    SIZE_T Units;
    SIZE_T AfterBegin;
    BOOL Success;

    if (!PsLoadScript(Subject, &Script))
        return FALSE;
    Units = PsContentUnits(&Script, &AfterBegin);
    Success = (AfterBegin == PS_NOT_FOUND || PsCheckTail(&Script, Units, AfterBegin)) &&
              PsHashContent(&Script, Units, Hash);
    PsFreeScript(&Script);
    return Success;
}

static BOOL
PsOpenHash(
    _In_ const SIP_SUBJECTINFO *Subject,
    _In_opt_ PCSTR Algorithm,
    _Out_ HCRYPTPROV *Provider,
    _Out_ HCRYPTHASH *Hash,
    _Out_ PDWORD HashLength)
{
    ALG_ID AlgorithmId;
    DWORD Length = sizeof(*HashLength);
    DWORD Error;

    *Provider = Subject->hProv;
    if (!Algorithm)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    AlgorithmId = CapiAlgIdFromOid(Algorithm);
    if (GET_ALG_CLASS(AlgorithmId) != ALG_CLASS_HASH)
    {
        SetLastError(NTE_BAD_ALGID);
        return FALSE;
    }
    if (!*Provider && !CryptAcquireContextW(Provider, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
        return FALSE;
    if (CryptCreateHash(*Provider, AlgorithmId, 0, 0, Hash))
    {
        if (CryptGetHashParam(*Hash, HP_HASHSIZE, (PBYTE)HashLength, &Length, 0))
            return TRUE;
        Error = GetLastError();
        CryptDestroyHash(*Hash);
        SetLastError(Error);
    }
    Error = GetLastError();
    if (*Provider != Subject->hProv)
        CryptReleaseContext(*Provider, 0);
    SetLastError(Error);
    return FALSE;
}

static VOID
PsCloseHash(
    _In_ const SIP_SUBJECTINFO *Subject,
    _In_ HCRYPTPROV Provider,
    _In_ HCRYPTHASH Hash)
{
    DWORD Error = GetLastError();

    CryptDestroyHash(Hash);
    if (Provider != Subject->hProv)
        CryptReleaseContext(Provider, 0);
    SetLastError(Error);
}

BOOL
WINAPI
PsIsMyFileType(
    _In_ WCHAR *FileName,
    _Out_ GUID *Subject)
{
    if (!Subject || !PsFindFileType(FileName))
        return FALSE;
    *Subject = PsSubject;
    return TRUE;
}

BOOL
WINAPI
PsCreateHash(
    _In_ SIP_SUBJECTINFO *Subject,
    _Inout_ DWORD *DataLength,
    _Out_opt_ SIP_INDIRECT_DATA *Data)
{
    HCRYPTPROV Provider;
    HCRYPTHASH Hash;
    DWORD HashLength;
    DWORD Size;
    SIZE_T AlgorithmSize;
    PBYTE Position;
    BOOL Success = FALSE;

    if (!Subject || !DataLength)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!PsOpenHash(Subject, Subject->DigestAlgorithm.pszObjId, &Provider, &Hash, &HashLength))
        return FALSE;

    AlgorithmSize = strlen(Subject->DigestAlgorithm.pszObjId) + 1;
    Size = (DWORD)(sizeof(*Data) + sizeof(SPC_SIPINFO_OBJID) + sizeof(PsSipInfo) + AlgorithmSize + HashLength);
    if (!Data)
    {
        *DataLength = Size;
        Success = TRUE;
    }
    else if (*DataLength < Size)
    {
        *DataLength = Size;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
    }
    else if (PsHashSubject(Subject, Hash))
    {
        ZeroMemory(Data, sizeof(*Data));
        Position = (PBYTE)(Data + 1);
        Data->Data.pszObjId = (PSTR)Position;
        CopyMemory(Position, SPC_SIPINFO_OBJID, sizeof(SPC_SIPINFO_OBJID));
        Position += sizeof(SPC_SIPINFO_OBJID);
        Data->Data.Value.pbData = Position;
        Data->Data.Value.cbData = sizeof(PsSipInfo);
        CopyMemory(Position, PsSipInfo, sizeof(PsSipInfo));
        Position += sizeof(PsSipInfo);
        Data->DigestAlgorithm.pszObjId = (PSTR)Position;
        CopyMemory(Position, Subject->DigestAlgorithm.pszObjId, AlgorithmSize);
        Position += AlgorithmSize;
        Data->Digest.pbData = Position;
        Data->Digest.cbData = HashLength;
        ASSERT(Position + HashLength == (PBYTE)Data + Size);
        Success = CryptGetHashParam(Hash, HP_HASHVAL, Position, &HashLength, 0);
        ASSERT(!Success || HashLength == Data->Digest.cbData);
        if (Success)
            *DataLength = Size;
    }
    PsCloseHash(Subject, Provider, Hash);
    return Success;
}

BOOL
WINAPI
PsVerifyHash(
    _In_ SIP_SUBJECTINFO *Subject,
    _In_ SIP_INDIRECT_DATA *Data)
{
    HCRYPTPROV Provider;
    HCRYPTHASH Hash;
    DWORD HashLength;
    PBYTE Digest;
    BOOL Success = FALSE;
    DWORD Error;

    if (!Subject || !Data || !Data->Digest.pbData)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!PsOpenHash(Subject, Data->DigestAlgorithm.pszObjId, &Provider, &Hash, &HashLength))
        return FALSE;

    Digest = HeapAlloc(GetProcessHeap(), 0, HashLength);
    if (!Digest)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    else if (PsHashSubject(Subject, Hash) && CryptGetHashParam(Hash, HP_HASHVAL, Digest, &HashLength, 0))
    {
        Success = HashLength == Data->Digest.cbData && !memcmp(Digest, Data->Digest.pbData, HashLength);
        if (!Success)
            SetLastError(TRUST_E_BAD_DIGEST);
    }
    Error = GetLastError();
    HeapFree(GetProcessHeap(), 0, Digest);
    SetLastError(Error);
    PsCloseHash(Subject, Provider, Hash);
    return Success;
}

static BOOL
PsReadBlockLine(
    _In_ const PS_SCRIPT *Script,
    _Inout_ SIZE_T *Position,
    _Inout_updates_(Script->Units) PSTR Text,
    _Inout_ SIZE_T *Length)
{
    SIZE_T Line = *Position;
    SIZE_T Next;

    if (!PsMatch(Script, &Line, Script->Type->Prefix))
        return FALSE;
    for (;;)
    {
        Next = Line;
        if (PsMatch(Script, &Next, Script->Type->Suffix) && PsMatch(Script, &Next, "\r\n"))
        {
            *Position = Next;
            return TRUE;
        }
        if (Line == Script->Units || PsUnit(Script, Line) > 0x7E || PsUnit(Script, Line) < L' ')
            return FALSE;
        ASSERT(*Length < Script->Units);
        Text[(*Length)++] = (CHAR)PsUnit(Script, Line++);
    }
}

static BOOL
PsExtractBlock(
    _In_ const PS_SCRIPT *Script,
    _Out_ PSTR *Base64)
{
    SIZE_T Line;
    SIZE_T Next;
    SIZE_T Length = 0;
    PSTR Text;
    DWORD Error = ERROR_BAD_FORMAT;

    *Base64 = NULL;
    if (PsFindBlock(Script, &Line) == PS_NOT_FOUND)
        return TRUE;

    Text = HeapAlloc(GetProcessHeap(), 0, Script->Units - Line + 1);
    if (!Text)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    do
    {
        Next = Line;
        if (PsMatchMarker(Script, &Next, PsEnd))
        {
            if ((!PsMatch(Script, &Next, "\r\n") && !PsMatch(Script, &Next, "\n")) || Next != Script->Units)
                break;
            Text[Length] = ANSI_NULL;
            if (strspn(Text, PsBase64) == Length)
            {
                *Base64 = Text;
                return TRUE;
            }
            Error = ERROR_INVALID_DATA;
            break;
        }
    } while (PsReadBlockLine(Script, &Line, Text, &Length));

    HeapFree(GetProcessHeap(), 0, Text);
    SetLastError(Error);
    return FALSE;
}

BOOL
WINAPI
PsGetSignature(
    _In_ SIP_SUBJECTINFO *Subject,
    _Out_ DWORD *EncodingType,
    _In_ DWORD Index,
    _Inout_ DWORD *Length,
    _Out_opt_ BYTE *Message)
{
    PS_SCRIPT Script;
    PSTR Base64;
    DWORD Size = 0;
    BOOL Success;
    DWORD Error;

    if (!EncodingType || !Length || Index)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!PsLoadScript(Subject, &Script))
        return FALSE;
    Success = PsExtractBlock(&Script, &Base64);
    PsFreeScript(&Script);
    if (!Success)
        return FALSE;
    if (!Base64)
    {
        *Length = 0;
        SetLastError(ERROR_SUCCESS);
        return TRUE;
    }

    Success = CryptStringToBinaryA(Base64, 0, CRYPT_STRING_BASE64, NULL, &Size, NULL, NULL);
    if (!Success)
    {
        SetLastError(ERROR_INVALID_DATA);
    }
    else if (Message && *Length < Size)
    {
        *Length = Size;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        Success = FALSE;
    }
    else
    {
        if (Message)
            Success = CryptStringToBinaryA(Base64, 0, CRYPT_STRING_BASE64, Message, &Size, NULL, NULL);
        if (Success)
        {
            *Length = Size;
            *EncodingType = X509_ASN_ENCODING | PKCS_7_ASN_ENCODING;
        }
    }
    Error = GetLastError();
    HeapFree(GetProcessHeap(), 0, Base64);
    SetLastError(Error);
    return Success;
}

static VOID
PsAppend(
    _Inout_ PSTR *Position,
    _In_ PSTR End,
    _In_reads_(Length) PCSTR Text,
    _In_ SIZE_T Length)
{
    ASSERT(Length <= (SIZE_T)(End - *Position));
    CopyMemory(*Position, Text, Length);
    *Position += Length;
}

static VOID
PsAppendLine(
    _Inout_ PSTR *Position,
    _In_ PSTR End,
    _In_ const PS_FILE_TYPE *Type,
    _In_reads_(Length) PCSTR Text,
    _In_ SIZE_T Length)
{
    PsAppend(Position, End, Type->Prefix, strlen(Type->Prefix));
    PsAppend(Position, End, Text, Length);
    PsAppend(Position, End, Type->Suffix, strlen(Type->Suffix));
    PsAppend(Position, End, "\r\n", 2);
}

static PBYTE
PsBuildBlock(
    _In_ const PS_SCRIPT *Script,
    _In_reads_(Length) const BYTE *Message,
    _In_ DWORD Length,
    _Out_ PDWORD BlockSize)
{
    DWORD Base64Length = 0;
    SIZE_T LineOverhead = strlen(Script->Type->Prefix) + strlen(Script->Type->Suffix) + 2;
    SIZE_T Capacity;
    SIZE_T Index;
    PSTR Base64;
    PSTR Block = NULL;
    PSTR Position;
    PSTR End;

    if (!CryptBinaryToStringA(Message, Length, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, NULL, &Base64Length))
        return NULL;
    Base64 = HeapAlloc(GetProcessHeap(), 0, Base64Length);
    if (Base64 && CryptBinaryToStringA(Message, Length, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, Base64, &Base64Length))
    {
        Capacity = 2 + sizeof(PsBegin) + sizeof(PsEnd) + Base64Length +
                   (Base64Length / PS_LINE_LENGTH + 3) * LineOverhead;
        Block = HeapAlloc(GetProcessHeap(), 0, Capacity * sizeof(WCHAR));
        if (Block)
        {
            Position = Block;
            End = Block + Capacity;
            PsAppend(&Position, End, "\r\n", 2);
            PsAppendLine(&Position, End, Script->Type, PsBegin, sizeof(PsBegin) - 1);
            for (Index = 0; Index < Base64Length; Index += PS_LINE_LENGTH)
                PsAppendLine(&Position, End, Script->Type, Base64 + Index, min(Base64Length - Index, PS_LINE_LENGTH));
            PsAppendLine(&Position, End, Script->Type, PsEnd, sizeof(PsEnd) - 1);

            *BlockSize = (DWORD)((Position - Block) * Script->UnitSize);
            if (Script->UnitSize == sizeof(WCHAR))
            {
                for (Index = Position - Block; Index-- > 0; )
                {
                    Block[Index * 2] = Block[Index];
                    Block[Index * 2 + 1] = 0;
                }
            }
        }
    }
    if (!Block)
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    HeapFree(GetProcessHeap(), 0, Base64);
    return (PBYTE)Block;
}

static BOOL
PsTruncate(
    _In_ HANDLE File,
    _In_ SIZE_T Size)
{
    LARGE_INTEGER End;

    End.QuadPart = Size;
    return SetFilePointerEx(File, End, NULL, FILE_BEGIN) && SetEndOfFile(File);
}

BOOL
WINAPI
PsPutSignature(
    _In_ SIP_SUBJECTINFO *Subject,
    _In_ DWORD EncodingType,
    _Out_ DWORD *Index,
    _In_ DWORD Length,
    _In_reads_(Length) BYTE *Message)
{
    PS_SCRIPT Script;
    HANDLE File;
    PBYTE Block;
    DWORD BlockSize;
    DWORD Written;
    BOOL Success = FALSE;
    DWORD Error;

    UNREFERENCED_PARAMETER(EncodingType);

    if (!Index || !Message || !Length || Length > PS_MAXIMUM_FILE_SIZE)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!PsCheckSubject(Subject, &Script))
        return FALSE;
    File = PsOpenSubject(Subject, GENERIC_READ | GENERIC_WRITE);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (PsReadScript(File, &Script) && (Block = PsBuildBlock(&Script, Message, Length, &BlockSize)) != NULL)
    {
        Success = WriteFile(File, Block, BlockSize, &Written, NULL) && Written == BlockSize;
        Error = GetLastError();
        if (!Success)
            PsTruncate(File, Script.Units * Script.UnitSize);
        HeapFree(GetProcessHeap(), 0, Block);
        SetLastError(Error);
    }
    PsFreeScript(&Script);
    PsCloseSubject(Subject, File);
    if (Success)
        *Index = 0;
    return Success;
}

BOOL
WINAPI
PsDelSignature(
    _In_ SIP_SUBJECTINFO *Subject,
    _In_ DWORD Index)
{
    PS_SCRIPT Script;
    HANDLE File;
    SIZE_T Units;
    SIZE_T AfterBegin;
    BOOL Success = FALSE;

    if (Index)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!PsCheckSubject(Subject, &Script))
        return FALSE;
    File = PsOpenSubject(Subject, GENERIC_READ | GENERIC_WRITE);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (PsReadScript(File, &Script))
    {
        Units = PsContentUnits(&Script, &AfterBegin);
        Success = AfterBegin == PS_NOT_FOUND || PsTruncate(File, Units * Script.UnitSize);
    }
    PsFreeScript(&Script);
    PsCloseSubject(Subject, File);
    return Success;
}

HRESULT
WINAPI
DllRegisterServer(VOID)
{
    SIP_ADD_NEWPROVIDER Provider;

    ZeroMemory(&Provider, sizeof(Provider));
    Provider.cbStruct = sizeof(Provider);
    Provider.pgSubject = &PsSubject;
    Provider.pwszDLLFileName = L"pwrshsip.dll";
    Provider.pwszGetFuncName = L"PsGetSignature";
    Provider.pwszPutFuncName = L"PsPutSignature";
    Provider.pwszCreateFuncName = L"PsCreateHash";
    Provider.pwszVerifyFuncName = L"PsVerifyHash";
    Provider.pwszRemoveFuncName = L"PsDelSignature";
    Provider.pwszIsFunctionNameFmt2 = L"PsIsMyFileType";
    return CryptSIPAddProvider(&Provider) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT
WINAPI
DllUnregisterServer(VOID)
{
    return CryptSIPRemoveProvider(&PsSubject) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}
