/*
 * PROJECT:     LiberNT OLE DB core components
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Initialization strings and data source creation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "winreg.h"
#include "ole2.h"
#include "msdasc.h"
#include "oledberr.h"

#include "oledb_private.h"
#include "resource.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oledb);

typedef struct
{
    const WCHAR *Name;
    LONG Value;
} NAMED_VALUE;

typedef struct
{
    const WCHAR *Name;
    DBPROPID Id;
} KNOWN_PROPERTY;

typedef struct
{
    BSTR Name;
    BSTR Value;
    BOOL Quoted;
    const WCHAR *Raw;
    SIZE_T RawLength;
    BOOL Known;
    DBPROPID Id;
    const DBPROPINFO *Info;
} INIT_PAIR;

typedef struct
{
    ULONG Count;
    INIT_PAIR *Pairs;
    const WCHAR *Provider;
    BOOL HasProperties;
} INIT_STRING;

typedef struct
{
    WCHAR *Text;
    SIZE_T Length;
    SIZE_T Capacity;
    BOOL Failed;
} TEXT_BUFFER;

static const KNOWN_PROPERTY KnownProperties[] =
{
    { L"Asynchronous Processing", DBPROP_INIT_ASYNCH },
    { L"Bind Flags", DBPROP_INIT_BINDFLAGS },
    { L"Cache Authentication", DBPROP_AUTH_CACHE_AUTHINFO },
    { L"Connect Timeout", DBPROP_INIT_TIMEOUT },
    { L"Data Source", DBPROP_INIT_DATASOURCE },
    { L"Encrypt Password", DBPROP_AUTH_ENCRYPT_PASSWORD },
    { L"Extended Properties", DBPROP_INIT_PROVIDERSTRING },
    { L"General Timeout", DBPROP_INIT_GENERALTIMEOUT },
    { L"Impersonation Level", DBPROP_INIT_IMPERSONATION_LEVEL },
    { L"Initial Catalog", DBPROP_INIT_CATALOG },
    { L"Integrated Security", DBPROP_AUTH_INTEGRATED },
    { L"Locale Identifier", DBPROP_INIT_LCID },
    { L"Location", DBPROP_INIT_LOCATION },
    { L"Lock Owner", DBPROP_INIT_LOCKOWNER },
    { L"Mask Password", DBPROP_AUTH_MASK_PASSWORD },
    { L"Mode", DBPROP_INIT_MODE },
    { L"OLE DB Services", DBPROP_INIT_OLEDBSERVICES },
    { L"Password", DBPROP_AUTH_PASSWORD },
    { L"Persist Encrypted", DBPROP_AUTH_PERSIST_ENCRYPTED },
    { L"Persist Security Info", DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO },
    { L"Prompt", DBPROP_INIT_PROMPT },
    { L"Protection Level", DBPROP_INIT_PROTECTION_LEVEL },
    { L"User ID", DBPROP_AUTH_USERID },
    { L"Window Handle", DBPROP_INIT_HWND },
};

static const NAMED_VALUE ModeNames[] =
{
    { L"ReadWrite", DB_MODE_READWRITE },
    { L"Read", DB_MODE_READ },
    { L"Write", DB_MODE_WRITE },
    { L"Share Deny Read", DB_MODE_SHARE_DENY_READ },
    { L"Share Deny Write", DB_MODE_SHARE_DENY_WRITE },
    { L"Share Deny None", DB_MODE_SHARE_DENY_NONE },
    { L"Share Exclusive", DB_MODE_SHARE_EXCLUSIVE },
    { NULL }
};

static const NAMED_VALUE PromptNames[] =
{
    { L"Prompt", DBPROMPT_PROMPT },
    { L"Complete", DBPROMPT_COMPLETE },
    { L"CompleteRequired", DBPROMPT_COMPLETEREQUIRED },
    { L"NoPrompt", DBPROMPT_NOPROMPT },
    { NULL }
};

static const NAMED_VALUE ImpersonationNames[] =
{
    { L"Anonymous", DB_IMP_LEVEL_ANONYMOUS },
    { L"Identify", DB_IMP_LEVEL_IDENTIFY },
    { L"Impersonate", DB_IMP_LEVEL_IMPERSONATE },
    { L"Delegate", DB_IMP_LEVEL_DELEGATE },
    { NULL }
};

static const NAMED_VALUE ProtectionNames[] =
{
    { L"None", DB_PROT_LEVEL_NONE },
    { L"Connect", DB_PROT_LEVEL_CONNECT },
    { L"Call", DB_PROT_LEVEL_CALL },
    { L"Pkt", DB_PROT_LEVEL_PKT },
    { L"Pkt Integrity", DB_PROT_LEVEL_PKT_INTEGRITY },
    { L"Pkt Privacy", DB_PROT_LEVEL_PKT_PRIVACY },
    { NULL }
};

static const NAMED_VALUE ServicesNames[] =
{
    { L"EnableAll", DBPROPVAL_OS_ENABLEALL },
    { NULL }
};

static const WCHAR StorageHeader[] =
    L"\xfeff[oledb]\r\n; Everything after this line is an OLE DB initstring\r\n";
#define STORAGE_HEADER_LENGTH (ARRAY_SIZE(StorageHeader) - 1)

static void Buffer_Append(TEXT_BUFFER *Buffer, const WCHAR *Text, SIZE_T Length)
{
    if (Buffer->Failed)
        return;

    if (Buffer->Capacity - Buffer->Length <= Length)
    {
        SIZE_T Capacity = Buffer->Length + Length + 128;
        WCHAR *Grown = CoTaskMemRealloc(Buffer->Text, Capacity * sizeof(WCHAR));

        if (!Grown)
        {
            Buffer->Failed = TRUE;
            return;
        }
        Buffer->Text = Grown;
        Buffer->Capacity = Capacity;
    }
    memcpy(Buffer->Text + Buffer->Length, Text, Length * sizeof(WCHAR));
    Buffer->Length += Length;
    Buffer->Text[Buffer->Length] = UNICODE_NULL;
}

static void Buffer_AppendString(TEXT_BUFFER *Buffer, const WCHAR *Text)
{
    Buffer_Append(Buffer, Text, wcslen(Text));
}

static void ReportError(HRESULT Status)
{
    ICreateErrorInfo *Create;
    IErrorInfo *Info;
    WCHAR Text[256] = L"";
    UINT Id = 0;

    if (Status == DB_E_BADINITSTRING)
        Id = IDS_ERROR_BADINITSTRING;
    else if (Status == DB_E_ERRORSOCCURRED)
        Id = IDS_ERROR_PROPERTIES;
    else if (Status == DB_E_MISMATCHEDPROVIDER)
        Id = IDS_ERROR_MISMATCHEDPROVIDER;

    if (Id)
    {
        LoadStringW(instance, Id, Text, ARRAY_SIZE(Text));
    }
    else
    {
        DWORD Length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Status, 0,
                                      Text, ARRAY_SIZE(Text), NULL);

        while (Length && iswspace(Text[Length - 1]))
            Text[--Length] = UNICODE_NULL;
    }

    if (FAILED(CreateErrorInfo(&Create)))
        return;
    ICreateErrorInfo_SetDescription(Create, Text);
    LoadStringW(instance, IDS_ERROR_SOURCE, Text, ARRAY_SIZE(Text));
    ICreateErrorInfo_SetSource(Create, Text);
    if (SUCCEEDED(ICreateErrorInfo_QueryInterface(Create, &IID_IErrorInfo, (void **)&Info)))
    {
        SetErrorInfo(0, Info);
        IErrorInfo_Release(Info);
    }
    ICreateErrorInfo_Release(Create);
}

void free_property_sets(ULONG Count, DBPROPSET *Sets)
{
    ULONG i, j;

    if (!Sets)
        return;
    for (i = 0; i < Count; i++)
    {
        for (j = 0; Sets[i].rgProperties && j < Sets[i].cProperties; j++)
            VariantClear(&Sets[i].rgProperties[j].vValue);
        CoTaskMemFree(Sets[i].rgProperties);
    }
    CoTaskMemFree(Sets);
}

void free_property_info(ULONG Count, DBPROPINFOSET *Sets, WCHAR *Descriptions)
{
    ULONG i, j;

    for (i = 0; Sets && i < Count; i++)
    {
        for (j = 0; Sets[i].rgPropertyInfos && j < Sets[i].cPropertyInfos; j++)
            VariantClear(&Sets[i].rgPropertyInfos[j].vValues);
        CoTaskMemFree(Sets[i].rgPropertyInfos);
    }
    CoTaskMemFree(Sets);
    CoTaskMemFree(Descriptions);
}

HRESULT get_init_property_info(IDBProperties *Properties, ULONG *Count, DBPROPINFOSET **Sets, WCHAR **Descriptions)
{
    DBPROPIDSET Request;
    HRESULT Status;

    Request.rgPropertyIDs = NULL;
    Request.cPropertyIDs = 0;
    Request.guidPropertySet = DBPROPSET_DBINITALL;
    *Count = 0;
    *Sets = NULL;
    *Descriptions = NULL;
    Status = IDBProperties_GetPropertyInfo(Properties, 1, &Request, Count, Sets, Descriptions);
    if (SUCCEEDED(Status) && *Count && !*Sets)
        Status = E_FAIL;
    if (FAILED(Status))
        WARN("GetPropertyInfo failed, hr %#lx\n", Status);
    return Status;
}

static BSTR AllocTrimmed(const WCHAR *Start, const WCHAR *End)
{
    while (End > Start && iswspace(End[-1]))
        End--;
    return SysAllocStringLen(Start, (UINT)(End - Start));
}

static BSTR AllocUnescaped(const WCHAR *Start, const WCHAR *End, WCHAR Escaped)
{
    BSTR Text = SysAllocStringLen(NULL, (UINT)(End - Start));
    BSTR Result;
    WCHAR *Out = Text;

    if (!Text)
        return NULL;
    while (Start < End)
    {
        *Out++ = *Start;
        Start += (*Start == Escaped) ? 2 : 1;
    }
    Result = SysAllocStringLen(Text, (UINT)(Out - Text));
    SysFreeString(Text);
    return Result;
}

static void InitString_Free(INIT_STRING *String)
{
    ULONG i;

    for (i = 0; i < String->Count; i++)
    {
        SysFreeString(String->Pairs[i].Name);
        SysFreeString(String->Pairs[i].Value);
    }
    free(String->Pairs);
}

static HRESULT ParsePair(const WCHAR **Position, INIT_PAIR *Pair)
{
    const WCHAR *Start = *Position, *Scan, *End;

    Pair->Raw = Start;
    for (Scan = Start; *Scan; Scan++)
    {
        if (*Scan != '=')
            continue;
        if (Scan[1] != '=')
            break;
        Scan++;
    }
    if (!*Scan)
        return DB_E_BADINITSTRING;

    for (End = Scan; End > Start && iswspace(End[-1]); End--)
        ;
    if (End == Start)
        return DB_E_BADINITSTRING;
    Pair->Name = AllocUnescaped(Start, End, '=');
    if (!Pair->Name)
        return E_OUTOFMEMORY;

    for (Scan++; iswspace(*Scan); Scan++)
        ;
    Start = Scan;
    if (*Scan == '"' || *Scan == '\'')
    {
        WCHAR Quote = *Scan;

        Pair->Quoted = TRUE;
        for (Start = ++Scan; *Scan; Scan++)
        {
            if (*Scan != Quote)
                continue;
            if (Scan[1] != Quote)
                break;
            Scan++;
        }
        if (!*Scan)
            return DB_E_BADINITSTRING;
        Pair->Value = AllocUnescaped(Start, Scan, Quote);
        for (Scan++; iswspace(*Scan); Scan++)
            ;
        if (*Scan && *Scan != ';')
            return DB_E_BADINITSTRING;
    }
    else
    {
        while (*Scan && *Scan != ';')
            Scan++;
        Pair->Value = AllocTrimmed(Start, Scan);
    }
    if (!Pair->Value)
        return E_OUTOFMEMORY;

    Pair->RawLength = Scan - Pair->Raw;
    *Position = Scan;
    return S_OK;
}

static HRESULT InitString_Parse(const WCHAR *Text, INIT_STRING *String)
{
    const WCHAR *Position;
    ULONG Maximum = 0, i;
    HRESULT Status;

    memset(String, 0, sizeof(*String));
    for (Position = Text; *Position; Position++)
        Maximum += *Position == '=';
    String->Pairs = calloc(Maximum + 1, sizeof(*String->Pairs));
    if (!String->Pairs)
        return E_OUTOFMEMORY;

    for (Position = Text;;)
    {
        INIT_PAIR *Pair;

        while (*Position == ';' || iswspace(*Position))
            Position++;
        if (!*Position)
            return S_OK;

        Pair = &String->Pairs[String->Count++];
        Status = ParsePair(&Position, Pair);
        if (FAILED(Status))
            return Status;

        if (!_wcsicmp(Pair->Name, L"Provider"))
        {
            if (!*Pair->Value)
                return DB_E_BADINITSTRING;
            String->Provider = Pair->Value;
            continue;
        }
        String->HasProperties = TRUE;
        for (i = 0; i < ARRAY_SIZE(KnownProperties); i++)
        {
            if (!_wcsicmp(Pair->Name, KnownProperties[i].Name))
            {
                Pair->Known = TRUE;
                Pair->Id = KnownProperties[i].Id;
                break;
            }
        }
    }
}

static BOOL ParseInteger(const WCHAR *Text, LONGLONG *Value)
{
    ULONGLONG Result = 0;
    BOOL Negative = *Text == '-';
    UINT Base = 10, Digit;

    if (*Text == '-' || *Text == '+')
        Text++;
    if (Text[0] == '0' && (Text[1] == 'x' || Text[1] == 'X'))
    {
        Base = 16;
        Text += 2;
    }
    if (!*Text)
        return FALSE;
    for (; *Text; Text++)
    {
        if (*Text >= '0' && *Text <= '9')
            Digit = *Text - '0';
        else if (Base == 16 && *Text >= 'a' && *Text <= 'f')
            Digit = *Text - 'a' + 10;
        else if (Base == 16 && *Text >= 'A' && *Text <= 'F')
            Digit = *Text - 'A' + 10;
        else
            return FALSE;
        if (Result > (MAXLONGLONG - Digit) / Base)
            return FALSE;
        Result = Result * Base + Digit;
    }
    *Value = Negative ? -(LONGLONG)Result : (LONGLONG)Result;
    return TRUE;
}

static BOOL ParseNamedValue(const NAMED_VALUE *Names, const WCHAR *Text, LONGLONG *Value)
{
    for (; Names && Names->Name; Names++)
    {
        if (!_wcsicmp(Text, Names->Name))
        {
            *Value = Names->Value;
            return TRUE;
        }
    }
    return ParseInteger(Text, Value);
}

static HRESULT ParseMode(const WCHAR *Text, LONGLONG *Value)
{
    BOOL Any = FALSE;

    *Value = 0;
    for (;;)
    {
        const WCHAR *End;
        LONGLONG Flag;
        BSTR Token;
        BOOL Valid;

        while (iswspace(*Text))
            Text++;
        for (End = Text; *End && *End != '|'; End++)
            ;
        if (End != Text)
        {
            Token = AllocTrimmed(Text, End);
            if (!Token)
                return E_OUTOFMEMORY;
            Valid = ParseNamedValue(ModeNames, Token, &Flag);
            SysFreeString(Token);
            if (!Valid)
                return DB_E_BADINITSTRING;
            *Value |= Flag;
            Any = TRUE;
        }
        if (!*End)
            return Any ? S_OK : DB_E_BADINITSTRING;
        Text = End + 1;
    }
}

static const NAMED_VALUE *GetValueNames(DBPROPID Id)
{
    switch (Id)
    {
        case DBPROP_INIT_PROMPT:
            return PromptNames;
        case DBPROP_INIT_IMPERSONATION_LEVEL:
            return ImpersonationNames;
        case DBPROP_INIT_PROTECTION_LEVEL:
            return ProtectionNames;
        case DBPROP_INIT_OLEDBSERVICES:
            return ServicesNames;
        default:
            return NULL;
    }
}

static HRESULT ConvertValue(const INIT_PAIR *Pair, VARIANT *Value)
{
    LONGLONG Integer;
    HRESULT Status;
    VARIANT Source;

    VariantInit(Value);
    if (!*Pair->Value && !Pair->Quoted)
        return S_OK;

    switch (Pair->Info->vtType)
    {
        case VT_BSTR:
            V_BSTR(Value) = SysAllocStringLen(Pair->Value, SysStringLen(Pair->Value));
            if (!V_BSTR(Value))
                return E_OUTOFMEMORY;
            V_VT(Value) = VT_BSTR;
            return S_OK;

        case VT_BOOL:
            if (!_wcsicmp(Pair->Value, L"True"))
                Integer = VARIANT_TRUE;
            else if (!_wcsicmp(Pair->Value, L"False"))
                Integer = VARIANT_FALSE;
            else if (!ParseInteger(Pair->Value, &Integer) || (Integer != VARIANT_TRUE && Integer != VARIANT_FALSE))
                return DB_E_BADINITSTRING;
            V_VT(Value) = VT_BOOL;
            V_BOOL(Value) = (VARIANT_BOOL)Integer;
            return S_OK;

        case VT_I1:
        case VT_I2:
        case VT_I4:
        case VT_I8:
        case VT_INT:
        case VT_UI1:
        case VT_UI2:
        case VT_UI4:
        case VT_UI8:
        case VT_UINT:
            if (Pair->Known && Pair->Id == DBPROP_INIT_MODE)
            {
                Status = ParseMode(Pair->Value, &Integer);
                if (FAILED(Status))
                    return Status;
            }
            else if (!ParseNamedValue(Pair->Known ? GetValueNames(Pair->Id) : NULL, Pair->Value, &Integer))
            {
                return DB_E_BADINITSTRING;
            }
            V_VT(&Source) = VT_I8;
            V_I8(&Source) = Integer;
            break;

        default:
            V_VT(&Source) = VT_BSTR;
            V_BSTR(&Source) = Pair->Value;
            break;
    }

    Status = VariantChangeTypeEx(Value, &Source, LOCALE_INVARIANT, 0, Pair->Info->vtType);
    if (Status == E_OUTOFMEMORY)
        return Status;
    return FAILED(Status) ? DB_E_BADINITSTRING : S_OK;
}

static const DBPROPINFO *FindPropertyInfo(ULONG Count, const DBPROPINFOSET *Sets, const INIT_PAIR *Pair)
{
    ULONG i, j;

    for (i = 0; Sets && i < Count; i++)
    {
        if (Pair->Known && !IsEqualGUID(&Sets[i].guidPropertySet, &DBPROPSET_DBINIT))
            continue;
        for (j = 0; j < Sets[i].cPropertyInfos; j++)
        {
            const DBPROPINFO *Info = &Sets[i].rgPropertyInfos[j];

            if (Info->dwFlags == DBPROPFLAGS_NOTSUPPORTED)
                continue;
            if (Pair->Known ? Info->dwPropertyID == Pair->Id :
                              Info->pwszDescription && !_wcsicmp(Info->pwszDescription, Pair->Name))
            {
                return Info;
            }
        }
    }
    return NULL;
}

BOOL get_provider_services(REFCLSID Clsid, DWORD *Services)
{
    WCHAR Path[64] = L"CLSID\\";
    DWORD Size = sizeof(*Services);

    StringFromGUID2(Clsid, Path + 6, ARRAY_SIZE(Path) - 6);
    return !RegGetValueW(HKEY_CLASSES_ROOT, Path, L"OLEDB_SERVICES", RRF_RT_REG_DWORD, NULL, Services, &Size);
}

static const DBPROPINFO *FindServiceInfo(const INIT_PAIR *Pair)
{
    static const DBPROPINFO Infos[] =
    {
        { NULL, DBPROP_INIT_OLEDBSERVICES, 0, VT_I4 },
        { NULL, DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO, 0, VT_BOOL },
    };
    ULONG i;

    for (i = 0; Pair->Known && i < ARRAY_SIZE(Infos); i++)
    {
        if (Infos[i].dwPropertyID == Pair->Id)
            return &Infos[i];
    }
    return NULL;
}

static HRESULT ResolvePairs(INIT_STRING *String, BOOL Services, ULONG Count, const DBPROPINFOSET *Sets,
                            const DBPROPINFO **ExtendedInfo, BSTR *Extended)
{
    const INIT_PAIR *Explicit = NULL;
    TEXT_BUFFER Buffer = { 0 };
    INIT_PAIR Search = { 0 };
    BOOL Unsupported = FALSE;
    ULONG i;

    *Extended = NULL;
    Search.Known = TRUE;
    Search.Id = DBPROP_INIT_PROVIDERSTRING;
    *ExtendedInfo = FindPropertyInfo(Count, Sets, &Search);

    for (i = 0; i < String->Count; i++)
    {
        INIT_PAIR *Pair = &String->Pairs[i];

        if (!_wcsicmp(Pair->Name, L"Provider"))
            continue;
        Pair->Info = FindPropertyInfo(Count, Sets, Pair);
        if (Pair->Info)
        {
            if (Pair->Info == *ExtendedInfo)
                Explicit = Pair;
        }
        else if (Services && FindServiceInfo(Pair))
        {
            Pair->Info = FindServiceInfo(Pair);
        }
        else if (Pair->Known && Pair->Id != DBPROP_INIT_LCID)
        {
            WARN("%s is not supported by the provider\n", debugstr_w(Pair->Name));
            Unsupported = TRUE;
        }
        else
        {
            if (Buffer.Length)
                Buffer_AppendString(&Buffer, L";");
            Buffer_Append(&Buffer, Pair->Raw, Pair->RawLength);
        }
    }

    if (Buffer.Length && Explicit)
    {
        Buffer_AppendString(&Buffer, L";");
        Buffer_AppendString(&Buffer, Explicit->Value);
    }
    if (Buffer.Length && !Buffer.Failed)
        *Extended = SysAllocStringLen(Buffer.Text, (UINT)Buffer.Length);
    CoTaskMemFree(Buffer.Text);
    if (Buffer.Failed || (Buffer.Length && !*Extended))
        return E_OUTOFMEMORY;
    if (Unsupported || (*Extended && !*ExtendedInfo))
    {
        SysFreeString(*Extended);
        *Extended = NULL;
        return DB_E_ERRORSOCCURRED;
    }
    return S_OK;
}

static HRESULT CheckServiceValues(const INIT_STRING *String)
{
    HRESULT Status;
    VARIANT Value;
    ULONG i, j;

    for (i = 0; i < String->Count; i++)
    {
        const INIT_PAIR *Pair = &String->Pairs[i];

        if (!Pair->Info || Pair->Info != FindServiceInfo(Pair))
            continue;
        for (j = i + 1; j < String->Count && String->Pairs[j].Info != Pair->Info; j++);
        if (j < String->Count)
            continue;
        Status = ConvertValue(Pair, &Value);
        if (FAILED(Status))
            return Status;
    }
    return S_OK;
}

static HRESULT BuildPropertySets(const INIT_STRING *String, ULONG InfoCount, const DBPROPINFOSET *InfoSets,
                                 const DBPROPINFO *ExtendedInfo, BSTR Extended, ULONG *Count, DBPROPSET **Sets)
{
    HRESULT Status = S_OK;
    ULONG i, j, k;

    *Count = 0;
    *Sets = CoTaskMemAlloc(InfoCount * sizeof(**Sets));
    if (!*Sets)
        return E_OUTOFMEMORY;
    Status = CheckServiceValues(String);
    if (FAILED(Status))
        return Status;

    for (i = 0; i < InfoCount; i++)
    {
        DBPROPSET *Set = &(*Sets)[*Count];

        Set->guidPropertySet = InfoSets[i].guidPropertySet;
        Set->cProperties = 0;
        Set->rgProperties = CoTaskMemAlloc(max(InfoSets[i].cPropertyInfos, 1) * sizeof(DBPROP));
        if (!Set->rgProperties)
            return E_OUTOFMEMORY;
        (*Count)++;

        for (j = 0; j < InfoSets[i].cPropertyInfos; j++)
        {
            const DBPROPINFO *Info = &InfoSets[i].rgPropertyInfos[j];
            DBPROP *Property = &Set->rgProperties[Set->cProperties];

            memset(Property, 0, sizeof(*Property));
            Property->dwPropertyID = Info->dwPropertyID;
            Property->dwOptions = DBPROPOPTIONS_REQUIRED;
            if (Extended && Info == ExtendedInfo)
            {
                V_BSTR(&Property->vValue) = SysAllocStringLen(Extended, SysStringLen(Extended));
                if (!V_BSTR(&Property->vValue))
                    return E_OUTOFMEMORY;
                V_VT(&Property->vValue) = VT_BSTR;
                Set->cProperties++;
                continue;
            }
            for (k = String->Count; k; k--)
            {
                if (String->Pairs[k - 1].Info == Info)
                    break;
            }
            if (!k)
                continue;
            Status = ConvertValue(&String->Pairs[k - 1], &Property->vValue);
            if (FAILED(Status))
                return Status;
            Set->cProperties++;
        }

        if (!Set->cProperties)
        {
            CoTaskMemFree(Set->rgProperties);
            (*Count)--;
        }
    }
    return S_OK;
}

static HRESULT ApplyProperties(IUnknown *Source, IDBProperties *Description, REFCLSID Clsid, INIT_STRING *String)
{
    const DBPROPINFO *ExtendedInfo;
    IDBProperties *Properties;
    DBPROPINFOSET *InfoSets;
    ULONG InfoCount, Count;
    WCHAR *Descriptions;
    BSTR Extended;
    DBPROPSET *Sets;
    HRESULT Status;
    DWORD Services;

    Status = IUnknown_QueryInterface(Source, &IID_IDBProperties, (void **)&Properties);
    if (FAILED(Status))
        return Status;

    Status = get_init_property_info(Description ? Description : Properties, &InfoCount, &InfoSets, &Descriptions);
    if (SUCCEEDED(Status))
        Status = ResolvePairs(String, get_provider_services(Clsid, &Services), InfoCount, InfoSets, &ExtendedInfo, &Extended);
    if (SUCCEEDED(Status))
    {
        Status = BuildPropertySets(String, InfoCount, InfoSets, ExtendedInfo, Extended, &Count, &Sets);
        if (SUCCEEDED(Status) && Count)
        {
            Status = IDBProperties_SetProperties(Properties, Count, Sets);
            if (Status == DB_S_ERRORSOCCURRED)
                Status = DB_E_ERRORSOCCURRED;
            else if (SUCCEEDED(Status))
                Status = S_OK;
        }
        free_property_sets(Count, Sets);
        SysFreeString(Extended);
    }
    free_property_info(InfoCount, InfoSets, Descriptions);
    IDBProperties_Release(Properties);
    return Status;
}

static HRESULT GetSourceClass(IUnknown *Source, CLSID *Clsid)
{
    IPersist *Persist;
    HRESULT Status;

    Status = IUnknown_QueryInterface(Source, &IID_IPersist, (void **)&Persist);
    if (FAILED(Status))
        return Status;
    Status = IPersist_GetClassID(Persist, Clsid);
    IPersist_Release(Persist);
    return Status;
}

static HRESULT GetProviderClass(const WCHAR *Provider, CLSID *Clsid)
{
    if (*Provider == '{' || FAILED(CLSIDFromProgID(Provider, Clsid)))
    {
        WARN("provider %s is not registered\n", debugstr_w(Provider));
        return REGDB_E_CLASSNOTREG;
    }
    return S_OK;
}

static HRESULT CheckExistingSource(IUnknown *Source, const WCHAR *Provider, CLSID *Existing,
                                   IDBProperties **Description)
{
    IDBProperties *Other;
    CLSID Clsid;
    HRESULT Status;

    Status = GetSourceClass(Source, Existing);
    if (FAILED(Status))
        return Status;
    Status = create_db_instance(Existing, NULL, CLSCTX_INPROC_SERVER, &IID_IDBProperties, (IUnknown **)Description);
    if (FAILED(Status) || !Provider)
        return Status;

    Status = GetProviderClass(Provider, &Clsid);
    if (FAILED(Status) || IsEqualCLSID(&Clsid, Existing))
        return Status;
    Status = CoCreateInstance(&Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IDBProperties, (void **)&Other);
    if (FAILED(Status))
        return Status;
    IDBProperties_Release(Other);
    return DB_E_MISMATCHEDPROVIDER;
}

HRESULT create_db_instance(REFCLSID clsid, IUnknown *outer, DWORD clsctx, REFIID riid, IUnknown **datasource)
{
    IUnknown *Created = NULL;
    HRESULT Status;
    DWORD Services;

    if (!datasource)
        return E_INVALIDARG;
    if (outer && !IsEqualIID(riid, &IID_IUnknown))
        return DB_E_NOAGGREGATION;
    if (!clsctx)
        return REGDB_E_CLASSNOTREG;

    Status = E_FAIL;
    if (!outer && get_provider_services(clsid, &Services))
        Status = create_service_source(clsid, clsctx, riid, &Created);
    if (FAILED(Status))
        Status = CoCreateInstance(clsid, outer, clsctx, riid, (void **)&Created);
    if (SUCCEEDED(Status))
        *datasource = Created;
    return Status;
}

HRESULT create_db_instance_ex(REFCLSID clsid, IUnknown *outer, DWORD clsctx, COSERVERINFO *server_info, DWORD cmq,
                              MULTI_QI *results)
{
    HRESULT Status;
    DWORD i;

    if (!cmq || !results)
        return E_INVALIDARG;
    for (i = 0; i < cmq; i++)
    {
        if (!results[i].pIID)
            return E_INVALIDARG;
    }
    for (i = 0; i < cmq; i++)
    {
        results[i].pItf = NULL;
        results[i].hr = S_OK;
    }
    Status = REGDB_E_CLASSNOTREG;
    if (clsctx)
        Status = CoCreateInstanceEx(clsid, outer, clsctx, server_info, cmq, results);
    if (FAILED(Status) && Status != E_NOINTERFACE)
    {
        for (i = 0; i < cmq; i++)
            results[i].hr = Status;
    }
    return Status;
}

static HRESULT GetDataSourceFromString(IUnknown *Outer, DWORD Context, const WCHAR *Text, REFIID Iid,
                                       IUnknown **DataSource)
{
    IDBProperties *Description = NULL;
    INIT_STRING String;
    IUnknown *Source;
    HRESULT Status;
    CLSID Clsid;

    if (!DataSource || !Context || (*DataSource && !Text))
        return E_INVALIDARG;

    Status = InitString_Parse(Text ? Text : L"", &String);
    if (SUCCEEDED(Status) && *DataSource)
    {
        Status = CheckExistingSource(*DataSource, String.Provider, &Clsid, &Description);
        if (SUCCEEDED(Status) && String.HasProperties)
            Status = ApplyProperties(*DataSource, Description, &Clsid, &String);
        if (Description)
            IDBProperties_Release(Description);
    }
    else if (SUCCEEDED(Status))
    {
        Status = GetProviderClass(String.Provider ? String.Provider : L"MSDASQL", &Clsid);
        if (SUCCEEDED(Status))
            Status = create_db_instance(&Clsid, Outer, Context, Iid, &Source);
        if (SUCCEEDED(Status))
        {
            if (String.HasProperties)
                Status = ApplyProperties(Source, NULL, &Clsid, &String);
            if (SUCCEEDED(Status))
                *DataSource = Source;
            else
                IUnknown_Release(Source);
        }
    }
    InitString_Free(&String);
    return Status;
}

HRESULT get_data_source(IUnknown *outer, DWORD clsctx, LPCOLESTR initstring, REFIID riid, IUnknown **datasource)
{
    IErrorInfo *Info;
    HRESULT Status;

    SetErrorInfo(0, NULL);
    Status = GetDataSourceFromString(outer, clsctx, initstring, riid, datasource);
    if (SUCCEEDED(Status))
        return Status;

    WARN("failed, hr %#lx\n", Status);
    if (GetErrorInfo(0, &Info) == S_OK)
    {
        SetErrorInfo(0, Info);
        IErrorInfo_Release(Info);
    }
    else
    {
        ReportError(Status);
    }
    return Status;
}

static BOOL IsHiddenProperty(DBPROPID Id)
{
    return Id == DBPROP_INIT_ASYNCH || Id == DBPROP_INIT_GENERALTIMEOUT || Id == DBPROP_INIT_HWND ||
           Id == DBPROP_INIT_LCID || Id == DBPROP_INIT_OLEDBSERVICES || Id == DBPROP_INIT_PROMPT ||
           Id == DBPROP_INIT_TIMEOUT;
}

static void AppendQuoted(TEXT_BUFFER *Buffer, const WCHAR *Value)
{
    SIZE_T Length = wcslen(Value);

    if (Length && !iswspace(Value[0]) && !iswspace(Value[Length - 1]) && !wcspbrk(Value, L";=\"'"))
    {
        Buffer_Append(Buffer, Value, Length);
        return;
    }
    Buffer_AppendString(Buffer, L"\"");
    for (; *Value; Value++)
        Buffer_Append(Buffer, *Value == '"' ? L"\"\"" : Value, *Value == '"' ? 2 : 1);
    Buffer_AppendString(Buffer, L"\"");
}

static BOOL AppendModeNames(TEXT_BUFFER *Buffer, LONG Mode)
{
    BOOL Any = FALSE;
    ULONG i;

    for (i = 0; ModeNames[i].Name; i++)
    {
        if (ModeNames[i].Value == DB_MODE_SHARE_EXCLUSIVE || (Mode & ModeNames[i].Value) != ModeNames[i].Value)
            continue;
        if (Any)
            Buffer_AppendString(Buffer, L"|");
        Buffer_AppendString(Buffer, ModeNames[i].Name);
        Mode &= ~ModeNames[i].Value;
        Any = TRUE;
    }
    return Any;
}

static HRESULT AppendValue(TEXT_BUFFER *Buffer, BOOL Init, DBPROPID Id, const VARIANT *Value)
{
    const NAMED_VALUE *Names;
    HRESULT Status;
    VARIANT Text;

    if (V_VT(Value) == VT_BOOL)
    {
        Buffer_AppendString(Buffer, V_BOOL(Value) ? L"True" : L"False");
        return S_OK;
    }
    if (Init && V_VT(Value) == VT_I4)
    {
        if (Id == DBPROP_INIT_MODE && AppendModeNames(Buffer, V_I4(Value)))
            return S_OK;
        for (Names = GetValueNames(Id); Names && Names->Name; Names++)
        {
            if (Names->Value == V_I4(Value))
            {
                Buffer_AppendString(Buffer, Names->Name);
                return S_OK;
            }
        }
    }

    VariantInit(&Text);
    Status = VariantChangeTypeEx(&Text, Value, LOCALE_INVARIANT, 0, VT_BSTR);
    if (FAILED(Status))
        return E_FAIL;
    AppendQuoted(Buffer, V_BSTR(&Text) ? V_BSTR(&Text) : L"");
    VariantClear(&Text);
    return S_OK;
}

BOOL same_property_value(const VARIANT *first, const VARIANT *second)
{
    if (V_VT(first) != V_VT(second))
        return FALSE;
    switch (V_VT(first))
    {
        case VT_EMPTY:
        case VT_NULL:
            return TRUE;
        case VT_BSTR:
            return SysStringByteLen(V_BSTR(first)) == SysStringByteLen(V_BSTR(second)) &&
                   !memcmp(V_BSTR(first) ? V_BSTR(first) : L"", V_BSTR(second) ? V_BSTR(second) : L"",
                           SysStringByteLen(V_BSTR(first)));
        case VT_BOOL:
        case VT_I2:
        case VT_UI2:
            return V_UI2(first) == V_UI2(second);
        case VT_I1:
        case VT_UI1:
            return V_UI1(first) == V_UI1(second);
        case VT_I4:
        case VT_UI4:
        case VT_INT:
        case VT_UINT:
            return V_UI4(first) == V_UI4(second);
        case VT_I8:
        case VT_UI8:
            return V_UI8(first) == V_UI8(second);
        default:
            return FALSE;
    }
}

BOOL get_property_value_name(DBPROPID id, ULONG index, const WCHAR **name, LONG *value)
{
    const NAMED_VALUE *Names = GetValueNames(id);
    ULONG i;

    for (i = 0; Names && Names[i].Name; i++)
    {
        if (i != index)
            continue;
        *name = Names[i].Name;
        *value = Names[i].Value;
        return TRUE;
    }
    return FALSE;
}

HRESULT parse_property_value(const DBPROPINFO *info, BOOL init, const WCHAR *text, VARIANT *value)
{
    INIT_PAIR Pair = { 0 };
    HRESULT Status;

    Pair.Value = SysAllocString(text);
    if (!Pair.Value)
        return E_OUTOFMEMORY;
    Pair.Known = init;
    Pair.Id = info->dwPropertyID;
    Pair.Info = info;
    Status = ConvertValue(&Pair, value);
    SysFreeString(Pair.Value);
    return Status;
}

HRESULT format_property_value(BOOL init, DBPROPID id, const VARIANT *value, WCHAR **text)
{
    TEXT_BUFFER Buffer = { 0 };
    HRESULT Status = S_OK;

    *text = NULL;
    if (V_VT(value) == VT_BSTR)
        Buffer_AppendString(&Buffer, V_BSTR(value) ? V_BSTR(value) : L"");
    else
        Status = AppendValue(&Buffer, init, id, value);
    if (SUCCEEDED(Status) && Buffer.Failed)
        Status = E_OUTOFMEMORY;
    if (FAILED(Status))
        CoTaskMemFree(Buffer.Text);
    else
        *text = Buffer.Text;
    return Status;
}

const VARIANT *find_property_value(ULONG Count, const DBPROPSET *Sets, REFGUID Set, DBPROPID Id)
{
    ULONG i, j;

    for (i = 0; Sets && i < Count; i++)
    {
        if (!IsEqualGUID(&Sets[i].guidPropertySet, Set))
            continue;
        for (j = 0; j < Sets[i].cProperties; j++)
        {
            const DBPROP *Property = &Sets[i].rgProperties[j];

            if (Property->dwPropertyID == Id && Property->dwStatus == DBPROPSTATUS_OK &&
                V_VT(&Property->vValue) != VT_EMPTY && V_VT(&Property->vValue) != VT_NULL)
            {
                return &Property->vValue;
            }
        }
    }
    return NULL;
}

HRESULT get_property_values(IDBProperties *Properties, ULONG InfoCount, const DBPROPINFOSET *InfoSets,
                            ULONG *Count, DBPROPSET **Sets)
{
    DBPROPIDSET *Requests;
    HRESULT Status = S_OK;
    ULONG i, j;

    *Count = 0;
    *Sets = NULL;
    if (!InfoCount)
        return S_OK;
    Requests = calloc(InfoCount, sizeof(*Requests));
    if (!Requests)
        return E_OUTOFMEMORY;
    for (i = 0; i < InfoCount; i++)
    {
        Requests[i].guidPropertySet = InfoSets[i].guidPropertySet;
        Requests[i].cPropertyIDs = InfoSets[i].cPropertyInfos;
        Requests[i].rgPropertyIDs = malloc(max(InfoSets[i].cPropertyInfos, 1) * sizeof(DBPROPID));
        if (!Requests[i].rgPropertyIDs)
        {
            Status = E_OUTOFMEMORY;
            break;
        }
        for (j = 0; j < InfoSets[i].cPropertyInfos; j++)
            Requests[i].rgPropertyIDs[j] = InfoSets[i].rgPropertyInfos[j].dwPropertyID;
    }
    if (SUCCEEDED(Status))
        Status = IDBProperties_GetProperties(Properties, InfoCount, Requests, Count, Sets);
    for (i = 0; i < InfoCount; i++)
        free(Requests[i].rgPropertyIDs);
    free(Requests);
    return Status == DB_E_ERRORSOCCURRED ? S_OK : Status;
}

static HRESULT AppendProperties(TEXT_BUFFER *Buffer, IDBProperties *Properties, BOOL IncludePassword)
{
    ULONG InfoCount, Count = 0, i, j;
    DBPROPINFOSET *InfoSets;
    DBPROPSET *Sets = NULL;
    WCHAR *Descriptions;
    const VARIANT *Value;
    HRESULT Status;

    Status = get_init_property_info(Properties, &InfoCount, &InfoSets, &Descriptions);
    if (SUCCEEDED(Status))
        Status = get_property_values(Properties, InfoCount, InfoSets, &Count, &Sets);

    Value = find_property_value(Count, Sets, &DBPROPSET_DBINIT, DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO);
    if (Value && V_VT(Value) == VT_BOOL && !V_BOOL(Value))
        IncludePassword = FALSE;

    for (i = 0; SUCCEEDED(Status) && i < InfoCount; i++)
    {
        BOOL Init = IsEqualGUID(&InfoSets[i].guidPropertySet, &DBPROPSET_DBINIT);

        for (j = 0; SUCCEEDED(Status) && j < InfoSets[i].cPropertyInfos; j++)
        {
            const DBPROPINFO *Info = &InfoSets[i].rgPropertyInfos[j];

            if (!Info->pwszDescription)
                continue;
            if (Init && (IsHiddenProperty(Info->dwPropertyID) ||
                         (Info->dwPropertyID == DBPROP_AUTH_PASSWORD && !IncludePassword)))
            {
                continue;
            }
            Value = find_property_value(Count, Sets, &InfoSets[i].guidPropertySet, Info->dwPropertyID);
            if (!Value)
                continue;
            Buffer_AppendString(Buffer, L";");
            Buffer_AppendString(Buffer, Info->pwszDescription);
            Buffer_AppendString(Buffer, L"=");
            Status = AppendValue(Buffer, Init, Info->dwPropertyID, Value);
        }
    }

    free_property_sets(Count, Sets);
    free_property_info(InfoCount, InfoSets, Descriptions);
    return Status;
}

HRESULT get_initialization_string(IUnknown *datasource, BOOL include_password, WCHAR **initstring)
{
    TEXT_BUFFER Buffer = { 0 };
    IDBProperties *Properties;
    WCHAR *ProgId;
    HRESULT Status;
    CLSID Clsid;

    if (!datasource || !initstring)
        return E_INVALIDARG;
    *initstring = NULL;

    Status = GetSourceClass(datasource, &Clsid);
    if (FAILED(Status))
        return Status;
    Status = IUnknown_QueryInterface(datasource, &IID_IDBProperties, (void **)&Properties);
    if (FAILED(Status))
        return Status;
    Status = ProgIDFromCLSID(&Clsid, &ProgId);
    if (SUCCEEDED(Status))
    {
        Buffer_AppendString(&Buffer, L"Provider=");
        Buffer_AppendString(&Buffer, ProgId);
        CoTaskMemFree(ProgId);
        Status = AppendProperties(&Buffer, Properties, include_password);
    }
    IDBProperties_Release(Properties);
    if (SUCCEEDED(Status) && Buffer.Failed)
        Status = E_OUTOFMEMORY;
    if (FAILED(Status))
    {
        CoTaskMemFree(Buffer.Text);
        return Status;
    }
    *initstring = Buffer.Text;
    return S_OK;
}

static HRESULT StorageError(DWORD Error)
{
    switch (Error)
    {
        case ERROR_ALREADY_EXISTS:
            Error = ERROR_FILE_EXISTS;
            break;
        case ERROR_INVALID_NAME:
            return STG_E_INVALIDNAME;
        case ERROR_NOT_ENOUGH_MEMORY:
            return E_OUTOFMEMORY;
    }
    return Error <= 0xff ? MAKE_HRESULT(SEVERITY_ERROR, FACILITY_STORAGE, Error) : HRESULT_FROM_WIN32(Error);
}

static HRESULT ReadStorage(HANDLE File, WCHAR **Text)
{
    LARGE_INTEGER Size;
    HRESULT Status = S_OK;
    WCHAR *Content;
    DWORD Read;
    SIZE_T Length;

    if (!GetFileSizeEx(File, &Size))
        return StorageError(GetLastError());
    if (Size.QuadPart <= STORAGE_HEADER_LENGTH * sizeof(WCHAR) || Size.QuadPart > MAXLONG)
        return STG_E_INVALIDHEADER;

    Content = CoTaskMemAlloc(Size.LowPart + sizeof(WCHAR));
    if (!Content)
        return E_OUTOFMEMORY;
    if (!ReadFile(File, Content, Size.LowPart, &Read, NULL))
        Status = StorageError(GetLastError());
    Length = Read / sizeof(WCHAR);
    if (SUCCEEDED(Status) &&
        (Length <= STORAGE_HEADER_LENGTH || _wcsnicmp(Content, StorageHeader, STORAGE_HEADER_LENGTH)))
    {
        Status = STG_E_INVALIDHEADER;
    }
    if (FAILED(Status))
    {
        CoTaskMemFree(Content);
        return Status;
    }

    Length -= STORAGE_HEADER_LENGTH;
    memmove(Content, Content + STORAGE_HEADER_LENGTH, Length * sizeof(WCHAR));
    if (Length >= 2 && Content[Length - 2] == '\r' && Content[Length - 1] == '\n')
        Length -= 2;
    Content[Length] = UNICODE_NULL;
    *Text = Content;
    return S_OK;
}

HRESULT load_string_from_storage(const WCHAR *filename, WCHAR **initstring)
{
    HRESULT Status;
    HANDLE File;

    if (!initstring)
        return E_INVALIDARG;
    *initstring = NULL;
    if (!filename)
        return E_INVALIDARG;

    File = CreateFileW(filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return StorageError(GetLastError());
    Status = ReadStorage(File, initstring);
    CloseHandle(File);
    return Status;
}

HRESULT write_string_to_storage(const WCHAR *filename, const WCHAR *initstring, DWORD disposition)
{
    TEXT_BUFFER Buffer = { 0 };
    HRESULT Status = S_OK;
    DWORD Size, Written;
    HANDLE File;

    if (!filename || !initstring || disposition < CREATE_NEW || disposition > TRUNCATE_EXISTING)
        return E_INVALIDARG;

    Buffer_AppendString(&Buffer, StorageHeader);
    Buffer_AppendString(&Buffer, initstring);
    Buffer_AppendString(&Buffer, L"\r\n");
    if (Buffer.Failed || Buffer.Length > MAXLONG / sizeof(WCHAR))
    {
        CoTaskMemFree(Buffer.Text);
        return E_OUTOFMEMORY;
    }

    File = CreateFileW(filename, GENERIC_WRITE, 0, NULL, disposition, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        Status = StorageError(GetLastError());
    }
    else
    {
        Size = (DWORD)(Buffer.Length * sizeof(WCHAR));
        if (!WriteFile(File, Buffer.Text, Size, &Written, NULL) || !SetEndOfFile(File))
            Status = StorageError(GetLastError());
        else if (Written != Size)
            Status = STG_E_MEDIUMFULL;
        CloseHandle(File);
    }
    CoTaskMemFree(Buffer.Text);
    return Status;
}
