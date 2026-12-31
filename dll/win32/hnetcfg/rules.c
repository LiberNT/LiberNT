/*
 * PROJECT:     LiberNT firewall configuration library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firewall rules and profile settings, kept in the registry in the format of [MS-GPFAS]
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "ole2.h"
#include "netfw.h"
#include "in6addr.h"
#include "inaddr.h"
#include "ip2string.h"

#include "wine/debug.h"
#include "hnetcfg_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(hnetcfg);

#define POLICY_KEY L"SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\FirewallPolicy\\"
#define RULE_VERSION L"v2.33|"
#define RULE_MAX_CHARS 4096
#define RULE_ID_CHARS 64
#define ADDRESS6_CHARS 65
#define PROTOCOL_ICMP4 1
#define PROTOCOL_ICMP6 58
#define INVALID_DATA HRESULT_FROM_WIN32(ERROR_INVALID_DATA)

const WCHAR FirewallRulesKey[] = POLICY_KEY L"FirewallRules";
const WCHAR ServiceRulesKey[] = POLICY_KEY L"RestrictedServices\\Configurable\\System";

typedef enum _RULE_STRING
{
    RuleName,
    RuleDescription,
    RuleApplication,
    RuleService,
    RuleLocalPorts,
    RuleRemotePorts,
    RuleLocalAddresses,
    RuleRemoteAddresses,
    RuleIcmp,
    RuleInterfaceTypes,
    RuleGroup,
    RuleOther,
    RuleStringCount
} RULE_STRING;

typedef enum _RULE_NUMBER
{
    RuleProtocol,
    RuleDirection,
    RuleEnabled,
    RuleProfiles,
    RuleAction,
    RuleEdge,
    RuleNumberCount
} RULE_NUMBER;

/* A condition that is NULL matches everything. RuleOther has the stored fields this file does not know. */
typedef struct _RULE_DATA
{
    PWSTR Strings[RuleStringCount];
    LONG Numbers[RuleNumberCount];
} RULE_DATA, *PRULE_DATA;

typedef struct _RULE
{
    INetFwRule INetFwRule_iface;
    LONG References;
    SRWLOCK Lock;
    RULE_DATA Data;
    BOOL Added;
    PCWSTR StoreKey;
    WCHAR Id[RULE_ID_CHARS];
} RULE, *PRULE;

typedef struct _TEXT_BUFFER
{
    ULONG Length;
    BOOL Overflow;
    WCHAR Text[RULE_MAX_CHARS];
} TEXT_BUFFER, *PTEXT_BUFFER;

static inline PRULE
RuleFromInterface(INetFwRule *iface)
{
    return CONTAINING_RECORD(iface, RULE, INetFwRule_iface);
}

static void
AppendText(PTEXT_BUFFER Buffer, PCWSTR Text, SIZE_T Length)
{
    if (Buffer->Overflow || Length >= RTL_NUMBER_OF(Buffer->Text) - Buffer->Length)
    {
        Buffer->Overflow = TRUE;
        return;
    }
    memcpy(Buffer->Text + Buffer->Length, Text, Length * sizeof(WCHAR));
    Buffer->Length += (ULONG)Length;
    Buffer->Text[Buffer->Length] = UNICODE_NULL;
}

static void
AppendString(PTEXT_BUFFER Buffer, PCWSTR Text)
{
    AppendText(Buffer, Text, wcslen(Text));
}

static void
AppendToken(PTEXT_BUFFER Buffer, PCWSTR Text, SIZE_T Length)
{
    if (Buffer->Length)
        AppendText(Buffer, L",", 1);
    AppendText(Buffer, Text, Length);
}

static PTEXT_BUFFER
AllocateText(void)
{
    PTEXT_BUFFER Buffer = malloc(sizeof(*Buffer));

    if (Buffer)
    {
        Buffer->Length = 0;
        Buffer->Overflow = FALSE;
        Buffer->Text[0] = UNICODE_NULL;
    }
    return Buffer;
}

static HRESULT
DuplicateText(PCWSTR Text, SIZE_T Length, PWSTR *Copy)
{
    *Copy = malloc((Length + 1) * sizeof(WCHAR));
    if (!*Copy)
        return E_OUTOFMEMORY;
    memcpy(*Copy, Text, Length * sizeof(WCHAR));
    (*Copy)[Length] = UNICODE_NULL;
    return S_OK;
}

static BOOL
TextEquals(PCWSTR Text, SIZE_T Length, PCWSTR Expected)
{
    return wcslen(Expected) == Length && !_wcsnicmp(Text, Expected, Length);
}

static PCWSTR
FindKeyword(const PCWSTR *Keywords, ULONG Count, PCWSTR Text, SIZE_T Length)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (TextEquals(Text, Length, Keywords[Index]))
            return Keywords[Index];
    }
    return NULL;
}

static BOOL
ParseNumber(PCWSTR Text, SIZE_T Length, ULONG Maximum, ULONG *Number)
{
    ULONG Value = 0;
    SIZE_T Index;

    if (!Length || Length > 9)
        return FALSE;
    for (Index = 0; Index < Length; Index++)
    {
        if (Text[Index] < L'0' || Text[Index] > L'9')
            return FALSE;
        Value = Value * 10 + (Text[Index] - L'0');
    }
    *Number = Value;
    return Value <= Maximum;
}

static SIZE_T
TokenLength(PCWSTR Text, WCHAR Separator)
{
    PCWSTR End = wcschr(Text, Separator);

    return End ? (SIZE_T)(End - Text) : wcslen(Text);
}

static const PCWSTR PortKeywords[] = { L"RPC", L"RPC-EPMap", L"Teredo" };
static const PCWSTR PortKeywords210[] = { L"IPHTTPSIn", L"IPHTTPSOut", L"IPTLSIn", L"IPTLSOut" };
static const PCWSTR PortKeywords220[] = { L"Ply2Disc", L"mDNS", L"DHCP", L"CortanaOut", L"TcpCDPSvc" };
static const PCWSTR AddressKeywords[] = { L"LocalSubnet", L"DNS", L"DHCP", L"WINS", L"DefaultGateway" };
static const PCWSTR InterfaceTypes[] = { L"Lan", L"Wireless", L"RemoteAccess" };

static PCWSTR
FindPortKeyword(PCWSTR Text, SIZE_T Length, PCWSTR *Suffix)
{
    PCWSTR Keyword;

    *Suffix = L"";
    Keyword = FindKeyword(PortKeywords, RTL_NUMBER_OF(PortKeywords), Text, Length);
    if (Keyword)
        return Keyword;
    *Suffix = L"2_10";
    Keyword = FindKeyword(PortKeywords210, RTL_NUMBER_OF(PortKeywords210), Text, Length);
    if (Keyword)
        return Keyword;
    *Suffix = L"2_20";
    return FindKeyword(PortKeywords220, RTL_NUMBER_OF(PortKeywords220), Text, Length);
}

static HRESULT
NormalizePort(PTEXT_BUFFER Buffer, PCWSTR Text, SIZE_T Length)
{
    PCWSTR Keyword, Suffix;
    ULONG First, Last;
    SIZE_T Dash;

    Keyword = FindPortKeyword(Text, Length, &Suffix);
    if (Keyword)
    {
        AppendToken(Buffer, Keyword, wcslen(Keyword));
        return S_OK;
    }
    for (Dash = 0; Dash < Length && Text[Dash] != L'-'; Dash++)
        ;
    if (!ParseNumber(Text, Dash, 65535, &First))
        return INVALID_DATA;
    if (Dash < Length)
    {
        if (!ParseNumber(Text + Dash + 1, Length - Dash - 1, 65535, &Last))
            return INVALID_DATA;
        if (First > Last)
            return E_INVALIDARG;
    }
    AppendToken(Buffer, Text, Length);
    return S_OK;
}

static HRESULT
NormalizeIcmp(PTEXT_BUFFER Buffer, PCWSTR Text, SIZE_T Length)
{
    ULONG Number;
    SIZE_T Colon;

    for (Colon = 0; Colon < Length && Text[Colon] != L':'; Colon++)
        ;
    if (!ParseNumber(Text, Colon, 255, &Number))
        return INVALID_DATA;
    if (Colon == Length)
        return E_INVALIDARG;
    if (!TextEquals(Text + Colon + 1, Length - Colon - 1, L"*") && !ParseNumber(Text + Colon + 1, Length - Colon - 1, 255, &Number))
        return INVALID_DATA;
    AppendToken(Buffer, Text, Length);
    return S_OK;
}

static BOOL
ParseAddress4(PCWSTR Text, IN_ADDR *Address)
{
    PCWSTR End;

    return RtlIpv4StringToAddressW(Text, TRUE, &End, Address) == 0 && !*End;
}

static BOOL
ParseAddress6(PCWSTR Text, IN6_ADDR *Address)
{
    PCWSTR End;

    return RtlIpv6StringToAddressW(Text, &End, Address) == 0 && !*End;
}

typedef enum _ADDRESS_KIND
{
    AddressKeyword,
    AddressSubnet4,
    AddressRange4,
    AddressSubnet6,
    AddressRange6,
    AddressKindCount,
    AddressInvalid = AddressKindCount
} ADDRESS_KIND;

static ADDRESS_KIND
NormalizeSubnet4(PCWSTR Second, IN_ADDR *First, PWSTR Result, SIZE_T Size)
{
    ULONG Prefix, Mask, Inverse;
    WCHAR Address[16], MaskText[16];
    IN_ADDR Value;

    if (!Second)
        Mask = 0xffffffff;
    else if (ParseNumber(Second, wcslen(Second), 32, &Prefix))
        Mask = Prefix ? 0xffffffff << (32 - Prefix) : 0;
    else if (ParseAddress4(Second, &Value))
        Mask = _byteswap_ulong(Value.S_un.S_addr);
    else
        return AddressInvalid;
    Inverse = ~Mask;
    if (Inverse & (Inverse + 1))
        return AddressInvalid;

    Value.S_un.S_addr = _byteswap_ulong(Mask);
    First->S_un.S_addr &= Value.S_un.S_addr;
    RtlIpv4AddressToStringW(First, Address);
    RtlIpv4AddressToStringW(&Value, MaskText);
    _snwprintf(Result, Size, L"%s/%s", Address, MaskText);
    return AddressSubnet4;
}

/* Writes an address the way it is shown, and tells where it belongs in a list */
static ADDRESS_KIND
NormalizeAddress(PCWSTR Text, SIZE_T Length, PWSTR Result, SIZE_T Size)
{
    WCHAR Copy[128], First6Text[ADDRESS6_CHARS], Second6Text[ADDRESS6_CHARS], FirstText[16], SecondText[16];
    IN_ADDR First, Second;
    IN6_ADDR First6, Second6;
    PWSTR Separator;
    PCWSTR Keyword;
    WCHAR Kind = UNICODE_NULL;
    ULONG Prefix;

    Keyword = FindKeyword(AddressKeywords, RTL_NUMBER_OF(AddressKeywords), Text, Length);
    if (Keyword)
    {
        lstrcpynW(Result, Keyword, (int)Size);
        return AddressKeyword;
    }
    if (!Length || Length >= RTL_NUMBER_OF(Copy))
        return AddressInvalid;
    memcpy(Copy, Text, Length * sizeof(WCHAR));
    Copy[Length] = UNICODE_NULL;
    Separator = wcspbrk(Copy, L"/-");
    if (Separator)
    {
        Kind = *Separator;
        *Separator++ = UNICODE_NULL;
    }

    if (ParseAddress4(Copy, &First))
    {
        if (Kind != L'-')
            return NormalizeSubnet4(Separator, &First, Result, Size);
        if (!ParseAddress4(Separator, &Second) || _byteswap_ulong(First.S_un.S_addr) > _byteswap_ulong(Second.S_un.S_addr))
            return AddressInvalid;
        RtlIpv4AddressToStringW(&First, FirstText);
        RtlIpv4AddressToStringW(&Second, SecondText);
        _snwprintf(Result, Size, L"%s-%s", FirstText, SecondText);
        return AddressRange4;
    }

    if (!ParseAddress6(Copy, &First6))
        return AddressInvalid;
    RtlIpv6AddressToStringW(&First6, First6Text);
    if (Kind == L'/')
    {
        if (!ParseNumber(Separator, wcslen(Separator), 128, &Prefix))
            return AddressInvalid;
        _snwprintf(Result, Size, L"%s/%lu", First6Text, Prefix);
        return AddressSubnet6;
    }
    Second6 = First6;
    if (Kind == L'-' && !ParseAddress6(Separator, &Second6))
        return AddressInvalid;
    RtlIpv6AddressToStringW(&Second6, Second6Text);
    _snwprintf(Result, Size, L"%s-%s", First6Text, Second6Text);
    return AddressRange6;
}

static HRESULT
NormalizeAddresses(PTEXT_BUFFER Buffer, PCWSTR Text)
{
    WCHAR Result[2 * ADDRESS6_CHARS];
    ADDRESS_KIND Kind, Wanted;
    PCWSTR Token;
    SIZE_T Length;

    for (Wanted = AddressKeyword; Wanted < AddressKindCount; Wanted++)
    {
        for (Token = Text;; Token += Length + 1)
        {
            Length = TokenLength(Token, L',');
            Kind = NormalizeAddress(Token, Length, Result, RTL_NUMBER_OF(Result));
            if (Kind == AddressInvalid)
                return E_INVALIDARG;
            if (Kind == Wanted)
                AppendToken(Buffer, Result, wcslen(Result));
            if (!Token[Length])
                break;
        }
    }
    return S_OK;
}

static HRESULT
NormalizeInterfaceTypes(PTEXT_BUFFER Buffer, PCWSTR Text)
{
    ULONG Index, Types = 0;
    PCWSTR Keyword;
    SIZE_T Length;

    for (;; Text += Length + 1)
    {
        Length = TokenLength(Text, L',');
        Keyword = FindKeyword(InterfaceTypes, RTL_NUMBER_OF(InterfaceTypes), Text, Length);
        if (!Keyword)
            return E_INVALIDARG;
        for (Index = 0; InterfaceTypes[Index] != Keyword; Index++)
            ;
        Types |= 1 << Index;
        if (!Text[Length])
            break;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(InterfaceTypes); Index++)
    {
        if (Types & (1 << Index))
            AppendToken(Buffer, InterfaceTypes[Index], wcslen(InterfaceTypes[Index]));
    }
    return S_OK;
}

static BOOL
HasPorts(LONG Protocol)
{
    return Protocol == NET_FW_IP_PROTOCOL_TCP || Protocol == NET_FW_IP_PROTOCOL_UDP;
}

static BOOL
HasIcmpTypes(LONG Protocol)
{
    return Protocol == PROTOCOL_ICMP4 || Protocol == PROTOCOL_ICMP6;
}

/* Returns the value to keep for a property, NULL when it does not restrict the rule */
static HRESULT
NormalizeProperty(const RULE_DATA *Data, RULE_STRING String, PCWSTR Text, PWSTR *Result)
{
    PTEXT_BUFFER Buffer;
    SIZE_T Length;
    HRESULT hr = S_OK;

    *Result = NULL;
    if ((String == RuleLocalPorts || String == RuleRemotePorts) && !HasPorts(Data->Numbers[RuleProtocol]))
        return E_INVALIDARG;
    if (String == RuleIcmp && !HasIcmpTypes(Data->Numbers[RuleProtocol]))
        return E_INVALIDARG;
    if (!Text || !*Text)
        return S_OK;
    if (String < RuleLocalPorts || String == RuleGroup)
        return DuplicateText(Text, wcslen(Text), Result);
    if (!wcscmp(Text, L"*") || (String == RuleInterfaceTypes && TextEquals(Text, wcslen(Text), L"All")))
        return S_OK;

    Buffer = AllocateText();
    if (!Buffer)
        return E_OUTOFMEMORY;
    if (String == RuleLocalAddresses || String == RuleRemoteAddresses)
    {
        hr = NormalizeAddresses(Buffer, Text);
    }
    else if (String == RuleInterfaceTypes)
    {
        hr = NormalizeInterfaceTypes(Buffer, Text);
    }
    else
    {
        for (; SUCCEEDED(hr); Text += Length + 1)
        {
            Length = TokenLength(Text, L',');
            hr = String == RuleIcmp ? NormalizeIcmp(Buffer, Text, Length) : NormalizePort(Buffer, Text, Length);
            if (!Text[Length])
                break;
        }
    }
    if (SUCCEEDED(hr))
        hr = Buffer->Overflow ? E_INVALIDARG : DuplicateText(Buffer->Text, Buffer->Length, Result);
    free(Buffer);
    return hr;
}

static void
InitializeData(PRULE_DATA Data)
{
    memset(Data, 0, sizeof(*Data));
    Data->Numbers[RuleProtocol] = NET_FW_IP_PROTOCOL_ANY;
    Data->Numbers[RuleDirection] = NET_FW_RULE_DIR_IN;
    Data->Numbers[RuleProfiles] = NET_FW_PROFILE2_ALL;
    Data->Numbers[RuleAction] = NET_FW_ACTION_ALLOW;
}

static void
FreeData(PRULE_DATA Data)
{
    ULONG Index;

    for (Index = 0; Index < RuleStringCount; Index++)
        free(Data->Strings[Index]);
    InitializeData(Data);
}

static void
AppendField(PTEXT_BUFFER Buffer, PCWSTR Name, PCWSTR Suffix, PCWSTR Value, SIZE_T Length)
{
    AppendString(Buffer, Name);
    AppendString(Buffer, Suffix);
    AppendText(Buffer, L"=", 1);
    AppendText(Buffer, Value, Length);
    AppendText(Buffer, L"|", 1);
}

static void
AppendPorts(PTEXT_BUFFER Buffer, PCWSTR Name, PCWSTR Value)
{
    PCWSTR Suffix;
    SIZE_T Length;

    for (; Value; Value = Value[Length] ? Value + Length + 1 : NULL)
    {
        Length = TokenLength(Value, L',');
        if (!FindPortKeyword(Value, Length, &Suffix))
            Suffix = wmemchr(Value, L'-', Length) ? L"2_10" : L"";
        AppendField(Buffer, Name, Suffix, Value, Length);
    }
}

static void
AppendAddresses(PTEXT_BUFFER Buffer, PCWSTR Name, PCWSTR Value)
{
    static const WCHAR HostMask[] = L"/255.255.255.255";
    const SIZE_T HostMaskLength = RTL_NUMBER_OF(HostMask) - 1;
    SIZE_T Length, Shown;

    for (; Value; Value = Value[Length] ? Value + Length + 1 : NULL)
    {
        Length = Shown = TokenLength(Value, L',');
        if (FindKeyword(AddressKeywords, RTL_NUMBER_OF(AddressKeywords), Value, Length))
        {
            AppendField(Buffer, Name, L"4", Value, Length);
            AppendField(Buffer, Name, L"6", Value, Length);
            continue;
        }
        if (Length > HostMaskLength && TextEquals(Value + Length - HostMaskLength, HostMaskLength, HostMask))
            Shown -= HostMaskLength;
        AppendField(Buffer, Name, wmemchr(Value, L':', Length) ? L"6" : L"4", Value, Shown);
    }
}

static void
AppendList(PTEXT_BUFFER Buffer, PCWSTR Name, PCWSTR Value)
{
    SIZE_T Length;

    for (; Value; Value = Value[Length] ? Value + Length + 1 : NULL)
    {
        Length = TokenLength(Value, L',');
        AppendField(Buffer, Name, L"", Value, Length);
    }
}

static const struct
{
    PCWSTR Name;
    RULE_STRING String;
} TextFields[] =
{
    { L"App", RuleApplication },
    { L"Svc", RuleService },
    { L"Name", RuleName },
    { L"Desc", RuleDescription },
    { L"EmbedCtxt", RuleGroup },
};

static const struct
{
    PCWSTR Name;
    LONG Mask;
} ProfileNames[] =
{
    { L"Domain", NET_FW_PROFILE2_DOMAIN },
    { L"Private", NET_FW_PROFILE2_PRIVATE },
    { L"Public", NET_FW_PROFILE2_PUBLIC },
};

static HRESULT
WriteRuleText(const RULE_DATA *Data, PTEXT_BUFFER Buffer)
{
    WCHAR Number[16];
    ULONG Index;

    if (!Data->Strings[RuleName])
        return E_UNEXPECTED;
    for (Index = 0; Index < RTL_NUMBER_OF(TextFields); Index++)
    {
        if (Data->Strings[TextFields[Index].String] && wcschr(Data->Strings[TextFields[Index].String], L'|'))
            return E_INVALIDARG;
    }

    AppendString(Buffer, RULE_VERSION);
    AppendString(Buffer, Data->Numbers[RuleAction] == NET_FW_ACTION_BLOCK ? L"Action=Block|" : L"Action=Allow|");
    AppendString(Buffer, Data->Numbers[RuleEnabled] ? L"Active=TRUE|" : L"Active=FALSE|");
    AppendString(Buffer, Data->Numbers[RuleDirection] == NET_FW_RULE_DIR_OUT ? L"Dir=Out|" : L"Dir=In|");
    if (Data->Numbers[RuleProtocol] != NET_FW_IP_PROTOCOL_ANY)
    {
        _snwprintf(Number, RTL_NUMBER_OF(Number), L"%ld", Data->Numbers[RuleProtocol]);
        AppendField(Buffer, L"Protocol", L"", Number, wcslen(Number));
    }
    for (Index = 0; Data->Numbers[RuleProfiles] != NET_FW_PROFILE2_ALL && Index < RTL_NUMBER_OF(ProfileNames); Index++)
    {
        if (Data->Numbers[RuleProfiles] & ProfileNames[Index].Mask)
            AppendField(Buffer, L"Profile", L"", ProfileNames[Index].Name, wcslen(ProfileNames[Index].Name));
    }
    AppendList(Buffer, Data->Numbers[RuleProtocol] == PROTOCOL_ICMP6 ? L"ICMP6" : L"ICMP4", Data->Strings[RuleIcmp]);
    AppendPorts(Buffer, L"LPort", Data->Strings[RuleLocalPorts]);
    AppendPorts(Buffer, L"RPort", Data->Strings[RuleRemotePorts]);
    AppendAddresses(Buffer, L"LA", Data->Strings[RuleLocalAddresses]);
    AppendAddresses(Buffer, L"RA", Data->Strings[RuleRemoteAddresses]);
    AppendList(Buffer, L"IFType", Data->Strings[RuleInterfaceTypes]);
    for (Index = 0; Index < RTL_NUMBER_OF(TextFields); Index++)
    {
        PCWSTR Value = Data->Strings[TextFields[Index].String];

        if (Value)
            AppendField(Buffer, TextFields[Index].Name, L"", Value, wcslen(Value));
    }
    if (Data->Numbers[RuleEdge])
        AppendString(Buffer, L"Edge=TRUE|");
    if (Data->Strings[RuleOther])
        AppendString(Buffer, Data->Strings[RuleOther]);
    return Buffer->Overflow ? E_INVALIDARG : S_OK;
}

/* Collects the fields that can be there more than once while a rule is read */
typedef struct _RULE_LISTS
{
    PTEXT_BUFFER Lists[RuleStringCount];
    LONG Profiles;
} RULE_LISTS, *PRULE_LISTS;

static HRESULT
CollectField(PRULE_LISTS Lists, RULE_STRING String, PCWSTR Value, SIZE_T Length)
{
    if (!Lists->Lists[String])
        Lists->Lists[String] = AllocateText();
    if (!Lists->Lists[String])
        return E_OUTOFMEMORY;
    AppendToken(Lists->Lists[String], Value, Length);
    return Lists->Lists[String]->Overflow ? INVALID_DATA : S_OK;
}

static HRESULT
ReadField(PRULE_DATA Data, PRULE_LISTS Lists, PCWSTR Field, SIZE_T FieldLength)
{
    static const struct
    {
        PCWSTR Name;
        RULE_STRING String;
    } ListFields[] =
    {
        { L"LPort", RuleLocalPorts }, { L"LPort2_10", RuleLocalPorts }, { L"LPort2_20", RuleLocalPorts },
        { L"RPort", RuleRemotePorts }, { L"RPort2_10", RuleRemotePorts }, { L"RPort2_20", RuleRemotePorts },
        { L"LA4", RuleLocalAddresses }, { L"LA6", RuleLocalAddresses },
        { L"RA4", RuleRemoteAddresses }, { L"RA6", RuleRemoteAddresses },
        { L"ICMP4", RuleIcmp }, { L"ICMP6", RuleIcmp }, { L"IFType", RuleInterfaceTypes },
    };
    PCWSTR Value = wmemchr(Field, L'=', FieldLength);
    SIZE_T NameLength, Length;
    ULONG Index, Number;

    if (!Value)
        return INVALID_DATA;
    NameLength = Value++ - Field;
    Length = FieldLength - NameLength - 1;

    for (Index = 0; Index < RTL_NUMBER_OF(TextFields); Index++)
    {
        if (TextEquals(Field, NameLength, TextFields[Index].Name))
        {
            free(Data->Strings[TextFields[Index].String]);
            return DuplicateText(Value, Length, &Data->Strings[TextFields[Index].String]);
        }
    }
    for (Index = 0; Index < RTL_NUMBER_OF(ListFields); Index++)
    {
        if (!TextEquals(Field, NameLength, ListFields[Index].Name))
            continue;
        /* A keyword is stored for both address families */
        if (TextEquals(Field + 2, NameLength - 2, L"6") && FindKeyword(AddressKeywords, RTL_NUMBER_OF(AddressKeywords), Value, Length))
            return S_OK;
        return CollectField(Lists, ListFields[Index].String, Value, Length);
    }
    if (TextEquals(Field, NameLength, L"Profile"))
    {
        for (Index = 0; Index < RTL_NUMBER_OF(ProfileNames); Index++)
        {
            if (TextEquals(Value, Length, ProfileNames[Index].Name))
                Lists->Profiles |= ProfileNames[Index].Mask;
        }
        return S_OK;
    }
    if (TextEquals(Field, NameLength, L"Protocol"))
    {
        if (!ParseNumber(Value, Length, NET_FW_IP_PROTOCOL_ANY, &Number))
            return INVALID_DATA;
        Data->Numbers[RuleProtocol] = Number;
        return S_OK;
    }
    if (TextEquals(Field, NameLength, L"Action") && !TextEquals(Value, Length, L"ByPass"))
    {
        Data->Numbers[RuleAction] = TextEquals(Value, Length, L"Block") ? NET_FW_ACTION_BLOCK : NET_FW_ACTION_ALLOW;
        return S_OK;
    }
    if (TextEquals(Field, NameLength, L"Dir"))
    {
        Data->Numbers[RuleDirection] = TextEquals(Value, Length, L"Out") ? NET_FW_RULE_DIR_OUT : NET_FW_RULE_DIR_IN;
        return S_OK;
    }
    if (TextEquals(Field, NameLength, L"Active"))
    {
        Data->Numbers[RuleEnabled] = TextEquals(Value, Length, L"TRUE");
        return S_OK;
    }
    if (TextEquals(Field, NameLength, L"Edge"))
    {
        Data->Numbers[RuleEdge] = TextEquals(Value, Length, L"TRUE");
        return S_OK;
    }

    if (!Lists->Lists[RuleOther])
        Lists->Lists[RuleOther] = AllocateText();
    if (!Lists->Lists[RuleOther])
        return E_OUTOFMEMORY;
    AppendText(Lists->Lists[RuleOther], Field, FieldLength);
    AppendText(Lists->Lists[RuleOther], L"|", 1);
    return Lists->Lists[RuleOther]->Overflow ? INVALID_DATA : S_OK;
}

static HRESULT
ReadRuleText(PRULE_DATA Data, PCWSTR Text)
{
    RULE_LISTS Lists = {{0}};
    SIZE_T Length;
    ULONG Index;
    HRESULT hr = S_OK;

    InitializeData(Data);
    if (wcsncmp(Text, L"v2.", 3) || !wcschr(Text, L'|'))
        return INVALID_DATA;
    for (Text = wcschr(Text, L'|') + 1; *Text && SUCCEEDED(hr); Text += Length + 1)
    {
        Length = TokenLength(Text, L'|');
        if (!Text[Length])
            hr = INVALID_DATA;
        else
            hr = ReadField(Data, &Lists, Text, Length);
        if (FAILED(hr))
            break;
    }
    if (Lists.Profiles)
        Data->Numbers[RuleProfiles] = Lists.Profiles;
    for (Index = 0; Index < RuleStringCount; Index++)
    {
        if (!Lists.Lists[Index])
            continue;
        if (SUCCEEDED(hr) && Index == RuleOther)
            hr = DuplicateText(Lists.Lists[Index]->Text, Lists.Lists[Index]->Length, &Data->Strings[Index]);
        else if (SUCCEEDED(hr))
            hr = NormalizeProperty(Data, Index, Lists.Lists[Index]->Text, &Data->Strings[Index]);
        free(Lists.Lists[Index]);
    }
    if (FAILED(hr))
        FreeData(Data);
    return hr;
}

static HRESULT
StoreRule(PCWSTR StoreKey, PCWSTR Id, const RULE_DATA *Data)
{
    PTEXT_BUFFER Buffer;
    HRESULT hr;

    Buffer = AllocateText();
    if (!Buffer)
        return E_OUTOFMEMORY;
    hr = WriteRuleText(Data, Buffer);
    if (SUCCEEDED(hr))
        hr = HRESULT_FROM_WIN32(RegSetKeyValueW(HKEY_LOCAL_MACHINE, StoreKey, Id, REG_SZ, Buffer->Text, (Buffer->Length + 1) * sizeof(WCHAR)));
    free(Buffer);
    return hr;
}

static HRESULT
LoadRule(PCWSTR StoreKey, PCWSTR Id, PRULE_DATA Data)
{
    PTEXT_BUFFER Buffer;
    DWORD Size;
    HRESULT hr;

    Buffer = AllocateText();
    if (!Buffer)
        return E_OUTOFMEMORY;
    Size = sizeof(Buffer->Text);
    hr = HRESULT_FROM_WIN32(RegGetValueW(HKEY_LOCAL_MACHINE, StoreKey, Id, RRF_RT_REG_SZ, NULL, Buffer->Text, &Size));
    if (SUCCEEDED(hr))
        hr = ReadRuleText(Data, Buffer->Text);
    free(Buffer);
    return hr;
}

typedef struct _RULE_IDS
{
    ULONG Count;
    WCHAR Ids[ANYSIZE_ARRAY][RULE_ID_CHARS];
} RULE_IDS, *PRULE_IDS;

static HRESULT
QueryRuleIds(PCWSTR StoreKey, PRULE_IDS *Result)
{
    DWORD Count = 0, Index, Length;
    PRULE_IDS Ids;
    LSTATUS Error;
    HKEY Key;

    *Result = NULL;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, StoreKey, 0, KEY_QUERY_VALUE, &Key);
    if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND)
        return HRESULT_FROM_WIN32(Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, &Count, NULL, NULL, NULL, NULL);
        if (Error != ERROR_SUCCESS)
        {
            RegCloseKey(Key);
            return HRESULT_FROM_WIN32(Error);
        }
    }
    else
    {
        Key = NULL;
    }

    Ids = malloc(FIELD_OFFSET(RULE_IDS, Ids) + Count * sizeof(Ids->Ids[0]));
    if (Ids)
    {
        Ids->Count = 0;
        for (Index = 0; Index < Count; Index++)
        {
            Length = RULE_ID_CHARS;
            Error = RegEnumValueW(Key, Index, Ids->Ids[Ids->Count], &Length, NULL, NULL, NULL, NULL);
            if (Error == ERROR_NO_MORE_ITEMS)
                break;
            /* TODO: a rule whose value name has 64 or more characters is left out */
            if (Error == ERROR_SUCCESS && Length)
                Ids->Count++;
        }
    }
    if (Key)
        RegCloseKey(Key);
    *Result = Ids;
    return Ids ? S_OK : E_OUTOFMEMORY;
}

static HRESULT
CreateRuleObject(PCWSTR StoreKey, PCWSTR Id, PRULE_DATA Data, INetFwRule **Object);

static HRESULT WINAPI
Rule_QueryInterface(INetFwRule *iface, REFIID riid, void **Object)
{
    TRACE("%p %s %p\n", iface, debugstr_guid(riid), Object);

    if (IsEqualGUID(riid, &IID_INetFwRule) || IsEqualGUID(riid, &IID_IDispatch) || IsEqualGUID(riid, &IID_IUnknown))
    {
        INetFwRule_AddRef(iface);
        *Object = iface;
        return S_OK;
    }
    /* TODO: INetFwRule2 and INetFwRule3 */
    FIXME("interface %s not implemented\n", debugstr_guid(riid));
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Rule_AddRef(INetFwRule *iface)
{
    return InterlockedIncrement(&RuleFromInterface(iface)->References);
}

static ULONG WINAPI
Rule_Release(INetFwRule *iface)
{
    PRULE Rule = RuleFromInterface(iface);
    LONG References = InterlockedDecrement(&Rule->References);

    if (!References)
    {
        FreeData(&Rule->Data);
        free(Rule);
    }
    return References;
}

static HRESULT
DispatchIdsOfNames(enum type_id Type, LPOLESTR *Names, UINT Count, DISPID *Ids)
{
    ITypeInfo *TypeInfo;
    HRESULT hr;

    hr = get_typeinfo(Type, &TypeInfo);
    if (SUCCEEDED(hr))
    {
        hr = ITypeInfo_GetIDsOfNames(TypeInfo, Names, Count, Ids);
        ITypeInfo_Release(TypeInfo);
    }
    return hr;
}

static HRESULT
DispatchInvoke(enum type_id Type, void *Object, DISPID Id, WORD Flags, DISPPARAMS *Parameters, VARIANT *Result,
               EXCEPINFO *Exception, UINT *ArgumentError)
{
    ITypeInfo *TypeInfo;
    HRESULT hr;

    hr = get_typeinfo(Type, &TypeInfo);
    if (SUCCEEDED(hr))
    {
        hr = ITypeInfo_Invoke(TypeInfo, Object, Id, Flags, Parameters, Result, Exception, ArgumentError);
        ITypeInfo_Release(TypeInfo);
    }
    return hr;
}

static HRESULT WINAPI
Rule_GetTypeInfoCount(INetFwRule *iface, UINT *Count)
{
    *Count = 1;
    return S_OK;
}

static HRESULT WINAPI
Rule_GetTypeInfo(INetFwRule *iface, UINT Index, LCID Lcid, ITypeInfo **TypeInfo)
{
    return get_typeinfo(INetFwRule_tid, TypeInfo);
}

static HRESULT WINAPI
Rule_GetIDsOfNames(INetFwRule *iface, REFIID riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    return DispatchIdsOfNames(INetFwRule_tid, Names, Count, Ids);
}

static HRESULT WINAPI
Rule_Invoke(INetFwRule *iface, DISPID Id, REFIID riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters, VARIANT *Result,
            EXCEPINFO *Exception, UINT *ArgumentError)
{
    return DispatchInvoke(INetFwRule_tid, iface, Id, Flags, Parameters, Result, Exception, ArgumentError);
}

static HRESULT
GetRuleString(INetFwRule *iface, RULE_STRING String, BSTR *Value)
{
    PRULE Rule = RuleFromInterface(iface);
    PCWSTR Text;
    HRESULT hr = S_OK;

    TRACE("%p %d %p\n", iface, String, Value);

    if (!Value)
        return E_POINTER;
    AcquireSRWLockShared(&Rule->Lock);
    /* TODO: names that are references to a string resource are returned as they are */
    Text = Rule->Data.Strings[String];
    if (!Text && (String == RuleLocalAddresses || String == RuleRemoteAddresses ||
                  ((String == RuleLocalPorts || String == RuleRemotePorts) && HasPorts(Rule->Data.Numbers[RuleProtocol])) ||
                  (String == RuleIcmp && HasIcmpTypes(Rule->Data.Numbers[RuleProtocol]))))
        Text = L"*";
    if (!Text && String == RuleInterfaceTypes)
        Text = L"All";
    *Value = NULL;
    if (Text)
    {
        *Value = SysAllocString(Text);
        if (!*Value)
            hr = E_OUTOFMEMORY;
    }
    ReleaseSRWLockShared(&Rule->Lock);
    return hr;
}

static HRESULT
CommitRule(PRULE Rule)
{
    return Rule->Id[0] ? StoreRule(Rule->StoreKey, Rule->Id, &Rule->Data) : S_OK;
}

static HRESULT
PutRuleString(INetFwRule *iface, RULE_STRING String, BSTR Value)
{
    PRULE Rule = RuleFromInterface(iface);
    PWSTR New, Old;
    HRESULT hr;

    TRACE("%p %d %s\n", iface, String, debugstr_w(Value));

    AcquireSRWLockExclusive(&Rule->Lock);
    hr = NormalizeProperty(&Rule->Data, String, Value, &New);
    if (SUCCEEDED(hr))
    {
        Old = Rule->Data.Strings[String];
        Rule->Data.Strings[String] = New;
        hr = CommitRule(Rule);
        if (FAILED(hr))
            Rule->Data.Strings[String] = Old;
        free(SUCCEEDED(hr) ? Old : New);
    }
    ReleaseSRWLockExclusive(&Rule->Lock);
    return hr;
}

static HRESULT
GetRuleNumber(INetFwRule *iface, RULE_NUMBER Number, LONG *Value)
{
    PRULE Rule = RuleFromInterface(iface);

    AcquireSRWLockShared(&Rule->Lock);
    *Value = Rule->Data.Numbers[Number];
    ReleaseSRWLockShared(&Rule->Lock);
    return S_OK;
}

static HRESULT
PutRuleNumber(INetFwRule *iface, RULE_NUMBER Number, LONG Value)
{
    PRULE Rule = RuleFromInterface(iface);
    HRESULT hr = S_OK;
    LONG Old;

    TRACE("%p %d %ld\n", iface, Number, Value);

    AcquireSRWLockExclusive(&Rule->Lock);
    if (Number == RuleProtocol &&
        ((!HasPorts(Value) && (Rule->Data.Strings[RuleLocalPorts] || Rule->Data.Strings[RuleRemotePorts])) ||
         (Value != Rule->Data.Numbers[RuleProtocol] && Rule->Data.Strings[RuleIcmp])))
        hr = E_INVALIDARG;
    if (SUCCEEDED(hr))
    {
        Old = Rule->Data.Numbers[Number];
        Rule->Data.Numbers[Number] = Value;
        hr = CommitRule(Rule);
        if (FAILED(hr))
            Rule->Data.Numbers[Number] = Old;
    }
    ReleaseSRWLockExclusive(&Rule->Lock);
    return hr;
}

#define RULE_STRING_PROPERTY(Property, String) \
static HRESULT WINAPI \
Rule_get_##Property(INetFwRule *iface, BSTR *Value) \
{ \
    return GetRuleString(iface, String, Value); \
} \
static HRESULT WINAPI \
Rule_put_##Property(INetFwRule *iface, BSTR Value) \
{ \
    return PutRuleString(iface, String, Value); \
}

RULE_STRING_PROPERTY(Name, RuleName)
RULE_STRING_PROPERTY(Description, RuleDescription)
RULE_STRING_PROPERTY(ApplicationName, RuleApplication)
RULE_STRING_PROPERTY(ServiceName, RuleService)
RULE_STRING_PROPERTY(LocalPorts, RuleLocalPorts)
RULE_STRING_PROPERTY(RemotePorts, RuleRemotePorts)
RULE_STRING_PROPERTY(LocalAddresses, RuleLocalAddresses)
RULE_STRING_PROPERTY(RemoteAddresses, RuleRemoteAddresses)
RULE_STRING_PROPERTY(IcmpTypesAndCodes, RuleIcmp)
RULE_STRING_PROPERTY(InterfaceTypes, RuleInterfaceTypes)
RULE_STRING_PROPERTY(Grouping, RuleGroup)

static HRESULT WINAPI
Rule_get_Protocol(INetFwRule *iface, LONG *Value)
{
    return Value ? GetRuleNumber(iface, RuleProtocol, Value) : E_POINTER;
}

static HRESULT WINAPI
Rule_put_Protocol(INetFwRule *iface, LONG Value)
{
    if (Value < 0 || Value > NET_FW_IP_PROTOCOL_ANY)
        return E_INVALIDARG;
    return PutRuleNumber(iface, RuleProtocol, Value);
}

static HRESULT WINAPI
Rule_get_Direction(INetFwRule *iface, NET_FW_RULE_DIRECTION *Value)
{
    LONG Number;

    if (!Value)
        return E_POINTER;
    GetRuleNumber(iface, RuleDirection, &Number);
    *Value = Number;
    return S_OK;
}

static HRESULT WINAPI
Rule_put_Direction(INetFwRule *iface, NET_FW_RULE_DIRECTION Value)
{
    if (Value != NET_FW_RULE_DIR_IN && Value != NET_FW_RULE_DIR_OUT)
        return E_INVALIDARG;
    return PutRuleNumber(iface, RuleDirection, Value);
}

static HRESULT WINAPI
Rule_get_Interfaces(INetFwRule *iface, VARIANT *Value)
{
    if (!Value)
        return E_POINTER;
    /* TODO: the interfaces of a stored rule (IF=) are kept but not reported */
    V_VT(Value) = VT_EMPTY;
    return S_OK;
}

static HRESULT WINAPI
Rule_put_Interfaces(INetFwRule *iface, VARIANT Value)
{
    if (V_VT(&Value) == VT_EMPTY)
        return S_OK;
    /* TODO: a rule for chosen interfaces is refused, storing it without them would apply it to all */
    FIXME("%p, %s\n", iface, debugstr_variant(&Value));
    return E_NOTIMPL;
}

static HRESULT WINAPI
Rule_get_Enabled(INetFwRule *iface, VARIANT_BOOL *Value)
{
    LONG Number;

    if (!Value)
        return E_POINTER;
    GetRuleNumber(iface, RuleEnabled, &Number);
    *Value = Number ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static HRESULT WINAPI
Rule_put_Enabled(INetFwRule *iface, VARIANT_BOOL Value)
{
    return PutRuleNumber(iface, RuleEnabled, Value != VARIANT_FALSE);
}

static HRESULT WINAPI
Rule_get_Profiles(INetFwRule *iface, LONG *Value)
{
    return Value ? GetRuleNumber(iface, RuleProfiles, Value) : E_POINTER;
}

static HRESULT WINAPI
Rule_put_Profiles(INetFwRule *iface, LONG Value)
{
    return PutRuleNumber(iface, RuleProfiles, Value);
}

static HRESULT WINAPI
Rule_get_EdgeTraversal(INetFwRule *iface, VARIANT_BOOL *Value)
{
    LONG Number;

    if (!Value)
        return E_POINTER;
    GetRuleNumber(iface, RuleEdge, &Number);
    *Value = Number ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static HRESULT WINAPI
Rule_put_EdgeTraversal(INetFwRule *iface, VARIANT_BOOL Value)
{
    return PutRuleNumber(iface, RuleEdge, Value != VARIANT_FALSE);
}

static HRESULT WINAPI
Rule_get_Action(INetFwRule *iface, NET_FW_ACTION *Value)
{
    LONG Number;

    if (!Value)
        return E_POINTER;
    GetRuleNumber(iface, RuleAction, &Number);
    *Value = Number;
    return S_OK;
}

static HRESULT WINAPI
Rule_put_Action(INetFwRule *iface, NET_FW_ACTION Value)
{
    if (Value != NET_FW_ACTION_BLOCK && Value != NET_FW_ACTION_ALLOW)
        return E_INVALIDARG;
    return PutRuleNumber(iface, RuleAction, Value);
}

static const INetFwRuleVtbl RuleVtbl =
{
    Rule_QueryInterface,
    Rule_AddRef,
    Rule_Release,
    Rule_GetTypeInfoCount,
    Rule_GetTypeInfo,
    Rule_GetIDsOfNames,
    Rule_Invoke,
    Rule_get_Name,
    Rule_put_Name,
    Rule_get_Description,
    Rule_put_Description,
    Rule_get_ApplicationName,
    Rule_put_ApplicationName,
    Rule_get_ServiceName,
    Rule_put_ServiceName,
    Rule_get_Protocol,
    Rule_put_Protocol,
    Rule_get_LocalPorts,
    Rule_put_LocalPorts,
    Rule_get_RemotePorts,
    Rule_put_RemotePorts,
    Rule_get_LocalAddresses,
    Rule_put_LocalAddresses,
    Rule_get_RemoteAddresses,
    Rule_put_RemoteAddresses,
    Rule_get_IcmpTypesAndCodes,
    Rule_put_IcmpTypesAndCodes,
    Rule_get_Direction,
    Rule_put_Direction,
    Rule_get_Interfaces,
    Rule_put_Interfaces,
    Rule_get_InterfaceTypes,
    Rule_put_InterfaceTypes,
    Rule_get_Enabled,
    Rule_put_Enabled,
    Rule_get_Grouping,
    Rule_put_Grouping,
    Rule_get_Profiles,
    Rule_put_Profiles,
    Rule_get_EdgeTraversal,
    Rule_put_EdgeTraversal,
    Rule_get_Action,
    Rule_put_Action,
};

/* Takes over the data, if there is any */
static HRESULT
CreateRuleObject(PCWSTR StoreKey, PCWSTR Id, PRULE_DATA Data, INetFwRule **Object)
{
    PRULE Rule = calloc(1, sizeof(*Rule));

    if (!Rule)
    {
        if (Data)
            FreeData(Data);
        return E_OUTOFMEMORY;
    }
    Rule->INetFwRule_iface.lpVtbl = &RuleVtbl;
    Rule->References = 1;
    InitializeSRWLock(&Rule->Lock);
    if (Data)
        Rule->Data = *Data;
    else
        InitializeData(&Rule->Data);
    if (Id)
    {
        Rule->Added = TRUE;
        Rule->StoreKey = StoreKey;
        lstrcpynW(Rule->Id, Id, RTL_NUMBER_OF(Rule->Id));
    }
    *Object = &Rule->INetFwRule_iface;
    return S_OK;
}

HRESULT
NetFwRule_create(IUnknown *Outer, void **Object)
{
    return CreateRuleObject(NULL, NULL, NULL, (INetFwRule **)Object);
}

static HRESULT
CopyRuleStrings(INetFwRule *Source, INetFwRule *Copy)
{
    static const struct
    {
        HRESULT (STDMETHODCALLTYPE *Put)(INetFwRule *, BSTR);
        SIZE_T Offset;
    } Properties[] =
    {
#define STRING_PROPERTY(Property) {Rule_put_##Property, FIELD_OFFSET(INetFwRuleVtbl, get_##Property)}
        STRING_PROPERTY(Name),
        STRING_PROPERTY(Description),
        STRING_PROPERTY(ApplicationName),
        STRING_PROPERTY(ServiceName),
        STRING_PROPERTY(LocalPorts),
        STRING_PROPERTY(RemotePorts),
        STRING_PROPERTY(LocalAddresses),
        STRING_PROPERTY(RemoteAddresses),
        STRING_PROPERTY(IcmpTypesAndCodes),
        STRING_PROPERTY(InterfaceTypes),
        STRING_PROPERTY(Grouping),
#undef STRING_PROPERTY
    };
    HRESULT (STDMETHODCALLTYPE *Get)(INetFwRule *, BSTR *);
    ULONG Index;
    BSTR Value;
    HRESULT hr = S_OK;

    for (Index = 0; SUCCEEDED(hr) && Index < RTL_NUMBER_OF(Properties); Index++)
    {
        memcpy(&Get, (const BYTE *)Source->lpVtbl + Properties[Index].Offset, sizeof(Get));
        Value = NULL;
        hr = Get(Source, &Value);
        if (SUCCEEDED(hr) && Value)
            hr = Properties[Index].Put(Copy, Value);
        SysFreeString(Value);
    }
    return hr;
}

/* The object can live in another process or belong to another library, only its properties can be used */
static HRESULT
CopyRule(INetFwRule *Source, INetFwRule **Copy)
{
    NET_FW_RULE_DIRECTION Direction;
    NET_FW_ACTION Action;
    VARIANT_BOOL Enabled, Edge;
    LONG Protocol, Profiles;
    VARIANT Interfaces;
    HRESULT hr;

    *Copy = NULL;
    VariantInit(&Interfaces);
    if (FAILED(hr = INetFwRule_get_Protocol(Source, &Protocol)) ||
        FAILED(hr = INetFwRule_get_Direction(Source, &Direction)) ||
        FAILED(hr = INetFwRule_get_Enabled(Source, &Enabled)) ||
        FAILED(hr = INetFwRule_get_Profiles(Source, &Profiles)) ||
        FAILED(hr = INetFwRule_get_EdgeTraversal(Source, &Edge)) ||
        FAILED(hr = INetFwRule_get_Action(Source, &Action)) ||
        FAILED(hr = INetFwRule_get_Interfaces(Source, &Interfaces)))
        return hr;

    hr = CreateRuleObject(NULL, NULL, NULL, Copy);
    if (SUCCEEDED(hr) &&
        (FAILED(hr = INetFwRule_put_Protocol(*Copy, Protocol)) ||
         FAILED(hr = INetFwRule_put_Direction(*Copy, Direction)) ||
         FAILED(hr = INetFwRule_put_Enabled(*Copy, Enabled)) ||
         FAILED(hr = INetFwRule_put_Profiles(*Copy, Profiles)) ||
         FAILED(hr = INetFwRule_put_EdgeTraversal(*Copy, Edge)) ||
         FAILED(hr = INetFwRule_put_Action(*Copy, Action)) ||
         FAILED(hr = INetFwRule_put_Interfaces(*Copy, Interfaces)) ||
         FAILED(hr = CopyRuleStrings(Source, *Copy))))
    {
        INetFwRule_Release(*Copy);
        *Copy = NULL;
    }
    VariantClear(&Interfaces);
    return hr;
}

typedef struct _RULES
{
    INetFwRules INetFwRules_iface;
    LONG References;
    PCWSTR StoreKey;
} RULES, *PRULES;

static inline PRULES
RulesFromInterface(INetFwRules *iface)
{
    return CONTAINING_RECORD(iface, RULES, INetFwRules_iface);
}

static HRESULT WINAPI
Rules_QueryInterface(INetFwRules *iface, REFIID riid, void **Object)
{
    TRACE("%p %s %p\n", iface, debugstr_guid(riid), Object);

    if (IsEqualGUID(riid, &IID_INetFwRules) || IsEqualGUID(riid, &IID_IDispatch) || IsEqualGUID(riid, &IID_IUnknown))
    {
        INetFwRules_AddRef(iface);
        *Object = iface;
        return S_OK;
    }
    FIXME("interface %s not implemented\n", debugstr_guid(riid));
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Rules_AddRef(INetFwRules *iface)
{
    return InterlockedIncrement(&RulesFromInterface(iface)->References);
}

static ULONG WINAPI
Rules_Release(INetFwRules *iface)
{
    PRULES Rules = RulesFromInterface(iface);
    LONG References = InterlockedDecrement(&Rules->References);

    if (!References)
        free(Rules);
    return References;
}

static HRESULT WINAPI
Rules_GetTypeInfoCount(INetFwRules *iface, UINT *Count)
{
    *Count = 1;
    return S_OK;
}

static HRESULT WINAPI
Rules_GetTypeInfo(INetFwRules *iface, UINT Index, LCID Lcid, ITypeInfo **TypeInfo)
{
    return get_typeinfo(INetFwRules_tid, TypeInfo);
}

static HRESULT WINAPI
Rules_GetIDsOfNames(INetFwRules *iface, REFIID riid, LPOLESTR *Names, UINT Count, LCID Lcid, DISPID *Ids)
{
    return DispatchIdsOfNames(INetFwRules_tid, Names, Count, Ids);
}

static HRESULT WINAPI
Rules_Invoke(INetFwRules *iface, DISPID Id, REFIID riid, LCID Lcid, WORD Flags, DISPPARAMS *Parameters, VARIANT *Result,
             EXCEPINFO *Exception, UINT *ArgumentError)
{
    return DispatchInvoke(INetFwRules_tid, iface, Id, Flags, Parameters, Result, Exception, ArgumentError);
}

/* Finds the next rule that can be read, starting at *Index, and moves *Index past it */
static HRESULT
NextRule(PCWSTR StoreKey, PRULE_IDS Ids, PULONG Index, PRULE_DATA Data)
{
    HRESULT hr;

    while (*Index < Ids->Count)
    {
        hr = LoadRule(StoreKey, Ids->Ids[(*Index)++], Data);
        if (SUCCEEDED(hr) || hr == E_OUTOFMEMORY)
            return hr;
        TRACE("skipping %s: 0x%lx\n", debugstr_w(Ids->Ids[*Index - 1]), hr);
    }
    return S_FALSE;
}

static HRESULT WINAPI
Rules_get_Count(INetFwRules *iface, LONG *Count)
{
    PRULES Rules = RulesFromInterface(iface);
    ULONG Index = 0;
    PRULE_IDS Ids;
    RULE_DATA Data;
    HRESULT hr;

    TRACE("%p %p\n", iface, Count);

    if (!Count)
        return E_POINTER;
    *Count = 0;
    hr = QueryRuleIds(Rules->StoreKey, &Ids);
    if (FAILED(hr))
        return hr;
    while ((hr = NextRule(Rules->StoreKey, Ids, &Index, &Data)) == S_OK)
    {
        (*Count)++;
        FreeData(&Data);
    }
    free(Ids);
    return hr == S_FALSE ? S_OK : hr;
}

static HRESULT WINAPI
Rules_Add(INetFwRules *iface, INetFwRule *Object)
{
    PRULES Rules = RulesFromInterface(iface);
    WCHAR Id[RULE_ID_CHARS];
    PRULE Rule;
    GUID Guid;
    HRESULT hr;

    TRACE("%p %p\n", iface, Object);

    if (!Object)
        return E_INVALIDARG;
    if (Object->lpVtbl != &RuleVtbl)
    {
        hr = CopyRule(Object, &Object);
        if (SUCCEEDED(hr))
        {
            hr = Rules_Add(iface, Object);
            INetFwRule_Release(Object);
        }
        return hr;
    }
    Rule = RuleFromInterface(Object);
    hr = CoCreateGuid(&Guid);
    if (FAILED(hr))
        return hr;
    StringFromGUID2(&Guid, Id, RTL_NUMBER_OF(Id));

    AcquireSRWLockExclusive(&Rule->Lock);
    hr = Rule->Added ? E_UNEXPECTED : StoreRule(Rules->StoreKey, Id, &Rule->Data);
    if (SUCCEEDED(hr))
    {
        Rule->Added = TRUE;
        Rule->StoreKey = Rules->StoreKey;
        lstrcpynW(Rule->Id, Id, RTL_NUMBER_OF(Rule->Id));
    }
    ReleaseSRWLockExclusive(&Rule->Lock);
    return hr;
}

static HRESULT
FindRuleByName(PCWSTR StoreKey, PCWSTR Name, PRULE_DATA Data, PWSTR Id)
{
    ULONG Index = 0;
    PRULE_IDS Ids;
    HRESULT hr;

    hr = QueryRuleIds(StoreKey, &Ids);
    if (FAILED(hr))
        return hr;
    while ((hr = NextRule(StoreKey, Ids, &Index, Data)) == S_OK)
    {
        if (Data->Strings[RuleName] && !_wcsicmp(Data->Strings[RuleName], Name))
        {
            lstrcpynW(Id, Ids->Ids[Index - 1], RULE_ID_CHARS);
            break;
        }
        FreeData(Data);
    }
    free(Ids);
    return hr;
}

static HRESULT WINAPI
Rules_Remove(INetFwRules *iface, BSTR Name)
{
    PRULES Rules = RulesFromInterface(iface);
    WCHAR Id[RULE_ID_CHARS];
    RULE_DATA Data;
    LSTATUS Error;
    HRESULT hr;

    TRACE("%p %s\n", iface, debugstr_w(Name));

    if (!Name)
        return E_INVALIDARG;
    hr = FindRuleByName(Rules->StoreKey, Name, &Data, Id);
    if (hr != S_OK)
        return hr == S_FALSE ? S_OK : hr;
    FreeData(&Data);
    Error = RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, Rules->StoreKey, Id);
    return Error == ERROR_FILE_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(Error);
}

static HRESULT WINAPI
Rules_Item(INetFwRules *iface, BSTR Name, INetFwRule **Object)
{
    PRULES Rules = RulesFromInterface(iface);
    WCHAR Id[RULE_ID_CHARS];
    RULE_DATA Data;
    HRESULT hr;

    TRACE("%p %s %p\n", iface, debugstr_w(Name), Object);

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (!Name)
        return E_INVALIDARG;
    hr = FindRuleByName(Rules->StoreKey, Name, &Data, Id);
    if (hr != S_OK)
        return hr == S_FALSE ? HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) : hr;
    return CreateRuleObject(Rules->StoreKey, Id, &Data, Object);
}

typedef struct _RULE_ENUM
{
    IEnumVARIANT IEnumVARIANT_iface;
    LONG References;
    SRWLOCK Lock;
    ULONG Position;
    PCWSTR StoreKey;
    PRULE_IDS Ids;
} RULE_ENUM, *PRULE_ENUM;

static inline PRULE_ENUM
EnumFromInterface(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, RULE_ENUM, IEnumVARIANT_iface);
}

static HRESULT
CreateRuleEnum(PCWSTR StoreKey, IEnumVARIANT **Object);

static HRESULT WINAPI
Enum_QueryInterface(IEnumVARIANT *iface, REFIID riid, void **Object)
{
    if (IsEqualGUID(riid, &IID_IEnumVARIANT) || IsEqualGUID(riid, &IID_IUnknown))
    {
        IEnumVARIANT_AddRef(iface);
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Enum_AddRef(IEnumVARIANT *iface)
{
    return InterlockedIncrement(&EnumFromInterface(iface)->References);
}

static ULONG WINAPI
Enum_Release(IEnumVARIANT *iface)
{
    PRULE_ENUM Enum = EnumFromInterface(iface);
    LONG References = InterlockedDecrement(&Enum->References);

    if (!References)
    {
        free(Enum->Ids);
        free(Enum);
    }
    return References;
}

static HRESULT WINAPI
Enum_Next(IEnumVARIANT *iface, ULONG Count, VARIANT *Items, ULONG *Fetched)
{
    PRULE_ENUM Enum = EnumFromInterface(iface);
    INetFwRule *Object;
    RULE_DATA Data;
    ULONG Done = 0, Id;
    HRESULT hr = S_OK;

    TRACE("%p %lu %p %p\n", iface, Count, Items, Fetched);

    if (Fetched)
        *Fetched = 0;
    if (!Items || (!Fetched && Count != 1))
        return E_INVALIDARG;

    AcquireSRWLockExclusive(&Enum->Lock);
    while (Done < Count && hr == S_OK)
    {
        hr = NextRule(Enum->StoreKey, Enum->Ids, &Enum->Position, &Data);
        if (hr != S_OK)
            break;
        Id = Enum->Position - 1;
        hr = CreateRuleObject(Enum->StoreKey, Enum->Ids->Ids[Id], &Data, &Object);
        if (FAILED(hr))
            break;
        V_VT(&Items[Done]) = VT_DISPATCH;
        V_DISPATCH(&Items[Done]) = (IDispatch *)Object;
        Done++;
    }
    ReleaseSRWLockExclusive(&Enum->Lock);

    if (FAILED(hr))
    {
        while (Done)
            VariantClear(&Items[--Done]);
    }
    if (Fetched)
        *Fetched = Done;
    return hr;
}

static HRESULT WINAPI
Enum_Skip(IEnumVARIANT *iface, ULONG Count)
{
    PRULE_ENUM Enum = EnumFromInterface(iface);
    RULE_DATA Data;
    HRESULT hr = S_OK;

    AcquireSRWLockExclusive(&Enum->Lock);
    for (; Count && hr == S_OK; Count--)
    {
        hr = NextRule(Enum->StoreKey, Enum->Ids, &Enum->Position, &Data);
        if (hr == S_OK)
            FreeData(&Data);
    }
    ReleaseSRWLockExclusive(&Enum->Lock);
    return hr;
}

static HRESULT WINAPI
Enum_Reset(IEnumVARIANT *iface)
{
    PRULE_ENUM Enum = EnumFromInterface(iface);

    AcquireSRWLockExclusive(&Enum->Lock);
    Enum->Position = 0;
    ReleaseSRWLockExclusive(&Enum->Lock);
    return S_OK;
}

static HRESULT WINAPI
Enum_Clone(IEnumVARIANT *iface, IEnumVARIANT **Object)
{
    PRULE_ENUM Enum = EnumFromInterface(iface), Clone;
    SIZE_T Size = FIELD_OFFSET(RULE_IDS, Ids) + Enum->Ids->Count * sizeof(Enum->Ids->Ids[0]);

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    Clone = calloc(1, sizeof(*Clone));
    if (!Clone)
        return E_OUTOFMEMORY;
    Clone->Ids = malloc(Size);
    if (!Clone->Ids)
    {
        free(Clone);
        return E_OUTOFMEMORY;
    }
    memcpy(Clone->Ids, Enum->Ids, Size);
    Clone->IEnumVARIANT_iface.lpVtbl = iface->lpVtbl;
    Clone->References = 1;
    InitializeSRWLock(&Clone->Lock);
    Clone->StoreKey = Enum->StoreKey;
    AcquireSRWLockShared(&Enum->Lock);
    Clone->Position = Enum->Position;
    ReleaseSRWLockShared(&Enum->Lock);
    *Object = &Clone->IEnumVARIANT_iface;
    return S_OK;
}

static const IEnumVARIANTVtbl EnumVtbl =
{
    Enum_QueryInterface,
    Enum_AddRef,
    Enum_Release,
    Enum_Next,
    Enum_Skip,
    Enum_Reset,
    Enum_Clone,
};

static HRESULT
CreateRuleEnum(PCWSTR StoreKey, IEnumVARIANT **Object)
{
    PRULE_ENUM Enum = calloc(1, sizeof(*Enum));
    HRESULT hr;

    *Object = NULL;
    if (!Enum)
        return E_OUTOFMEMORY;
    hr = QueryRuleIds(StoreKey, &Enum->Ids);
    if (FAILED(hr))
    {
        free(Enum);
        return hr;
    }
    Enum->IEnumVARIANT_iface.lpVtbl = &EnumVtbl;
    Enum->References = 1;
    InitializeSRWLock(&Enum->Lock);
    Enum->StoreKey = StoreKey;
    *Object = &Enum->IEnumVARIANT_iface;
    return S_OK;
}

static HRESULT WINAPI
Rules_get__NewEnum(INetFwRules *iface, IUnknown **Object)
{
    TRACE("%p %p\n", iface, Object);

    if (!Object)
        return E_POINTER;
    return CreateRuleEnum(RulesFromInterface(iface)->StoreKey, (IEnumVARIANT **)Object);
}

static const INetFwRulesVtbl RulesVtbl =
{
    Rules_QueryInterface,
    Rules_AddRef,
    Rules_Release,
    Rules_GetTypeInfoCount,
    Rules_GetTypeInfo,
    Rules_GetIDsOfNames,
    Rules_Invoke,
    Rules_get_Count,
    Rules_Add,
    Rules_Remove,
    Rules_Item,
    Rules_get__NewEnum,
};

HRESULT
NetFwRules_create(PCWSTR StoreKey, INetFwRules **Object)
{
    PRULES Rules = malloc(sizeof(*Rules));

    *Object = NULL;
    if (!Rules)
        return E_OUTOFMEMORY;
    Rules->INetFwRules_iface.lpVtbl = &RulesVtbl;
    Rules->References = 1;
    Rules->StoreKey = StoreKey;
    *Object = &Rules->INetFwRules_iface;
    return S_OK;
}

/* Returns S_FALSE when the group has no rule in these profiles */
static HRESULT
WalkRuleGroup(LONG Profiles, PCWSTR Group, const VARIANT_BOOL *Enable, VARIANT_BOOL *AllEnabled)
{
    ULONG Index = 0;
    PRULE_IDS Ids;
    RULE_DATA Data;
    BOOL Found = FALSE;
    HRESULT hr;

    hr = QueryRuleIds(FirewallRulesKey, &Ids);
    if (FAILED(hr))
        return hr;
    while ((hr = NextRule(FirewallRulesKey, Ids, &Index, &Data)) == S_OK)
    {
        if (Data.Strings[RuleGroup] && !_wcsicmp(Data.Strings[RuleGroup], Group) && (Data.Numbers[RuleProfiles] & Profiles))
        {
            Found = TRUE;
            if (AllEnabled && !Data.Numbers[RuleEnabled])
                *AllEnabled = VARIANT_FALSE;
            /* TODO: a rule that also has other profiles changes in those as well */
            if (Enable)
            {
                Data.Numbers[RuleEnabled] = *Enable != VARIANT_FALSE;
                hr = StoreRule(FirewallRulesKey, Ids->Ids[Index - 1], &Data);
            }
        }
        FreeData(&Data);
        if (FAILED(hr))
            break;
    }
    free(Ids);
    if (FAILED(hr))
        return hr;
    return Found ? S_OK : S_FALSE;
}

HRESULT
EnableRuleGroup(LONG Profiles, PCWSTR Group, VARIANT_BOOL Enable)
{
    return Group ? WalkRuleGroup(Profiles, Group, &Enable, NULL) : E_INVALIDARG;
}

HRESULT
QueryRuleGroup(LONG Profiles, PCWSTR Group, VARIANT_BOOL *Enabled)
{
    HRESULT hr;

    if (!Enabled)
        return E_POINTER;
    *Enabled = VARIANT_FALSE;
    if (!Group)
        return E_INVALIDARG;
    *Enabled = VARIANT_TRUE;
    hr = WalkRuleGroup(Profiles, Group, NULL, Enabled);
    if (hr != S_OK)
        *Enabled = VARIANT_FALSE;
    return hr;
}

static PCWSTR
ProfileKey(NET_FW_PROFILE_TYPE2 Profile)
{
    switch (Profile)
    {
        case NET_FW_PROFILE2_DOMAIN:
            return POLICY_KEY L"DomainProfile";
        case NET_FW_PROFILE2_PRIVATE:
            return POLICY_KEY L"StandardProfile";
        case NET_FW_PROFILE2_PUBLIC:
            return POLICY_KEY L"PublicProfile";
        default:
            return NULL;
    }
}

HRESULT
GetProfileSetting(NET_FW_PROFILE_TYPE2 Profile, PCWSTR Name, DWORD Default, DWORD *Value)
{
    PCWSTR Key = ProfileKey(Profile);
    DWORD Size = sizeof(*Value);
    LSTATUS Error;

    if (!Key)
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    Error = RegGetValueW(HKEY_LOCAL_MACHINE, Key, Name, RRF_RT_REG_DWORD, NULL, Value, &Size);
    if (Error == ERROR_FILE_NOT_FOUND)
    {
        *Value = Default;
        return S_OK;
    }
    return HRESULT_FROM_WIN32(Error);
}

HRESULT
PutProfileSetting(NET_FW_PROFILE_TYPE2 Profile, PCWSTR Name, DWORD Value)
{
    PCWSTR Key = ProfileKey(Profile);

    if (!Key)
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    return HRESULT_FROM_WIN32(RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, Name, REG_DWORD, &Value, sizeof(Value)));
}

HRESULT
RestoreFirewallDefaults(void)
{
    static const PCWSTR Values[] =
    {
        L"EnableFirewall", L"DefaultInboundAction", L"DefaultOutboundAction", L"DoNotAllowExceptions",
        L"DisableNotifications", L"DisableUnicastResponsesToMulticastBroadcast"
    };
    static const NET_FW_PROFILE_TYPE2 Profiles[] =
    {
        NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC
    };
    UINT32 Profile, Value;
    LSTATUS Error;
    HKEY Key;

    for (Profile = 0; Profile < ARRAYSIZE(Profiles); Profile++)
    {
        for (Value = 0; Value < ARRAYSIZE(Values); Value++)
        {
            Error = RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, ProfileKey(Profiles[Profile]), Values[Value]);
            if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND)
                return HRESULT_FROM_WIN32(Error);
        }
    }

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, FirewallRulesKey, 0, KEY_READ | KEY_SET_VALUE | DELETE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return S_OK;
    if (Error == ERROR_SUCCESS)
    {
        Error = RegDeleteTreeW(Key, NULL);
        RegCloseKey(Key);
    }
    return HRESULT_FROM_WIN32(Error);
}
