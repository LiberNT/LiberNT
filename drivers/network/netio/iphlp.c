/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel-mode IP Helper entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <netiodef.h>
#include <ws2def.h>
#include <ws2ipdef.h>
#define IPHLPAPI_DLL_LINKAGE
#include <netioapi.h>
#include <tdiinfo.h>
#include <tcpioctl.h>
#include <tcpip_undoc.h>

#define NETIO_IPHLP_TAG 'hIeN'
#define NETIO_MAX_ENTITIES 256
#define NETIO_MAX_ROUTES 128
#define NETIO_MAX_ADDRESSES 64

typedef struct _NETIO_TDI_ROUTE
{
    ULONG Dest;
    ULONG Index;
    ULONG Metric1;
    ULONG Metric2;
    ULONG Metric3;
    ULONG Metric4;
    ULONG NextHop;
    ULONG Type;
    ULONG Proto;
    ULONG Age;
    ULONG Mask;
    ULONG Metric5;
    ULONG Info;
} NETIO_TDI_ROUTE, *PNETIO_TDI_ROUTE;

C_ASSERT(sizeof(MIB_IPFORWARD_ROW2) == 0x68);
C_ASSERT(FIELD_OFFSET(MIB_IPFORWARD_ROW2, SitePrefixLength) == 0x48);
C_ASSERT(FIELD_OFFSET(MIB_IPFORWARD_ROW2, ValidLifetime) == 0x4C);
C_ASSERT(FIELD_OFFSET(MIB_IPFORWARD_ROW2, Loopback) == 0x5C);
C_ASSERT(sizeof(MIB_UNICASTIPADDRESS_ROW) == 0x50);
C_ASSERT(FIELD_OFFSET(MIB_UNICASTIPADDRESS_ROW, PrefixOrigin) == 0x2C);
C_ASSERT(FIELD_OFFSET(MIB_UNICASTIPADDRESS_ROW, OnLinkPrefixLength) == 0x3C);
C_ASSERT(sizeof(MIB_IPINTERFACE_ROW) == 0xA8);
C_ASSERT(FIELD_OFFSET(MIB_IPINTERFACE_ROW, BaseReachableTime) == 0x3C);
C_ASSERT(FIELD_OFFSET(MIB_IPINTERFACE_ROW, NlMtu) == 0x98);

VOID
NTAPI
InitializeIpForwardEntry(
    _Out_ PMIB_IPFORWARD_ROW2 Row)
{
    RtlZeroMemory(Row, sizeof(*Row));
    Row->SitePrefixLength = 0xFF;
    Row->ValidLifetime = 0xFFFFFFFF;
    Row->PreferredLifetime = 0xFFFFFFFF;
    Row->Metric = 0xFFFFFFFF;
    Row->Protocol = (NL_ROUTE_PROTOCOL)0xFFFFFFFF;
    Row->Loopback = (BOOLEAN)0xFF;
    Row->AutoconfigureAddress = (BOOLEAN)0xFF;
    Row->Publish = (BOOLEAN)0xFF;
    Row->Immortal = (BOOLEAN)0xFF;
}

VOID
NTAPI
InitializeUnicastIpAddressEntry(
    _Out_ PMIB_UNICASTIPADDRESS_ROW Row)
{
    RtlZeroMemory(Row, sizeof(*Row));
    Row->PrefixOrigin = IpPrefixOriginUnchanged;
    Row->SuffixOrigin = IpSuffixOriginUnchanged;
    Row->ValidLifetime = 0xFFFFFFFF;
    Row->PreferredLifetime = 0xFFFFFFFF;
    Row->OnLinkPrefixLength = 0xFF;
}

VOID
NTAPI
InitializeIpInterfaceEntry(
    _Inout_ PMIB_IPINTERFACE_ROW Row)
{
    RtlFillMemory(Row, sizeof(*Row), 0xFF);
    Row->Family = AF_UNSPEC;
    Row->InterfaceLuid.Value = 0;
    Row->InterfaceIndex = 0;
    Row->BaseReachableTime = 0;
    Row->RetransmitTime = 0;
    Row->PathMtuDiscoveryTimeout = 0;
    Row->NlMtu = 0;
}

VOID
NTAPI
FreeMibTable(
    _In_ PVOID Memory)
{
    if (Memory != NULL)
        ExFreePoolWithTag(Memory, NETIO_IPHLP_TAG);
}

static
NTSTATUS
NetioTcpQuery(
    _In_ HANDLE Tcp,
    _In_ ULONG Entity,
    _In_ ULONG Instance,
    _In_ ULONG Class,
    _In_ ULONG Id,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Returned);

static
NTSTATUS
NetioQueryInterfaceEntities(
    _In_ HANDLE Tcp,
    _Outptr_ TDIEntityID **Entities,
    _Out_ PULONG Count)
{
    TDIEntityID *Buffer;
    ULONG Length = 16 * sizeof(TDIEntityID);
    ULONG Returned = 0;
    const ULONG MaximumLength = MAX_TDI_ENTITIES * sizeof(TDIEntityID);
    NTSTATUS Status;

    *Entities = NULL;
    *Count = 0;

    for (;;)
    {
        Buffer = ExAllocatePoolWithTag(PagedPool, Length, NETIO_IPHLP_TAG);
        if (Buffer == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = NetioTcpQuery(Tcp, GENERIC_ENTITY, 0, INFO_CLASS_GENERIC, ENTITY_LIST_ID,
                               Buffer, Length, &Returned);
        if (NT_SUCCESS(Status))
        {
            if (Returned > Length || Returned % sizeof(*Buffer) != 0)
            {
                ExFreePoolWithTag(Buffer, NETIO_IPHLP_TAG);
                return STATUS_DATA_ERROR;
            }
            *Entities = Buffer;
            *Count = Returned / sizeof(TDIEntityID);
            return STATUS_SUCCESS;
        }

        ExFreePoolWithTag(Buffer, NETIO_IPHLP_TAG);
        if (Status != STATUS_BUFFER_TOO_SMALL || Length >= MaximumLength)
            return Status;
        Length = min(Length * 2, MaximumLength);
    }
}

static
ULONG
NetioHexDigit(
    _In_ WCHAR Character)
{
    if (Character >= L'0' && Character <= L'9')
        return Character - L'0';
    if (Character >= L'a' && Character <= L'f')
        return Character - L'a' + 10;
    if (Character >= L'A' && Character <= L'F')
        return Character - L'A' + 10;
    return 0xFFFFFFFF;
}

static
BOOLEAN
NetioParseHex(
    _In_reads_(Length) CONST WCHAR *Text,
    _In_ ULONG Length,
    _Out_ PULONG Value)
{
    ULONG Result = 0;
    ULONG Digit;
    ULONG i;

    for (i = 0; i < Length; i++)
    {
        Digit = NetioHexDigit(Text[i]);
        if (Digit == 0xFFFFFFFF)
            return FALSE;
        Result = (Result << 4) | Digit;
    }

    *Value = Result;
    return TRUE;
}

static
BOOLEAN
NetioParseGuidText(
    _In_ PCWSTR Text,
    _Out_ GUID *Guid)
{
    ULONG Value;
    ULONG i;

    if (Text[0] != L'{' || Text[9] != L'-' || Text[14] != L'-' ||
        Text[19] != L'-' || Text[24] != L'-' || Text[37] != L'}')
    {
        return FALSE;
    }

    if (!NetioParseHex(Text + 1, 8, &Value))
        return FALSE;
    Guid->Data1 = Value;
    if (!NetioParseHex(Text + 10, 4, &Value))
        return FALSE;
    Guid->Data2 = (USHORT)Value;
    if (!NetioParseHex(Text + 15, 4, &Value))
        return FALSE;
    Guid->Data3 = (USHORT)Value;

    for (i = 0; i < 2; i++)
    {
        if (!NetioParseHex(Text + 20 + i * 2, 2, &Value))
            return FALSE;
        Guid->Data4[i] = (UCHAR)Value;
    }
    for (i = 2; i < 8; i++)
    {
        if (!NetioParseHex(Text + 25 + (i - 2) * 2, 2, &Value))
            return FALSE;
        Guid->Data4[i] = (UCHAR)Value;
    }

    return TRUE;
}

static
NTSTATUS
NetioBuildConnectionKeyPath(
    _In_ PCWSTR GuidText,
    _Out_ PUNICODE_STRING KeyPath,
    _Out_writes_(KeyPathBufferChars) PWCHAR KeyPathBuffer,
    _In_ USHORT KeyPathBufferChars)
{
    static CONST WCHAR Prefix[] = L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\";
    static CONST WCHAR Suffix[] = L"\\Connection";
    ULONG PrefixChars = sizeof(Prefix) / sizeof(WCHAR) - 1;
    ULONG SuffixChars = sizeof(Suffix) / sizeof(WCHAR) - 1;
    ULONG GuidChars = 38;
    ULONG TotalChars = PrefixChars + GuidChars + SuffixChars;

    if (TotalChars + 1 > KeyPathBufferChars)
        return STATUS_BUFFER_TOO_SMALL;

    RtlCopyMemory(KeyPathBuffer, Prefix, PrefixChars * sizeof(WCHAR));
    RtlCopyMemory(KeyPathBuffer + PrefixChars, GuidText, GuidChars * sizeof(WCHAR));
    RtlCopyMemory(KeyPathBuffer + PrefixChars + GuidChars, Suffix, SuffixChars * sizeof(WCHAR));
    KeyPathBuffer[TotalChars] = L'\0';
    KeyPath->Buffer = KeyPathBuffer;
    KeyPath->Length = (USHORT)(TotalChars * sizeof(WCHAR));
    KeyPath->MaximumLength = (USHORT)(KeyPathBufferChars * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static
BOOLEAN
NetioReadConnectionAlias(
    _In_ PCWSTR GuidText,
    _Out_writes_(AliasChars) PWCHAR Alias,
    _In_ ULONG AliasChars)
{
    UCHAR ValueBuffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + (IF_MAX_STRING_SIZE + 1) * sizeof(WCHAR)];
    WCHAR KeyPathBuffer[192];
    UNICODE_STRING KeyPath;
    UNICODE_STRING ValueName;
    OBJECT_ATTRIBUTES Attributes;
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PKEY_VALUE_PARTIAL_INFORMATION)ValueBuffer;
    HANDLE Key;
    ULONG Returned = 0;
    ULONG Chars;
    NTSTATUS Status;

    Status = NetioBuildConnectionKeyPath(GuidText, &KeyPath, KeyPathBuffer, RTL_NUMBER_OF(KeyPathBuffer));
    if (!NT_SUCCESS(Status))
        return FALSE;

    InitializeObjectAttributes(&Attributes, &KeyPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_READ, &Attributes);
    if (!NT_SUCCESS(Status))
        return FALSE;

    RtlInitUnicodeString(&ValueName, L"Name");
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation,
                             Value, sizeof(ValueBuffer), &Returned);
    ZwClose(Key);
    if (!NT_SUCCESS(Status) || Value->Type != REG_SZ || Value->DataLength < sizeof(WCHAR))
        return FALSE;

    Chars = Value->DataLength / sizeof(WCHAR);
    if (Chars > 0 && ((PWCHAR)Value->Data)[Chars - 1] == L'\0')
        Chars--;
    if (Chars == 0 || Chars >= AliasChars)
        return FALSE;

    RtlCopyMemory(Alias, Value->Data, Chars * sizeof(WCHAR));
    Alias[Chars] = L'\0';
    return TRUE;
}

static
VOID
NetioCopyAnsiToUnicode(
    _Out_writes_(DestChars) PWCHAR Dest,
    _In_ ULONG DestChars,
    _In_reads_bytes_(Length) CONST UCHAR *Source,
    _In_ ULONG Length)
{
    ULONG Converted = 0;
    NTSTATUS Status;

    if (DestChars == 0)
        return;

    Status = RtlMultiByteToUnicodeN(Dest, (DestChars - 1) * sizeof(WCHAR), &Converted,
                                    (PCCH)Source, Length);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW)
        Converted = 0;
    Dest[Converted / sizeof(WCHAR)] = L'\0';
}

static
IF_OPER_STATUS
NetioMapOperStatus(
    _In_ ULONG LegacyStatus)
{
    if (LegacyStatus == MIB_IF_OPER_STATUS_OPERATIONAL || LegacyStatus == MIB_IF_OPER_STATUS_CONNECTED)
        return IfOperStatusUp;
    if (LegacyStatus == MIB_IF_OPER_STATUS_CONNECTING)
        return IfOperStatusDormant;
    if (LegacyStatus == MIB_IF_OPER_STATUS_NON_OPERATIONAL || LegacyStatus == MIB_IF_OPER_STATUS_DISCONNECTED)
        return IfOperStatusDown;
    return IfOperStatusUnknown;
}

static
NDIS_MEDIUM
NetioMapMediaType(
    _In_ IFTYPE Type)
{
    switch (Type)
    {
        case IF_TYPE_ETHERNET_CSMACD:
            return NdisMedium802_3;
        case IF_TYPE_ISO88025_TOKENRING:
            return NdisMedium802_5;
        case IF_TYPE_FDDI:
            return NdisMediumFddi;
        case IF_TYPE_PPP:
            return NdisMediumWan;
        case IF_TYPE_ATM:
            return NdisMediumAtm;
        case IF_TYPE_IEEE80211:
            return NdisMediumNative802_11;
        case IF_TYPE_SOFTWARE_LOOPBACK:
            return NdisMediumLoopback;
        default:
            return NdisMediumMax;
    }
}

static
NTSTATUS
NetioFillInterfaceRow(
    _In_ HANDLE Tcp,
    _In_ CONST TDIEntityID *Entity,
    _In_ MIB_IF_TABLE_LEVEL Level,
    _Out_ PMIB_IF_ROW2 Row)
{
    UCHAR EntryBuffer[FIELD_OFFSET(IFEntry, if_descr[256])];
    IFEntry *Entry = (IFEntry *)EntryBuffer;
    WCHAR Description[IF_MAX_STRING_SIZE + 1];
    ULONG Returned = 0;
    ULONG DescriptionOffset;
    ULONG DescriptionLength;
    ULONG PhysicalLength;
    ULONG64 LinkSpeed;
    NTSTATUS Status;
    PCWSTR GuidText;
    GUID InterfaceGuid;

    RtlZeroMemory(Description, sizeof(Description));
    RtlZeroMemory(EntryBuffer, sizeof(EntryBuffer));
    Status = NetioTcpQuery(Tcp, Entity->tei_entity, Entity->tei_instance, INFO_CLASS_PROTOCOL,
                           IF_MIB_STATS_ID, EntryBuffer, sizeof(EntryBuffer), &Returned);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Returned < FIELD_OFFSET(IFEntry, if_descr[0]))
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Row, sizeof(*Row));
    Row->InterfaceIndex = Entry->if_index;
    Row->InterfaceLuid.Info.IfType = Entry->if_type;
    Row->InterfaceLuid.Info.NetLuidIndex = Entry->if_index;

    DescriptionOffset = FIELD_OFFSET(IFEntry, if_descr[0]);
    DescriptionLength = min(Entry->if_descrlen, Returned - DescriptionOffset);
    DescriptionLength = min(DescriptionLength, 255U);
    NetioCopyAnsiToUnicode(Description, RTL_NUMBER_OF(Description), Entry->if_descr, DescriptionLength);
    RtlCopyMemory(Row->Description, Description, sizeof(Row->Description));

    GuidText = wcschr(Description, L'{');
    if (GuidText != NULL && wcslen(GuidText) >= 38 && NetioParseGuidText(GuidText, &InterfaceGuid))
    {
        Row->InterfaceGuid = InterfaceGuid;
        NetioReadConnectionAlias(GuidText, Row->Alias, RTL_NUMBER_OF(Row->Alias));
    }

    C_ASSERT(sizeof(Entry->if_physaddr) <= sizeof(Row->PhysicalAddress));
    PhysicalLength = min(Entry->if_physaddrlen, sizeof(Entry->if_physaddr));
    Row->PhysicalAddressLength = PhysicalLength;
    RtlCopyMemory(Row->PhysicalAddress, Entry->if_physaddr, PhysicalLength);
    RtlCopyMemory(Row->PermanentPhysicalAddress, Entry->if_physaddr, PhysicalLength);

    Row->Mtu = Entry->if_mtu;
    Row->Type = Entry->if_type;
    Row->TunnelType = TUNNEL_TYPE_NONE;
    Row->MediaType = NetioMapMediaType(Row->Type);
    Row->PhysicalMediumType = Row->Type == IF_TYPE_IEEE80211 ? NdisPhysicalMediumNative802_11 :
        Row->Type == IF_TYPE_ETHERNET_CSMACD ? NdisPhysicalMedium802_3 : NdisPhysicalMediumUnspecified;
    Row->AccessType = Row->Type == IF_TYPE_SOFTWARE_LOOPBACK ? NET_IF_ACCESS_LOOPBACK :
        Row->Type == IF_TYPE_PPP ? NET_IF_ACCESS_POINT_TO_POINT : NET_IF_ACCESS_BROADCAST;
    Row->DirectionType = NET_IF_DIRECTION_SENDRECEIVE;
    Row->InterfaceAndOperStatusFlags.HardwareInterface = Row->Type != IF_TYPE_SOFTWARE_LOOPBACK;
    Row->InterfaceAndOperStatusFlags.ConnectorPresent = Row->Type != IF_TYPE_SOFTWARE_LOOPBACK;

    Row->OperStatus = NetioMapOperStatus(Entry->if_operstatus);
    Row->AdminStatus = (NET_IF_ADMIN_STATUS)Entry->if_adminstatus;
    Row->MediaConnectState = Row->OperStatus == IfOperStatusUp ? MediaConnectStateConnected :
        Row->OperStatus == IfOperStatusDown ? MediaConnectStateDisconnected : MediaConnectStateUnknown;
    Row->InterfaceAndOperStatusFlags.NotMediaConnected = Row->MediaConnectState == MediaConnectStateDisconnected;
    Row->ConnectionType = NET_IF_CONNECTION_DEDICATED;

    LinkSpeed = Entry->if_speed;
    Row->TransmitLinkSpeed = LinkSpeed;
    Row->ReceiveLinkSpeed = LinkSpeed;

    if (Level != MibIfTableNormalWithoutStatistics)
    {
        Row->InOctets = Entry->if_inoctets;
        Row->InUcastPkts = Entry->if_inucastpkts;
        Row->InNUcastPkts = Entry->if_innucastpkts;
        Row->InDiscards = Entry->if_indiscards;
        Row->InErrors = Entry->if_inerrors;
        Row->InUnknownProtos = Entry->if_inunknownprotos;
        Row->OutOctets = Entry->if_outoctets;
        Row->OutUcastPkts = Entry->if_outucastpkts;
        Row->OutNUcastPkts = Entry->if_outnucastpkts;
        Row->OutDiscards = Entry->if_outdiscards;
        Row->OutErrors = Entry->if_outerrors;
        Row->OutQLen = Entry->if_outqlen;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
NetioEnumerateInterfaceTable(
    _In_ MIB_IF_TABLE_LEVEL Level,
    _Outptr_ PMIB_IF_TABLE2 *Table)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Tcp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    TDIEntityID *Entities = NULL;
    PMIB_IF_TABLE2 Result = NULL;
    HANDLE Tcp = NULL;
    ULONG EntityCount = 0;
    ULONG InterfaceCount = 0;
    ULONG RowCount = 0;
    ULONG i;
    SIZE_T Size;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&Tcp, GENERIC_READ | SYNCHRONIZE, &Attributes, &Io, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NetioQueryInterfaceEntities(Tcp, &Entities, &EntityCount);
    if (!NT_SUCCESS(Status))
        goto Done;

    for (i = 0; i < EntityCount; i++)
    {
        if (Entities[i].tei_entity == IF_ENTITY)
            InterfaceCount++;
    }

    C_ASSERT(MAX_TDI_ENTITIES <= (MAXULONG - FIELD_OFFSET(MIB_IF_TABLE2, Table)) / sizeof(MIB_IF_ROW2));
    Size = FIELD_OFFSET(MIB_IF_TABLE2, Table) + (SIZE_T)InterfaceCount * sizeof(MIB_IF_ROW2);
    Result = ExAllocatePoolWithTag(PagedPool, Size, NETIO_IPHLP_TAG);
    if (Result == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlZeroMemory(Result, Size);

    for (i = 0; i < EntityCount; i++)
    {
        if (Entities[i].tei_entity != IF_ENTITY)
            continue;
        Status = NetioFillInterfaceRow(Tcp, &Entities[i], Level, &Result->Table[RowCount]);
        if (!NT_SUCCESS(Status))
            goto Done;
        RowCount++;
    }
    Result->NumEntries = RowCount;
    *Table = Result;
    Result = NULL;
    Status = STATUS_SUCCESS;

Done:
    if (Result != NULL)
        ExFreePoolWithTag(Result, NETIO_IPHLP_TAG);
    if (Entities != NULL)
        ExFreePoolWithTag(Entities, NETIO_IPHLP_TAG);
    ZwClose(Tcp);
    return Status;
}

NTSTATUS
NTAPI
GetIfTable2Ex(
    _In_ MIB_IF_TABLE_LEVEL Level,
    _Outptr_ PMIB_IF_TABLE2 *Table)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Table == NULL || Level > MibIfTableNormalWithoutStatistics)
        return STATUS_INVALID_PARAMETER;
    *Table = NULL;
    return NetioEnumerateInterfaceTable(Level, Table);
}

NTSTATUS
NTAPI
GetIfTable2(
    _Outptr_ PMIB_IF_TABLE2 *Table)
{
    return GetIfTable2Ex(MibIfTableNormal, Table);
}

NTSTATUS
NTAPI
ConvertInterfaceAliasToLuid(
    _In_ CONST WCHAR *InterfaceAlias,
    _Out_ PNET_LUID InterfaceLuid)
{
    PMIB_IF_TABLE2 Table = NULL;
    UNICODE_STRING RequestedAlias;
    UNICODE_STRING TableAlias;
    ULONG i;
    SIZE_T Length;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (InterfaceAlias == NULL || InterfaceAlias[0] == L'\0' || InterfaceLuid == NULL)
        return STATUS_INVALID_PARAMETER;

    InterfaceLuid->Value = 0;
    Length = wcslen(InterfaceAlias);
    if (Length > IF_MAX_STRING_SIZE)
        return STATUS_INVALID_PARAMETER;

    Status = GetIfTable2Ex(MibIfTableNormalWithoutStatistics, &Table);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitUnicodeString(&RequestedAlias, InterfaceAlias);
    Status = STATUS_INVALID_PARAMETER;
    for (i = 0; i < Table->NumEntries; i++)
    {
        RtlInitUnicodeString(&TableAlias, Table->Table[i].Alias);
        if (RtlEqualUnicodeString(&TableAlias, &RequestedAlias, TRUE))
        {
            *InterfaceLuid = Table->Table[i].InterfaceLuid;
            Status = STATUS_SUCCESS;
            break;
        }
    }

    FreeMibTable(Table);
    return Status;
}

NTSTATUS
NTAPI
GetIfEntry2(
    _Inout_ PMIB_IF_ROW2 Row)
{
    if (Row == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
GetIpInterfaceTable(
    _In_ ADDRESS_FAMILY Family,
    _Outptr_ PMIB_IPINTERFACE_TABLE *Table)
{
    UNREFERENCED_PARAMETER(Family);

    if (Table == NULL)
        return STATUS_INVALID_PARAMETER;
    *Table = NULL;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
GetIpInterfaceEntry(
    _Inout_ PMIB_IPINTERFACE_ROW Row)
{
    if (Row == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
SetIpInterfaceEntry(
    _Inout_ PMIB_IPINTERFACE_ROW Row)
{
    if (Row == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
GetUnicastIpAddressTable(
    _In_ ADDRESS_FAMILY Family,
    _Outptr_ PMIB_UNICASTIPADDRESS_TABLE *Table)
{
    UNREFERENCED_PARAMETER(Family);

    if (Table == NULL)
        return STATUS_INVALID_PARAMETER;
    *Table = NULL;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
GetUnicastIpAddressEntry(
    _Inout_ PMIB_UNICASTIPADDRESS_ROW Row)
{
    if (Row == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
CreateUnicastIpAddressEntry(
    _In_ CONST MIB_UNICASTIPADDRESS_ROW *Row)
{
    if (Row == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
DeleteUnicastIpAddressEntry(
    _In_ CONST MIB_UNICASTIPADDRESS_ROW *Row)
{
    if (Row == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

static
NTSTATUS
NetioTcpQuery(
    _In_ HANDLE Tcp,
    _In_ ULONG Entity,
    _In_ ULONG Instance,
    _In_ ULONG Class,
    _In_ ULONG Id,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Returned)
{
    TCP_REQUEST_QUERY_INFORMATION_EX Request;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.ID.toi_entity.tei_entity = Entity;
    Request.ID.toi_entity.tei_instance = Instance;
    Request.ID.toi_class = Class;
    Request.ID.toi_type = INFO_TYPE_PROVIDER;
    Request.ID.toi_id = Id;

    Status = ZwDeviceIoControlFile(Tcp, NULL, NULL, NULL, &Io, IOCTL_TCP_QUERY_INFORMATION_EX,
                                   &Request, sizeof(Request), Buffer, Length);
    *Returned = NT_SUCCESS(Status) ? (ULONG)Io.Information : 0;
    return Status;
}

static
ULONG
NetioPrefixLength(
    _In_ ULONG NetworkMask)
{
    ULONG Mask = RtlUlongByteSwap(NetworkMask), Length = 0;

    while (Length < 32 && (Mask & (0x80000000UL >> Length)))
        Length++;
    return Length;
}

static
NTSTATUS
NetioGetBestRoute6(
    _In_ NET_IFINDEX InterfaceIndex,
    _In_opt_ CONST SOCKADDR_INET *SourceAddress,
    _In_ CONST SOCKADDR_INET *DestinationAddress,
    _Out_ PMIB_IPFORWARD_ROW2 BestRoute,
    _Out_ SOCKADDR_INET *BestSourceAddress)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Ip6");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    IP6_BEST_ROUTE Query;
    NTSTATUS Status;
    HANDLE Ip6;

    RtlZeroMemory(&Query, sizeof(Query));
    RtlCopyMemory(Query.Destination, &DestinationAddress->Ipv6.sin6_addr, sizeof(Query.Destination));
    Query.ScopeId = DestinationAddress->Ipv6.sin6_scope_id;
    Query.InterfaceIndex = InterfaceIndex;
    if (SourceAddress != NULL && SourceAddress->si_family == AF_INET6)
        RtlCopyMemory(Query.Source, &SourceAddress->Ipv6.sin6_addr, sizeof(Query.Source));

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&Ip6, GENERIC_READ | SYNCHRONIZE, &Attributes, &Io, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwDeviceIoControlFile(Ip6, NULL, NULL, NULL, &Io, IOCTL_IP6_GET_BEST_ROUTE,
                                   &Query, sizeof(Query), &Query, sizeof(Query));
    ZwClose(Ip6);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeIpForwardEntry(BestRoute);
    BestRoute->InterfaceIndex = Query.InterfaceIndex;
    BestRoute->InterfaceLuid.Info.NetLuidIndex = Query.InterfaceIndex;
    BestRoute->DestinationPrefix.Prefix.si_family = AF_INET6;
    RtlCopyMemory(&BestRoute->DestinationPrefix.Prefix.Ipv6.sin6_addr, Query.Prefix, sizeof(Query.Prefix));
    BestRoute->DestinationPrefix.PrefixLength = (UINT8)Query.PrefixLength;
    BestRoute->NextHop.si_family = AF_INET6;
    RtlCopyMemory(&BestRoute->NextHop.Ipv6.sin6_addr, Query.NextHop, sizeof(Query.NextHop));
    BestRoute->Metric = Query.Metric;
    BestRoute->Protocol = (NL_ROUTE_PROTOCOL)Query.Protocol;
    BestRoute->Origin = (NL_ROUTE_ORIGIN)Query.Origin;
    BestRoute->Loopback = FALSE;
    BestRoute->AutoconfigureAddress = FALSE;
    BestRoute->Publish = FALSE;
    BestRoute->Immortal = FALSE;

    RtlZeroMemory(BestSourceAddress, sizeof(*BestSourceAddress));
    BestSourceAddress->Ipv6.sin6_family = AF_INET6;
    RtlCopyMemory(&BestSourceAddress->Ipv6.sin6_addr, Query.Source, sizeof(Query.Source));
    if (IN6_IS_ADDR_LINKLOCAL(&BestSourceAddress->Ipv6.sin6_addr))
        BestSourceAddress->Ipv6.sin6_scope_id = Query.InterfaceIndex;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
GetBestRoute2(
    _In_opt_ PNET_LUID InterfaceLuid,
    _In_ NET_IFINDEX InterfaceIndex,
    _In_opt_ CONST SOCKADDR_INET *SourceAddress,
    _In_ CONST SOCKADDR_INET *DestinationAddress,
    _In_ ULONG AddressSortOptions,
    _Out_ PMIB_IPFORWARD_ROW2 BestRoute,
    _Out_ SOCKADDR_INET *BestSourceAddress)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Tcp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    HANDLE Tcp;
    TDIEntityID *Entities;
    PNETIO_TDI_ROUTE Routes;
    IPAddrEntry *Addresses;
    IPAddrEntry Address;
    IP_BEST_SOURCE Query;
    NETIO_TDI_ROUTE Best;
    ULONG Destination, Returned, EntityCount, RouteCount, AddressCount, i, j, k, Prefix, BestPrefix = 0;
    ULONG BestAddress = 0, BestIndex = 0;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(AddressSortOptions);

    if (DestinationAddress == NULL || BestRoute == NULL || BestSourceAddress == NULL)
        return STATUS_INVALID_PARAMETER;
    if ((DestinationAddress->si_family != AF_INET && DestinationAddress->si_family != AF_INET6) ||
        (SourceAddress != NULL && SourceAddress->si_family != AF_UNSPEC &&
         SourceAddress->si_family != DestinationAddress->si_family))
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (InterfaceLuid != NULL && InterfaceIndex == 0)
        InterfaceIndex = (NET_IFINDEX)InterfaceLuid->Info.NetLuidIndex;
    if (DestinationAddress->si_family == AF_INET6)
        return NetioGetBestRoute6(InterfaceIndex, SourceAddress, DestinationAddress, BestRoute, BestSourceAddress);

    Destination = DestinationAddress->Ipv4.sin_addr.s_addr;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&Tcp, GENERIC_READ | SYNCHRONIZE, &Attributes, &Io, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    if (InterfaceIndex == 0 &&
        (SourceAddress == NULL || SourceAddress->si_family != AF_INET || SourceAddress->Ipv4.sin_addr.s_addr == 0))
    {
        RtlZeroMemory(&Query, sizeof(Query));
        Query.Destination = Destination;
        if (NT_SUCCESS(ZwDeviceIoControlFile(Tcp, NULL, NULL, NULL, &Io, IOCTL_IP_GET_BEST_SOURCE,
                                             &Query, sizeof(Query), &Query, sizeof(Query))))
        {
            InterfaceIndex = Query.InterfaceIndex;
        }
    }

    Entities = ExAllocatePoolWithTag(PagedPool, NETIO_MAX_ENTITIES * sizeof(TDIEntityID), NETIO_IPHLP_TAG);
    Routes = ExAllocatePoolWithTag(PagedPool, NETIO_MAX_ROUTES * sizeof(NETIO_TDI_ROUTE), NETIO_IPHLP_TAG);
    Addresses = ExAllocatePoolWithTag(PagedPool, NETIO_MAX_ADDRESSES * sizeof(IPAddrEntry), NETIO_IPHLP_TAG);
    if (Entities == NULL || Routes == NULL || Addresses == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    Status = NetioTcpQuery(Tcp, GENERIC_ENTITY, 0, INFO_CLASS_GENERIC, ENTITY_LIST_ID,
                           Entities, NETIO_MAX_ENTITIES * sizeof(TDIEntityID), &Returned);
    if (!NT_SUCCESS(Status))
        goto Done;
    EntityCount = Returned / sizeof(TDIEntityID);

    for (i = 0; i < EntityCount; i++)
    {
        if (Entities[i].tei_entity != CL_NL_ENTITY)
            continue;

        if (!NT_SUCCESS(NetioTcpQuery(Tcp, CL_NL_ENTITY, Entities[i].tei_instance, INFO_CLASS_PROTOCOL,
                                      IP_MIB_ADDRTABLE_ENTRY_ID, Addresses,
                                      NETIO_MAX_ADDRESSES * sizeof(IPAddrEntry), &Returned)) ||
            Returned > NETIO_MAX_ADDRESSES * sizeof(IPAddrEntry))
        {
            continue;
        }
        AddressCount = Returned / sizeof(IPAddrEntry);

        for (k = 0; k < AddressCount; k++)
        {
            if (Addresses[k].iae_addr == 0)
                continue;
            if (SourceAddress != NULL && SourceAddress->si_family == AF_INET &&
                SourceAddress->Ipv4.sin_addr.s_addr != 0 &&
                SourceAddress->Ipv4.sin_addr.s_addr != Addresses[k].iae_addr)
            {
                continue;
            }
            break;
        }
        if (k == AddressCount)
            continue;
        Address = Addresses[k];
        if (InterfaceIndex != 0 && Address.iae_index != InterfaceIndex)
            continue;

        if (!NT_SUCCESS(NetioTcpQuery(Tcp, CL_NL_ENTITY, Entities[i].tei_instance, INFO_CLASS_PROTOCOL,
                                      IP_MIB_ARPTABLE_ENTRY_ID, Routes,
                                      NETIO_MAX_ROUTES * sizeof(NETIO_TDI_ROUTE), &Returned)) ||
            Returned > NETIO_MAX_ROUTES * sizeof(NETIO_TDI_ROUTE))
        {
            continue;
        }
        RouteCount = Returned / sizeof(NETIO_TDI_ROUTE);

        for (j = 0; j < RouteCount; j++)
        {
            if ((Destination & Routes[j].Mask) != (Routes[j].Dest & Routes[j].Mask))
                continue;
            Prefix = NetioPrefixLength(Routes[j].Mask);
            if (Found && (Prefix < BestPrefix || (Prefix == BestPrefix && Routes[j].Metric1 >= Best.Metric1)))
                continue;
            Best = Routes[j];
            BestPrefix = Prefix;
            BestAddress = Address.iae_addr;
            BestIndex = Address.iae_index;
            Found = TRUE;
        }
    }

    if (!Found)
    {
        Status = STATUS_NOT_FOUND;
        goto Done;
    }

    InitializeIpForwardEntry(BestRoute);
    BestRoute->InterfaceIndex = BestIndex;
    BestRoute->InterfaceLuid.Info.NetLuidIndex = BestIndex;
    BestRoute->DestinationPrefix.Prefix.si_family = AF_INET;
    BestRoute->DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = Best.Dest & Best.Mask;
    BestRoute->DestinationPrefix.PrefixLength = (UINT8)BestPrefix;
    BestRoute->NextHop.si_family = AF_INET;
    BestRoute->NextHop.Ipv4.sin_addr.s_addr = Best.NextHop == BestAddress ? 0 : Best.NextHop;
    BestRoute->Metric = Best.Metric1;
    BestRoute->Protocol = MIB_IPPROTO_NETMGMT;
    BestRoute->Loopback = (Best.Dest & 0xFF) == 127;
    BestRoute->AutoconfigureAddress = FALSE;
    BestRoute->Publish = FALSE;
    BestRoute->Immortal = FALSE;

    if (SourceAddress == NULL || SourceAddress->si_family != AF_INET || SourceAddress->Ipv4.sin_addr.s_addr == 0)
    {
        RtlZeroMemory(&Query, sizeof(Query));
        Query.Destination = Destination;
        Query.InterfaceIndex = BestIndex;
        if (NT_SUCCESS(ZwDeviceIoControlFile(Tcp, NULL, NULL, NULL, &Io, IOCTL_IP_GET_BEST_SOURCE,
                                             &Query, sizeof(Query), &Query, sizeof(Query))) &&
            Query.Source != 0)
        {
            BestAddress = Query.Source;
        }
    }

    RtlZeroMemory(BestSourceAddress, sizeof(*BestSourceAddress));
    BestSourceAddress->si_family = AF_INET;
    BestSourceAddress->Ipv4.sin_addr.s_addr = BestAddress;
    Status = STATUS_SUCCESS;

Done:
    if (Addresses)
        ExFreePoolWithTag(Addresses, NETIO_IPHLP_TAG);
    if (Routes)
        ExFreePoolWithTag(Routes, NETIO_IPHLP_TAG);
    if (Entities)
        ExFreePoolWithTag(Entities, NETIO_IPHLP_TAG);
    ZwClose(Tcp);
    return Status;
}

NTSTATUS
NTAPI
GetIpForwardTable2(
    _In_ ADDRESS_FAMILY Family,
    _Outptr_ PMIB_IPFORWARD_TABLE2 *Table)
{
    UNREFERENCED_PARAMETER(Family);

    if (Table == NULL)
        return STATUS_INVALID_PARAMETER;
    *Table = NULL;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
CreateIpForwardEntry2(
    _In_ CONST MIB_IPFORWARD_ROW2 *Row)
{
    if (Row == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
DeleteIpForwardEntry2(
    _In_ CONST MIB_IPFORWARD_ROW2 *Row)
{
    if (Row == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
ConvertInterfaceLuidToGuid(
    _In_ CONST NET_LUID *InterfaceLuid,
    _Out_ GUID *InterfaceGuid)
{
    if ((InterfaceLuid == NULL) || (InterfaceGuid == NULL))
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(InterfaceGuid, sizeof(*InterfaceGuid));
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NotifyIpInterfaceChange(
    _In_ ADDRESS_FAMILY Family,
    _In_ PIPINTERFACE_CHANGE_CALLBACK Callback,
    _In_opt_ PVOID CallerContext,
    _In_ BOOLEAN InitialNotification,
    _Inout_ HANDLE *NotificationHandle)
{
    UNREFERENCED_PARAMETER(Family);
    UNREFERENCED_PARAMETER(CallerContext);
    UNREFERENCED_PARAMETER(InitialNotification);

    if ((Callback == NULL) || (NotificationHandle == NULL))
        return STATUS_INVALID_PARAMETER;
    *NotificationHandle = NULL;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NotifyUnicastIpAddressChange(
    _In_ ADDRESS_FAMILY Family,
    _In_ PUNICAST_IPADDRESS_CHANGE_CALLBACK Callback,
    _In_opt_ PVOID CallerContext,
    _In_ BOOLEAN InitialNotification,
    _Inout_ HANDLE *NotificationHandle)
{
    UNREFERENCED_PARAMETER(Family);
    UNREFERENCED_PARAMETER(CallerContext);
    UNREFERENCED_PARAMETER(InitialNotification);

    if ((Callback == NULL) || (NotificationHandle == NULL))
        return STATUS_INVALID_PARAMETER;
    *NotificationHandle = NULL;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
CancelMibChangeNotify2(
    _In_ HANDLE NotificationHandle)
{
    if (NotificationHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_INVALID_HANDLE;
}

NTSTATUS
NTAPI
SetInterfaceDnsSettings(
    _In_ GUID Interface,
    _In_ const DNS_INTERFACE_SETTINGS *Settings)
{
    UNREFERENCED_PARAMETER(Interface);

    if (Settings == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}
