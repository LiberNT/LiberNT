/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private management interface between fwpuclnt.dll and the WFP filter engine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _WFPIOCTL_H_
#define _WFPIOCTL_H_

#define WFP_ENGINE_DEVICE_NAME     L"\\Device\\WfpEngine"
#define WFP_ENGINE_SYMLINK_NAME    L"\\DosDevices\\WfpEngine"
#define WFP_ENGINE_WIN32_NAME      L"\\\\.\\WfpEngine"

#define WFP_IOCTL(Function) CTL_CODE(FILE_DEVICE_NETWORK, 0x900 + (Function), METHOD_BUFFERED, FILE_ANY_ACCESS)

#define IOCTL_WFP_OPEN                WFP_IOCTL(0)
#define IOCTL_WFP_TRANSACTION_BEGIN   WFP_IOCTL(1)
#define IOCTL_WFP_TRANSACTION_COMMIT  WFP_IOCTL(2)
#define IOCTL_WFP_TRANSACTION_ABORT   WFP_IOCTL(3)
#define IOCTL_WFP_PROVIDER_ADD        WFP_IOCTL(4)
#define IOCTL_WFP_PROVIDER_DELETE     WFP_IOCTL(5)
#define IOCTL_WFP_SUBLAYER_ADD        WFP_IOCTL(6)
#define IOCTL_WFP_SUBLAYER_DELETE     WFP_IOCTL(7)
#define IOCTL_WFP_CALLOUT_ADD         WFP_IOCTL(8)
#define IOCTL_WFP_CALLOUT_DELETE_KEY  WFP_IOCTL(9)
#define IOCTL_WFP_CALLOUT_DELETE_ID   WFP_IOCTL(10)
#define IOCTL_WFP_FILTER_ADD          WFP_IOCTL(11)
#define IOCTL_WFP_FILTER_DELETE_KEY   WFP_IOCTL(12)
#define IOCTL_WFP_FILTER_DELETE_ID    WFP_IOCTL(13)
#define IOCTL_WFP_FILTER_GET          WFP_IOCTL(14)
#define IOCTL_WFP_SERVICE_STATE       WFP_IOCTL(15)
#define IOCTL_WFP_CONTEXT_ADD         WFP_IOCTL(16)
#define IOCTL_WFP_CONTEXT_GET         WFP_IOCTL(17)
#define IOCTL_WFP_CONTEXT_DELETE      WFP_IOCTL(18)
#define IOCTL_WFP_PROVIDER_GET        WFP_IOCTL(19)
#define IOCTL_WFP_FILTER_ENUM_CREATE  WFP_IOCTL(20)
#define IOCTL_WFP_FILTER_ENUM_PAGE    WFP_IOCTL(21)
#define IOCTL_WFP_FILTER_ENUM_DESTROY WFP_IOCTL(22)
#define IOCTL_WFP_CALLOUT_GET         WFP_IOCTL(23)
#define IOCTL_WFP_CALLOUT_SUBSCRIBE   WFP_IOCTL(24)
#define IOCTL_WFP_CALLOUT_UNSUBSCRIBE WFP_IOCTL(25)
#define IOCTL_WFP_CALLOUT_CHANGE      WFP_IOCTL(26)

typedef struct _WFP_IOCTL_FILTER_TEMPLATE
{
    GUID Provider;
    GUID Layer;
    GUID Callout;
    ULONG Type;
    ULONG Flags;
    ULONG ActionMask;
    ULONG HasProvider;
    ULONG HasCallout;
} WFP_IOCTL_FILTER_TEMPLATE, *PWFP_IOCTL_FILTER_TEMPLATE;

typedef struct _WFP_IOCTL_ENUM_PAGE
{
    ULONG Id;
    ULONG Requested;
} WFP_IOCTL_ENUM_PAGE, *PWFP_IOCTL_ENUM_PAGE;

/* The three terminated strings precede the arbitrary, possibly odd-sized data. */
typedef struct _WFP_IOCTL_PROVIDER
{
    GUID Key;
    ULONG Flags;
    ULONG NameSize;
    ULONG DescriptionSize;
    ULONG ServiceSize;
    ULONG DataSize;
} WFP_IOCTL_PROVIDER, *PWFP_IOCTL_PROVIDER;

typedef struct _WFP_IOCTL_GENERAL_CONTEXT
{
    GUID Key;
    GUID ProviderKey;
    ULONG64 Id;
    ULONG Flags;
    ULONG HasProvider;
    ULONG NameSize;
    ULONG DescriptionSize;
    ULONG ProviderSize;
    ULONG DataSize;
    ULONG Type;
    ULONG Reserved;
} WFP_IOCTL_GENERAL_CONTEXT, *PWFP_IOCTL_GENERAL_CONTEXT;

typedef struct _WFP_IOCTL_CALLOUT
{
    GUID Key;
    GUID ProviderKey;
    GUID LayerKey;
    ULONG Flags;
    ULONG Id;
    ULONG HasProvider;
    ULONG NameSize;
    ULONG DescriptionSize;
    ULONG DataSize;
} WFP_IOCTL_CALLOUT, *PWFP_IOCTL_CALLOUT;

typedef struct _WFP_IOCTL_CALLOUT_SUBSCRIPTION
{
    GUID ProviderKey;
    GUID LayerKey;
    ULONG64 Event;
    ULONG Flags;
    ULONG HasProvider;
} WFP_IOCTL_CALLOUT_SUBSCRIPTION, *PWFP_IOCTL_CALLOUT_SUBSCRIPTION;

typedef struct _WFP_IOCTL_CALLOUT_CHANGE
{
    GUID Key;
    ULONG Id;
    ULONG Type;
} WFP_IOCTL_CALLOUT_CHANGE, *PWFP_IOCTL_CALLOUT_CHANGE;

typedef struct _WFP_IOCTL_OPEN
{
    ULONG Flags;
    ULONG TransactionTimeout;
} WFP_IOCTL_OPEN, *PWFP_IOCTL_OPEN;

typedef struct _WFP_IOCTL_OBJECT
{
    GUID Key;
    GUID ProviderKey;
    GUID LayerKey;
    ULONG Flags;
    USHORT Weight;
    BOOLEAN HasProvider;
} WFP_IOCTL_OBJECT, *PWFP_IOCTL_OBJECT;

typedef struct _WFP_IOCTL_VALUE
{
    ULONG Type;
    ULONG Size;
    ULONG Offset;
    ULONG64 Number;
} WFP_IOCTL_VALUE, *PWFP_IOCTL_VALUE;

typedef struct _WFP_IOCTL_CONDITION
{
    GUID FieldKey;
    ULONG MatchType;
    WFP_IOCTL_VALUE Value;
    WFP_IOCTL_VALUE High;
} WFP_IOCTL_CONDITION, *PWFP_IOCTL_CONDITION;

typedef struct _WFP_IOCTL_FILTER
{
    GUID FilterKey;
    GUID ProviderKey;
    GUID LayerKey;
    GUID SubLayerKey;
    GUID ActionKey;
    ULONG Flags;
    ULONG ActionType;
    ULONG WeightType;
    ULONG ConditionCount;
    ULONG64 Weight;
    ULONG64 RawContext;
    BOOLEAN HasProvider;
    WFP_IOCTL_VALUE Name;
    WFP_IOCTL_VALUE Description;
    WFP_IOCTL_VALUE ProviderData;
    WFP_IOCTL_CONDITION Conditions[ANYSIZE_ARRAY];
} WFP_IOCTL_FILTER, *PWFP_IOCTL_FILTER;

typedef struct _WFP_IOCTL_FILTER_QUERY
{
    GUID Key;
    ULONG64 Id;
    BOOLEAN ByKey;
} WFP_IOCTL_FILTER_QUERY, *PWFP_IOCTL_FILTER_QUERY;

typedef struct _WFP_IOCTL_BLOCK
{
    ULONG Size;
    ULONG Count;
    ULONG64 Data[ANYSIZE_ARRAY];
} WFP_IOCTL_BLOCK, *PWFP_IOCTL_BLOCK;

static __inline
ULONG
WfpMeasureCallout(
    _In_ const FWPM_CALLOUT0 *Callout,
    _Out_ PWFP_IOCTL_CALLOUT Header)
{
    const FWPM_DISPLAY_DATA0 *Display = &Callout->displayData;
    UINT64 Name, Description, Total;

    Name = Display->name ? ((UINT64)wcslen(Display->name) + 1) * sizeof(WCHAR) : 0;
    Description = Display->description ? ((UINT64)wcslen(Display->description) + 1) * sizeof(WCHAR) : 0;
    Total = sizeof(*Header) + Name + Description + Callout->providerData.size;
    if (Total != (ULONG)Total)
        return 0;

    RtlZeroMemory(Header, sizeof(*Header));
    Header->Key = Callout->calloutKey;
    Header->LayerKey = Callout->applicableLayer;
    Header->Flags = Callout->flags;
    Header->Id = Callout->calloutId;
    if (Callout->providerKey)
    {
        Header->HasProvider = TRUE;
        Header->ProviderKey = *Callout->providerKey;
    }
    Header->NameSize = (ULONG)Name;
    Header->DescriptionSize = (ULONG)Description;
    Header->DataSize = Callout->providerData.size;
    return (ULONG)Total;
}

static __inline
VOID
WfpPackCallout(
    _In_ const FWPM_CALLOUT0 *Callout,
    _In_ const WFP_IOCTL_CALLOUT *Header,
    _Out_ PWFP_IOCTL_CALLOUT Record)
{
    PUCHAR Cursor = (PUCHAR)(Record + 1);

    *Record = *Header;
    if (Header->NameSize)
        RtlCopyMemory(Cursor, Callout->displayData.name, Header->NameSize);
    Cursor += Header->NameSize;
    if (Header->DescriptionSize)
        RtlCopyMemory(Cursor, Callout->displayData.description, Header->DescriptionSize);
    Cursor += Header->DescriptionSize;
    if (Header->DataSize)
        RtlCopyMemory(Cursor, Callout->providerData.data, Header->DataSize);
}

static __inline
BOOLEAN
WfpUnpackCallout(
    _In_reads_bytes_(Length) PWFP_IOCTL_CALLOUT Record,
    _In_ ULONG Length,
    _Out_ FWPM_CALLOUT0 *Callout)
{
    PUCHAR Cursor;

    if (Length < sizeof(*Record) ||
        (UINT64)sizeof(*Record) + Record->NameSize + Record->DescriptionSize + Record->DataSize != Length ||
        Record->HasProvider > 1 || (Record->NameSize % sizeof(WCHAR)) || (Record->DescriptionSize % sizeof(WCHAR)))
        return FALSE;

    RtlZeroMemory(Callout, sizeof(*Callout));
    Callout->calloutKey = Record->Key;
    Callout->applicableLayer = Record->LayerKey;
    Callout->flags = Record->Flags;
    Callout->calloutId = Record->Id;
    Callout->providerKey = Record->HasProvider ? &Record->ProviderKey : NULL;
    Cursor = (PUCHAR)(Record + 1);
    if (Record->NameSize)
    {
        Callout->displayData.name = (PWSTR)Cursor;
        Cursor += Record->NameSize;
        if (((PWSTR)Cursor)[-1])
            return FALSE;
    }
    if (Record->DescriptionSize)
    {
        Callout->displayData.description = (PWSTR)Cursor;
        Cursor += Record->DescriptionSize;
        if (((PWSTR)Cursor)[-1])
            return FALSE;
    }
    Callout->providerData.size = Record->DataSize;
    Callout->providerData.data = Record->DataSize ? Cursor : NULL;
    return TRUE;
}

static __inline
ULONG
WfpMeasureProvider(
    _In_ const FWPM_PROVIDER0 *Provider,
    _Out_ PWFP_IOCTL_PROVIDER Header)
{
    const FWPM_DISPLAY_DATA0 *Display = &Provider->displayData;
    UINT64 Name, Description, Service, Total;

    Name = ((UINT64)wcslen(Display->name) + 1) * sizeof(WCHAR);
    Description = Display->description ? ((UINT64)wcslen(Display->description) + 1) * sizeof(WCHAR) : 0;
    Service = Provider->serviceName ? ((UINT64)wcslen(Provider->serviceName) + 1) * sizeof(WCHAR) : 0;
    Total = sizeof(*Header) + Name + Description + Service + Provider->providerData.size;
    if (Total != (ULONG)Total)
        return 0;

    Header->Key = Provider->providerKey;
    Header->Flags = Provider->flags;
    Header->NameSize = (ULONG)Name;
    Header->DescriptionSize = (ULONG)Description;
    Header->ServiceSize = (ULONG)Service;
    Header->DataSize = Provider->providerData.size;
    return (ULONG)Total;
}

static __inline
VOID
WfpPackProvider(
    _In_ const FWPM_PROVIDER0 *Provider,
    _In_ const WFP_IOCTL_PROVIDER *Header,
    _Out_ PWFP_IOCTL_PROVIDER Record)
{
    PUCHAR Cursor = (PUCHAR)(Record + 1);

    *Record = *Header;
    RtlCopyMemory(Cursor, Provider->displayData.name, Header->NameSize);
    Cursor += Header->NameSize;
    if (Header->DescriptionSize)
    {
        RtlCopyMemory(Cursor, Provider->displayData.description, Header->DescriptionSize);
        Cursor += Header->DescriptionSize;
    }
    if (Header->ServiceSize)
    {
        RtlCopyMemory(Cursor, Provider->serviceName, Header->ServiceSize);
        Cursor += Header->ServiceSize;
    }
    if (Header->DataSize)
        RtlCopyMemory(Cursor, Provider->providerData.data, Header->DataSize);
}

static __inline
BOOLEAN
WfpUnpackProvider(
    _In_reads_bytes_(Length) PWFP_IOCTL_PROVIDER Record,
    _In_ ULONG Length,
    _Out_ FWPM_PROVIDER0 *Provider)
{
    PWSTR Text;

    if (Length < sizeof(*Record) ||
        (UINT64)sizeof(*Record) + Record->NameSize + Record->DescriptionSize + Record->ServiceSize + Record->DataSize != Length ||
        !Record->NameSize || (Record->NameSize % sizeof(WCHAR)) ||
        (Record->DescriptionSize % sizeof(WCHAR)) || (Record->ServiceSize % sizeof(WCHAR)))
        return FALSE;

    Provider->providerKey = Record->Key;
    Provider->flags = Record->Flags;
    Text = (PWSTR)(Record + 1);
    Provider->displayData.name = Text;
    Text += Record->NameSize / sizeof(WCHAR);
    if (Text[-1])
        return FALSE;
    Provider->displayData.description = Record->DescriptionSize ? Text : NULL;
    Text += Record->DescriptionSize / sizeof(WCHAR);
    if (Text[-1])
        return FALSE;
    Provider->serviceName = Record->ServiceSize ? Text : NULL;
    Text += Record->ServiceSize / sizeof(WCHAR);
    if (Text[-1])
        return FALSE;
    Provider->providerData.size = Record->DataSize;
    Provider->providerData.data = Record->DataSize ? (PUCHAR)Text : NULL;
    return TRUE;
}

static __inline
BOOLEAN
WfpValidContext(
    _In_reads_bytes_(Length) const WFP_IOCTL_GENERAL_CONTEXT *Data,
    _In_ ULONG Length)
{
    const WCHAR *Text;
    ULONG NameLength, DescriptionLength;

    if (Length < sizeof(*Data) ||
        (UINT64)sizeof(*Data) + Data->NameSize + Data->DescriptionSize + Data->ProviderSize + Data->DataSize != Length ||
        Data->HasProvider > 1 || !Data->NameSize ||
        (Data->Type != FWPM_GENERAL_CONTEXT && Data->Type != FWPM_CLASSIFY_OPTIONS_CONTEXT) ||
        (Data->NameSize % sizeof(WCHAR)) || (Data->DescriptionSize % sizeof(WCHAR)))
        return FALSE;

    Text = (const WCHAR *)(Data + 1);
    NameLength = Data->NameSize / sizeof(WCHAR);
    DescriptionLength = Data->DescriptionSize / sizeof(WCHAR);
    return !Text[NameLength - 1] && (!DescriptionLength || !Text[NameLength + DescriptionLength - 1]);
}

#endif
