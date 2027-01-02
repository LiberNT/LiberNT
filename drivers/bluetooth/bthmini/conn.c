/*
 * PROJECT:     LiberNT Bluetooth stack
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACL connections, Secure Simple Pairing and link keys
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "bthmini.h"
#include <wdmsec.h>
#include <devguid.h>

#define NDEBUG
#include <debug.h>

static const WCHAR BthServicesKey[] = L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services";

typedef struct _BTHMINI_AUTH_CONTEXT
{
    PBTHMINI_DEVICE Dev;
} BTHMINI_AUTH_CONTEXT, *PBTHMINI_AUTH_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(BTHMINI_AUTH_CONTEXT, BthAuthGetContext)

NTSTATUS
BthCreateKey(
    _In_opt_ HANDLE Parent,
    _In_ PCWSTR Name,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&Attributes, &String, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, Parent, NULL);
    return ZwCreateKey(Key, KEY_ALL_ACCESS, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
}

NTSTATUS
BthOpenParameters(
    _In_ PCWSTR Subkey,
    _In_opt_ PCWSTR Leaf,
    _Out_ PHANDLE Key)
{
    PCWSTR Path[] = { BthServicesKey, L"BTHPORT", L"Parameters", Subkey, Leaf };
    HANDLE Current = NULL, Next;
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    *Key = NULL;
    for (Index = 0; Index < RTL_NUMBER_OF(Path) && Path[Index]; Index++)
    {
        Status = BthCreateKey(Current, Path[Index], &Next);
        if (Current)
            ZwClose(Current);
        if (!NT_SUCCESS(Status))
            return Status;
        Current = Next;
    }
    *Key = Current;
    return Status;
}

VOID
BthFormatAddress(
    _In_ BTH_ADDR Address,
    _Out_writes_(13) PWCHAR Buffer)
{
    RtlStringCchPrintfW(Buffer, 13, L"%012I64x", Address & 0xFFFFFFFFFFFFULL);
}

static
BOOLEAN
BthParseAddress(
    _In_reads_(Length) PCWCH Name,
    _In_ ULONG Length,
    _Out_ BTH_ADDR *Address)
{
    ULONG Index;

    *Address = 0;
    if (Length != 12)
        return FALSE;
    for (Index = 0; Index < 12; Index++)
    {
        WCHAR Char = Name[Index];
        ULONG Digit;

        if (Char >= L'0' && Char <= L'9')
            Digit = Char - L'0';
        else if (Char >= L'a' && Char <= L'f')
            Digit = Char - L'a' + 10;
        else if (Char >= L'A' && Char <= L'F')
            Digit = Char - L'A' + 10;
        else
            return FALSE;
        *Address = (*Address << 4) | Digit;
    }
    return TRUE;
}

VOID
BthConnSaveDevice(
    _In_ PBTHMINI_REMOTE Remote)
{
    UNICODE_STRING ValueName;
    WCHAR Device[13];
    HANDLE Key;
    ULONG Cod = Remote->ClassOfDevice;

    BthFormatAddress(Remote->Address, Device);
    if (NT_SUCCESS(BthOpenParameters(L"Devices", Device, &Key)))
    {
        RtlInitUnicodeString(&ValueName, L"Name");
        ZwSetValueKey(Key, &ValueName, 0, REG_BINARY, Remote->Name, (ULONG)strlen(Remote->Name) + 1);
        if (Remote->Flags & BDIF_COD)
        {
            RtlInitUnicodeString(&ValueName, L"COD");
            ZwSetValueKey(Key, &ValueName, 0, REG_DWORD, &Cod, sizeof(Cod));
        }
        ZwClose(Key);
    }
}

static
NTSTATUS
BthConnSaveKey(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ PBTHMINI_REMOTE Remote)
{
    UNICODE_STRING ValueName;
    WCHAR Radio[13], Device[13];
    HANDLE Key;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    BthFormatAddress(Dev->Address, Radio);
    BthFormatAddress(Remote->Address, Device);
    Status = BthOpenParameters(L"Keys", Radio, &Key);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&ValueName, Device);
    Status = ZwSetValueKey(Key, &ValueName, 0, REG_BINARY, Remote->LinkKey, sizeof(Remote->LinkKey));
    ZwClose(Key);
    if (NT_SUCCESS(Status))
        BthConnSaveDevice(Remote);
    return Status;
}

static
VOID
BthConnDeleteDevice(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ PBTHMINI_REMOTE Remote)
{
    UNICODE_STRING ValueName;
    WCHAR Radio[13], Device[13];
    HANDLE Key;

    BthFormatAddress(Dev->Address, Radio);
    BthFormatAddress(Remote->Address, Device);
    if (NT_SUCCESS(BthOpenParameters(L"Keys", Radio, &Key)))
    {
        RtlInitUnicodeString(&ValueName, Device);
        ZwDeleteValueKey(Key, &ValueName);
        ZwClose(Key);
    }
    if (NT_SUCCESS(BthOpenParameters(L"Devices", Device, &Key)))
    {
        ZwDeleteKey(Key);
        ZwClose(Key);
    }
}

VOID
BthConnLoadDevice(
    _Inout_ PBTHMINI_REMOTE Remote)
{
    UCHAR DataBuffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + BTH_MAX_NAME_SIZE];
    PKEY_VALUE_PARTIAL_INFORMATION Data = (PKEY_VALUE_PARTIAL_INFORMATION)DataBuffer;
    UNICODE_STRING ValueName;
    WCHAR Device[13];
    HANDLE DeviceKey;
    ULONG Size;

    BthFormatAddress(Remote->Address, Device);
    if (!NT_SUCCESS(BthOpenParameters(L"Devices", Device, &DeviceKey)))
        return;
    RtlInitUnicodeString(&ValueName, L"Name");
    if (NT_SUCCESS(ZwQueryValueKey(DeviceKey, &ValueName, KeyValuePartialInformation, Data, sizeof(DataBuffer), &Size)) &&
        Data->Type == REG_BINARY && Data->DataLength)
    {
        RtlZeroMemory(Remote->Name, sizeof(Remote->Name));
        RtlCopyMemory(Remote->Name, Data->Data, min(Data->DataLength, sizeof(Remote->Name) - 1));
        if (Remote->Name[0])
            Remote->Flags |= BDIF_NAME;
    }
    RtlInitUnicodeString(&ValueName, L"COD");
    if (NT_SUCCESS(ZwQueryValueKey(DeviceKey, &ValueName, KeyValuePartialInformation, Data, sizeof(DataBuffer), &Size)) &&
        Data->Type == REG_DWORD && Data->DataLength == sizeof(ULONG))
    {
        Remote->ClassOfDevice = *(PULONG)Data->Data;
        Remote->Flags |= BDIF_COD;
    }
    ZwClose(DeviceKey);
}

VOID
BthConnLoadPaired(
    _In_ PBTHMINI_DEVICE Dev)
{
    UCHAR Buffer[sizeof(KEY_VALUE_FULL_INFORMATION) + 64 * sizeof(WCHAR) + 16];
    PKEY_VALUE_FULL_INFORMATION Value = (PKEY_VALUE_FULL_INFORMATION)Buffer;
    WCHAR Radio[13];
    HANDLE Key;
    ULONG Index, Size;

    BthFormatAddress(Dev->Address, Radio);
    if (!NT_SUCCESS(BthOpenParameters(L"Keys", Radio, &Key)))
        return;

    for (Index = 0; NT_SUCCESS(ZwEnumerateValueKey(Key, Index, KeyValueFullInformation, Value, sizeof(Buffer), &Size)); Index++)
    {
        PBTHMINI_REMOTE Remote;
        BTH_ADDR Address;

        if (Value->Type != REG_BINARY || Value->DataLength != 16 ||
            !BthParseAddress(Value->Name, Value->NameLength / sizeof(WCHAR), &Address))
            continue;
        Remote = BthRadioGetRemote(Dev, Address);
        if (!Remote)
            break;
        RtlCopyMemory(Remote->LinkKey, (PUCHAR)Value + Value->DataOffset, sizeof(Remote->LinkKey));
        Remote->HasLinkKey = TRUE;
        Remote->Flags |= BDIF_PAIRED | BDIF_PERSONAL;
        BthTdiRemoteKeyed(Dev, Address, TRUE);

        BthConnLoadDevice(Remote);
    }
    ZwClose(Key);
}

VOID
BthConnCompletePairing(
    _In_ PBTHMINI_REMOTE Remote,
    _In_ WDFREQUEST Request,
    _In_ NTSTATUS Status)
{
    PBTH_DEVICE_INFO Info;

    ASSERT(Request != NULL);
    ASSERT(Status != STATUS_PENDING);
    if (NT_SUCCESS(Status) && NT_SUCCESS(WdfRequestRetrieveOutputBuffer(Request, sizeof(*Info), (PVOID *)&Info, NULL)))
    {
        ASSERT(Remote->Flags & (BDIF_PAIRED | BDIF_LE_PAIRED));
        BthRadioFillInfo(Remote, Info);
        WdfRequestCompleteWithInformation(Request, Status, sizeof(*Info));
    }
    else
        WdfRequestComplete(Request, Status);
}

static
VOID
BthConnFinishAuthentication(
    _In_ PBTHMINI_REMOTE Remote,
    _In_ NTSTATUS Status)
{
    WDFREQUEST Request = Remote->AuthRequest;

    if (Remote->PendingLinkKey)
    {
        ASSERT(Remote->Pairing);
        ASSERT(!Remote->HasLinkKey);
        Remote->PendingLinkKey = FALSE;
        RtlSecureZeroMemory(Remote->LinkKey, sizeof(Remote->LinkKey));
    }
    Remote->Pairing = FALSE;
    Remote->AuthRequest = NULL;
    if (Request)
    {
        if (!NT_SUCCESS(Status))
            DPRINT1("BTHMINI: pairing with %012I64x failed 0x%08lx\n", Remote->Address, Status);
        BthConnCompletePairing(Remote, Request, Status);
    }
}

VOID
BthConnFinishConnect(
    _In_ PBTHMINI_REMOTE Remote,
    _In_ NTSTATUS Status)
{
    WDFREQUEST Request = Remote->ConnectRequest;

    ASSERT(Status != STATUS_PENDING);
    Remote->ConnectRequest = NULL;
    if (Request)
        WdfRequestComplete(Request, Status);
}

static
VOID
BthConnFinishPrompt(
    _In_ PBTHMINI_REMOTE Remote,
    _In_ BOOLEAN Authenticated)
{
    WDFREQUEST Request = Remote->PromptResponse;
    PBTHMINI_AUTH_RESPONSE Response;

    Remote->Prompting = FALSE;
    Remote->PromptResponse = NULL;
    if (!Request)
        return;
    if (NT_SUCCESS(WdfRequestRetrieveOutputBuffer(Request, sizeof(*Response), (PVOID *)&Response, NULL)))
    {
        Response->Authenticated = Authenticated;
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(*Response));
    }
    else
    {
        WdfRequestComplete(Request, STATUS_INVALID_BUFFER_SIZE);
    }
}

BOOLEAN
BthConnPrompt(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ PBTHMINI_REMOTE Remote,
    _In_ ULONG Method,
    _In_ ULONG NumericValue)
{
    union
    {
        TARGET_DEVICE_CUSTOM_NOTIFICATION Notification;
        UCHAR Buffer[FIELD_OFFSET(TARGET_DEVICE_CUSTOM_NOTIFICATION, CustomDataBuffer) + sizeof(BTHMINI_AUTH_REQUEST)];
    } Event;
    BTHMINI_AUTH_REQUEST Request;
    NTSTATUS Status;

    if (!Dev->AuthForwarding || !Dev->AuthPdo)
        return FALSE;
    RtlZeroMemory(&Event, sizeof(Event));
    Event.Notification.Version = 1;
    Event.Notification.Size = sizeof(Event.Buffer);
    Event.Notification.Event = GUID_WINEBTH_AUTHENTICATION_REQUEST;
    Event.Notification.NameBufferOffset = -1;
    BthRadioFillInfo(Remote, &Request.DeviceInfo);
    Request.Method = Method;
    Request.NumericValue = NumericValue;
    RtlCopyMemory(Event.Notification.CustomDataBuffer, &Request, sizeof(Request));
    Status = IoReportTargetDeviceChangeAsynchronous(WdfDeviceWdmGetDeviceObject(Dev->AuthPdo), &Event.Notification, NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("BTHMINI: authentication request for %012I64x not reported 0x%08lx\n", Remote->Address, Status);
        return FALSE;
    }
    return TRUE;
}

static
NTSTATUS
BthConnStatus(
    _In_ UCHAR HciStatus)
{
    switch (HciStatus)
    {
        case 0x00:
            return STATUS_SUCCESS;
        case 0x04:
        case 0x08:
        case 0x22:
            return STATUS_IO_TIMEOUT;
        case 0x05:
        case 0x06:
        case 0x18:
            return STATUS_ACCESS_DENIED;
        default:
            return STATUS_UNSUCCESSFUL;
    }
}

static
NTSTATUS
BthConnAuthenticate(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ PBTHMINI_REMOTE Remote)
{
    UCHAR Parameters[2];

    Parameters[0] = (UCHAR)Remote->Handle;
    Parameters[1] = (UCHAR)(Remote->Handle >> 8);
    return BthHciQueueCommand(Dev, HCI_AUTHENTICATION_REQUESTED, Parameters, sizeof(Parameters));
}

static
NTSTATUS
BthConnConnect(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ PBTHMINI_REMOTE Remote)
{
    UCHAR Parameters[13];
    NTSTATUS Status;
    BOOLEAN Seen = (Remote->Flags & BDIF_VISIBLE) != 0;

    if (Dev->Inquiring)
    {
        Dev->Inquiring = FALSE;
        BthHciCommand(Dev, HCI_INQUIRY_CANCEL, NULL, 0, NULL, 0);
    }
    BthWriteAddress(Parameters, Remote->Address);
    Parameters[6] = 0x18;
    Parameters[7] = 0xCC;
    Parameters[8] = Seen ? Remote->PageScanRepetitionMode : 0x02;
    Parameters[9] = 0;
    Parameters[10] = Seen ? (UCHAR)Remote->ClockOffset : 0;
    Parameters[11] = Seen ? (UCHAR)((Remote->ClockOffset >> 8) | 0x80) : 0;
    Parameters[12] = 0x01;
    Status = BthHciQueueCommand(Dev, HCI_CREATE_CONNECTION, Parameters, sizeof(Parameters));
    Remote->Connecting = NT_SUCCESS(Status);
    return Status;
}

NTSTATUS
BthConnEnsureLink(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ PBTHMINI_REMOTE Remote,
    _In_ BOOLEAN Secure)
{
    if (!(Remote->Flags & BDIF_CONNECTED))
    {
        if (Remote->Connecting)
            return STATUS_PENDING;
        return NT_SUCCESS(BthConnConnect(Dev, Remote)) ? STATUS_PENDING : STATUS_UNSUCCESSFUL;
    }
    if (!Secure || Remote->Encrypted)
        return STATUS_SUCCESS;
    if (!Remote->HasLinkKey)
        return STATUS_ACCESS_DENIED;
    if (!Remote->Securing && !Remote->Pairing)
    {
        Remote->Securing = TRUE;
        if (!NT_SUCCESS(BthConnAuthenticate(Dev, Remote)))
        {
            Remote->Securing = FALSE;
            return STATUS_UNSUCCESSFUL;
        }
    }
    return STATUS_PENDING;
}

NTSTATUS
BthConnStartAuthentication(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ WDFREQUEST Request)
{
    PBTHMINI_REMOTE Remote;
    BTH_ADDR *Parameter;
    NTSTATUS Status;

    Status = WdfRequestRetrieveInputBuffer(Request, sizeof(*Parameter), (PVOID *)&Parameter, NULL);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_BUFFER_SIZE;
    Remote = BthRadioGetRemote(Dev, RtlUlonglongByteSwap(*Parameter) >> 16);
    if (!Remote)
        return STATUS_INSUFFICIENT_RESOURCES;
    Remote->Held = FALSE;
    if ((Remote->Flags & (BDIF_LE | BDIF_BR)) == BDIF_LE)
    {
        if (Remote->Flags & BDIF_LE_PAIRED)
            return STATUS_NO_MORE_ENTRIES;
        return BthSmpPair(Dev, Remote, Request);
    }
    if (Remote->Flags & BDIF_PAIRED)
        return STATUS_NO_MORE_ENTRIES;
    if (Remote->AuthRequest || (Remote->PairingAborted && (Remote->Flags & BDIF_CONNECTED)))
        return STATUS_DEVICE_BUSY;

    Remote->Pairing = TRUE;
    Remote->AuthRequest = Request;
    Remote->AuthDeadline = KeQueryInterruptTime() / 10000 + BTHMINI_PAIRING_TIMEOUT_MS;
    if (Remote->Flags & BDIF_CONNECTED)
        Status = BthConnAuthenticate(Dev, Remote);
    else if (!Remote->Connecting)
        Status = BthConnConnect(Dev, Remote);
    if (!NT_SUCCESS(Status))
    {
        Remote->Pairing = FALSE;
        Remote->AuthRequest = NULL;
        return Status;
    }
    DPRINT("BTHMINI: pairing with %012I64x\n", Remote->Address);
    return STATUS_PENDING;
}

NTSTATUS
BthConnRemoveDevice(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ WDFREQUEST Request)
{
    PBTHMINI_REMOTE Remote;
    BTH_ADDR *Address;
    ULONG Previous;
    NTSTATUS Status;

    Status = WdfRequestRetrieveInputBuffer(Request, sizeof(*Address), (PVOID *)&Address, NULL);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_BUFFER_SIZE;
    Remote = BthRadioFindRemote(Dev, *Address & 0xFFFFFFFFFFFFULL);
    if (!Remote || !(Remote->Flags & (BDIF_PAIRED | BDIF_LE_PAIRED)))
        return STATUS_NOT_FOUND;

    if (Remote->Flags & BDIF_CONNECTED)
    {
        UCHAR Parameters[3];

        Parameters[0] = (UCHAR)Remote->Handle;
        Parameters[1] = (UCHAR)(Remote->Handle >> 8);
        Parameters[2] = HCI_REMOTE_USER_TERMINATED;
        BthHciQueueCommand(Dev, HCI_DISCONNECT, Parameters, sizeof(Parameters));
    }
    BthConnFinishConnect(Remote, STATUS_CANCELLED);
    Remote->Held = FALSE;
    Previous = Remote->Flags;
    if (Remote->Flags & BDIF_LE_PAIRED)
    {
        BthLeDisconnect(Dev, Remote);
        BthGattRemoveDevice(Dev, Remote);
        BthSmpDeleteKeys(Dev, Remote);
    }
    BthConnDeleteDevice(Dev, Remote);
    BthEnumRemoveDevice(Dev, Remote->Address);
    Remote->HasLinkKey = FALSE;
    BthTdiRemoteKeyed(Dev, Remote->Address, FALSE);
    RtlZeroMemory(Remote->LinkKey, sizeof(Remote->LinkKey));
    Remote->Flags &= ~(BDIF_PAIRED | BDIF_PERSONAL | BDIF_SSP_PAIRED | BDIF_SSP_MITM_PROTECTED);
    BthRadioReportInRange(Dev, Remote, Previous);
    return STATUS_SUCCESS;
}

static
NTSTATUS
BthConnConnectPaired(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ PBTHMINI_REMOTE Remote,
    _In_ WDFREQUEST Request)
{
    NTSTATUS Status;

    if (Remote->ConnectRequest)
        return STATUS_DEVICE_BUSY;
    Remote->Held = FALSE;
    if (Remote->Flags & BDIF_LE_PAIRED)
        BthLeBondsChanged(Dev);
    if (Remote->Flags & BDIF_PAIRED)
    {
        Status = BthConnEnsureLink(Dev, Remote, FALSE);
        if (NT_SUCCESS(Status))
            BthBrbUserConnect(Dev, Remote->Address);
    }
    else
    {
        Status = BthLeConnect(Dev, Remote);
    }
    if (Status == STATUS_PENDING)
        Remote->ConnectRequest = Request;
    return Status;
}

static
VOID
BthConnHold(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ PBTHMINI_REMOTE Remote)
{
    BthConnFinishConnect(Remote, STATUS_CANCELLED);
    Remote->Held = TRUE;
    if (Remote->Flags & BDIF_CONNECTED)
    {
        UCHAR Parameters[] = { (UCHAR)Remote->Handle, (UCHAR)(Remote->Handle >> 8), HCI_REMOTE_USER_TERMINATED };

        BthHciQueueCommand(Dev, HCI_DISCONNECT, Parameters, sizeof(Parameters));
    }
    if (Remote->Flags & BDIF_LE_PAIRED)
    {
        BthLeDisconnect(Dev, Remote);
        BthLeBondsChanged(Dev);
    }
}

NTSTATUS
BthConnSetConnection(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ WDFREQUEST Request)
{
    PBTHMINI_CONNECTION Connection;
    PBTHMINI_REMOTE Remote;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = WdfRequestRetrieveInputBuffer(Request, sizeof(*Connection), (PVOID *)&Connection, NULL);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_BUFFER_SIZE;
    Remote = BthRadioFindRemote(Dev, Connection->Address);
    if (!Remote || !(Remote->Flags & (BDIF_PAIRED | BDIF_LE_PAIRED)))
        return STATUS_NOT_FOUND;
    if (Connection->Connect)
        return BthConnConnectPaired(Dev, Remote, Request);
    BthConnHold(Dev, Remote);
    return STATUS_SUCCESS;
}

VOID
BthConnCommandFailed(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ USHORT Opcode)
{
    PLIST_ENTRY Entry;

    if (Opcode != HCI_CREATE_CONNECTION && Opcode != HCI_AUTHENTICATION_REQUESTED)
        return;
    for (Entry = Dev->Remotes.Flink; Entry != &Dev->Remotes; Entry = Entry->Flink)
    {
        PBTHMINI_REMOTE Remote = CONTAINING_RECORD(Entry, BTHMINI_REMOTE, Link);

        if (Opcode == HCI_CREATE_CONNECTION && Remote->Connecting)
        {
            Remote->Connecting = FALSE;
            BthConnFinishConnect(Remote, STATUS_UNSUCCESSFUL);
            BthConnFinishAuthentication(Remote, STATUS_UNSUCCESSFUL);
            BthL2capLinkChanged(Dev, Remote, STATUS_UNSUCCESSFUL);
            return;
        }
        if (Opcode == HCI_AUTHENTICATION_REQUESTED && (Remote->Pairing || Remote->Securing))
        {
            Remote->Securing = FALSE;
            BthConnFinishAuthentication(Remote, STATUS_UNSUCCESSFUL);
            BthL2capLinkChanged(Dev, Remote, STATUS_ACCESS_DENIED);
            return;
        }
    }
}

VOID
BthConnTick(
    _In_ PBTHMINI_DEVICE Dev)
{
    ULONGLONG Now = KeQueryInterruptTime() / 10000;
    PLIST_ENTRY Entry;

    for (Entry = Dev->Remotes.Flink; Entry != &Dev->Remotes; Entry = Entry->Flink)
    {
        PBTHMINI_REMOTE Remote = CONTAINING_RECORD(Entry, BTHMINI_REMOTE, Link);

        BOOLEAN Cancelled = Remote->AuthRequest && WdfRequestIsCanceled(Remote->AuthRequest);

        if (Remote->ConnectRequest && WdfRequestIsCanceled(Remote->ConnectRequest))
            BthConnFinishConnect(Remote, STATUS_CANCELLED);
        if (Remote->AuthRequest && (Cancelled || Now >= Remote->AuthDeadline))
        {
            if (Remote->Flags & BDIF_CONNECTED)
            {
                UCHAR Disconnect[] = { (UCHAR)Remote->Handle, (UCHAR)(Remote->Handle >> 8), HCI_REMOTE_USER_TERMINATED };

                BthHciQueueCommand(Dev, HCI_DISCONNECT, Disconnect, sizeof(Disconnect));
            }
            Remote->PairingAborted = TRUE;
            BthConnFinishPrompt(Remote, FALSE);
            BthConnFinishAuthentication(Remote, Cancelled ? STATUS_CANCELLED : STATUS_IO_TIMEOUT);
        }
        if ((Remote->Prompting || Remote->PromptResponse) && Now >= Remote->PromptDeadline)
        {
            if (Remote->Prompting && !Remote->PromptResponse)
            {
                UCHAR Address[6];

                BthWriteAddress(Address, Remote->Address);
                BthHciQueueCommand(Dev, HCI_USER_CONFIRMATION_NEG_REPLY, Address, sizeof(Address));
            }
            BthConnFinishPrompt(Remote, FALSE);
        }
    }
}

VOID
BthConnCancelAll(
    _In_ PBTHMINI_DEVICE Dev)
{
    PLIST_ENTRY Entry;

    for (Entry = Dev->Remotes.Flink; Entry != &Dev->Remotes; Entry = Entry->Flink)
    {
        BthConnFinishConnect(CONTAINING_RECORD(Entry, BTHMINI_REMOTE, Link), STATUS_CANCELLED);
        BthConnFinishAuthentication(CONTAINING_RECORD(Entry, BTHMINI_REMOTE, Link), STATUS_CANCELLED);
        BthConnFinishPrompt(CONTAINING_RECORD(Entry, BTHMINI_REMOTE, Link), FALSE);
    }
}

NTSTATUS
BthConnSendAuthResponse(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ WDFREQUEST Request,
    _Out_ PULONG_PTR Information)
{
    PBTHMINI_AUTH_RESPONSE Response, Output;
    PBTHMINI_REMOTE Remote;
    UCHAR Address[6];
    NTSTATUS Status;

    Status = WdfRequestRetrieveInputBuffer(Request, sizeof(*Response), (PVOID *)&Response, NULL);
    if (NT_SUCCESS(Status))
        Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(*Output), (PVOID *)&Output, NULL);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_BUFFER_SIZE;
    Remote = BthRadioFindRemote(Dev, RtlUlonglongByteSwap(Response->Address) >> 16);
    if (Remote && Remote->Smp)
        return BthSmpAuthResponse(Dev, Remote, Request, Response, Information);
    if (!Remote || !(Remote->Flags & BDIF_CONNECTED))
        return STATUS_DEVICE_NOT_CONNECTED;
    if (!Remote->Prompting || Remote->PromptResponse || Response->Method != Remote->PromptMethod)
        return STATUS_DEVICE_NOT_READY;

    BthWriteAddress(Address, Remote->Address);
    if (Response->Negative)
    {
        BthHciQueueCommand(Dev, HCI_USER_CONFIRMATION_NEG_REPLY, Address, sizeof(Address));
        Remote->Prompting = FALSE;
        Output->Authenticated = FALSE;
        *Information = sizeof(*Output);
        return STATUS_SUCCESS;
    }
    Status = BthHciQueueCommand(Dev, HCI_USER_CONFIRMATION_REPLY, Address, sizeof(Address));
    if (!NT_SUCCESS(Status))
        return Status;
    Remote->PromptResponse = Request;
    Remote->PromptDeadline = KeQueryInterruptTime() / 10000 + BTHMINI_PROMPT_TIMEOUT_MS;
    return STATUS_PENDING;
}

static
VOID
BthConnReplyAddress(
    _In_ PBTHMINI_DEVICE Dev,
    _In_ USHORT Opcode,
    _In_reads_(6) const UCHAR *Address,
    _In_opt_ UCHAR Extra)
{
    UCHAR Parameters[7];

    RtlCopyMemory(Parameters, Address, 6);
    Parameters[6] = Extra;
    BthHciQueueCommand(Dev, Opcode, Parameters, Opcode == HCI_IO_CAPABILITY_NEG_REPLY ? 7 : 6);
}

static
NTSTATUS
BthConnPublishKey(PBTHMINI_DEVICE Dev, PBTHMINI_REMOTE Remote)
{
    ULONG Previous = Remote->Flags;
    NTSTATUS Status = BthConnSaveKey(Dev, Remote);

    if (!NT_SUCCESS(Status))
        return Status;
    Remote->PendingLinkKey = FALSE;
    Remote->HasLinkKey = TRUE;
    BthTdiRemoteKeyed(Dev, Remote->Address, TRUE);
    Remote->Flags |= BDIF_PAIRED | BDIF_PERSONAL;
    if (Remote->LinkKeyType >= 0x04)
        Remote->Flags |= BDIF_SSP_PAIRED;
    if (Remote->LinkKeyType == 0x05 || Remote->LinkKeyType == 0x08)
        Remote->Flags |= BDIF_SSP_MITM_PROTECTED;
    BthRadioReportInRange(Dev, Remote, Previous);
    DPRINT("BTHMINI: paired with %012I64x, key type %u\n", Remote->Address, Remote->LinkKeyType);
    if (!(Previous & BDIF_PAIRED))
        BthEnumDiscover(Dev, Remote);
    return STATUS_SUCCESS;
}

BOOLEAN
BthConnEvent(
    _In_ PBTHMINI_DEVICE Dev,
    _In_reads_bytes_(Length) const UCHAR *Event,
    _In_ ULONG Length)
{
    const UCHAR *Parameters = Event + 2;
    ULONG ParameterLength = Length - 2;
    PBTHMINI_REMOTE Remote;
    BOOLEAN Outgoing;
    ULONG Previous;

    switch (Event[0])
    {
        case HCI_EV_CONNECTION_REQUEST:
            if (ParameterLength >= 10)
            {
                UCHAR Reply[7];

                RtlCopyMemory(Reply, Parameters, 6);
                if (Parameters[9] == 0x01 && (Dev->ScanEnable & HCI_SCAN_PAGE))
                {
                    Remote = BthRadioGetRemote(Dev, BthReadAddress(Parameters));
                    if (Remote)
                    {
                        Remote->ClassOfDevice = Parameters[6] | (Parameters[7] << 8) | (Parameters[8] << 16);
                        Remote->Flags |= BDIF_COD;
                    }
                    Reply[6] = 0x01;
                    BthHciQueueCommand(Dev, HCI_ACCEPT_CONNECTION_REQUEST, Reply, 7);
                }
                else
                {
                    Reply[6] = 0x0D;
                    BthHciQueueCommand(Dev, HCI_REJECT_CONNECTION_REQUEST, Reply, 7);
                }
            }
            return TRUE;

        case HCI_EV_CONNECTION_COMPLETE:
            if (ParameterLength < 11 || Parameters[9] != 0x01)
                return TRUE;
            Remote = BthRadioGetRemote(Dev, BthReadAddress(Parameters + 3));
            if (!Remote)
                return TRUE;
            Outgoing = Remote->Connecting;
            Remote->Connecting = FALSE;
            if (Parameters[0])
            {
                DPRINT1("BTHMINI: connection to %012I64x failed, HCI status 0x%02x\n", Remote->Address, Parameters[0]);
                BthConnFinishConnect(Remote, BthConnStatus(Parameters[0]));
                BthConnFinishAuthentication(Remote, BthConnStatus(Parameters[0]));
                BthL2capLinkChanged(Dev, Remote, BthConnStatus(Parameters[0]));
                return TRUE;
            }
            Previous = Remote->Flags;
            Remote->Handle = (USHORT)((Parameters[1] | (Parameters[2] << 8)) & 0x0FFF);
            Remote->PairingAborted = FALSE;
            Remote->Encrypted = Parameters[10] != 0;
            Remote->Flags |= BDIF_CONNECTED;
            BthRadioReportInRange(Dev, Remote, Previous);
            DPRINT("BTHMINI: connected to %012I64x, handle 0x%03x\n", Remote->Address, Remote->Handle);
            if (Remote->Held && Outgoing)
                BthConnHold(Dev, Remote);
            else
                Remote->Held = FALSE;
            BthConnFinishConnect(Remote, STATUS_SUCCESS);
            BthHciQueueCommand(Dev, HCI_READ_REMOTE_FEATURES, Parameters + 1, 2);
            BthHciQueueCommand(Dev, HCI_READ_REMOTE_VERSION, Parameters + 1, 2);
            if (!Dev->Inquiring)
                BthRadioRequestName(Dev, Remote);
            if (Remote->Pairing && !NT_SUCCESS(BthConnAuthenticate(Dev, Remote)))
                BthConnFinishAuthentication(Remote, STATUS_UNSUCCESSFUL);
            BthL2capLinkChanged(Dev, Remote, STATUS_SUCCESS);
            return TRUE;

        case HCI_EV_DISCONNECTION_COMPLETE:
            if (ParameterLength < 4 || Parameters[0])
                return TRUE;
            Remote = BthRadioFindHandle(Dev, (USHORT)((Parameters[1] | (Parameters[2] << 8)) & 0x0FFF));
            if (!Remote)
                return TRUE;
            Previous = Remote->Flags;
            Remote->Flags &= ~BDIF_CONNECTED;
            Remote->Encrypted = FALSE;
            Remote->Securing = FALSE;
            BthRadioReportInRange(Dev, Remote, Previous);
            BthL2capLinkChanged(Dev, Remote, STATUS_REMOTE_DISCONNECT);
            BthConnFinishPrompt(Remote, FALSE);
            DPRINT("BTHMINI: disconnected from %012I64x, reason 0x%02x\n", Remote->Address, Parameters[3]);
            if (Remote->Pairing)
                BthConnFinishAuthentication(Remote, BthConnStatus(Parameters[3]));
            return TRUE;

        case HCI_EV_REMOTE_FEATURES_COMPLETE:
            if (ParameterLength < 11 || Parameters[0])
                return TRUE;
            Remote = BthRadioFindHandle(Dev, (USHORT)((Parameters[1] | (Parameters[2] << 8)) & 0x0FFF));
            if (!Remote)
                return TRUE;
            Remote->RemoteLmpFeatures = 0;
            for (Previous = 0; Previous < 8; Previous++)
                Remote->RemoteLmpFeatures |= (ULONGLONG)Parameters[3 + Previous] << (Previous * 8);
            Remote->HasRemoteFeatures = TRUE;
            return TRUE;

        case HCI_EV_REMOTE_VERSION_COMPLETE:
            if (ParameterLength < 8 || Parameters[0])
                return TRUE;
            Remote = BthRadioFindHandle(Dev, (USHORT)((Parameters[1] | (Parameters[2] << 8)) & 0x0FFF));
            if (!Remote)
                return TRUE;
            Remote->RemoteLmpVersion = Parameters[3];
            Remote->RemoteManufacturer = (USHORT)(Parameters[4] | (Parameters[5] << 8));
            Remote->RemoteLmpSubversion = (USHORT)(Parameters[6] | (Parameters[7] << 8));
            Remote->HasRemoteVersion = TRUE;
            return TRUE;

        case HCI_EV_AUTHENTICATION_COMPLETE:
            if (ParameterLength < 3)
                return TRUE;
            Remote = BthRadioFindHandle(Dev, (USHORT)((Parameters[1] | (Parameters[2] << 8)) & 0x0FFF));
            if (!Remote)
                return TRUE;
            if (!Parameters[0] && !Remote->Encrypted)
            {
                UCHAR Encrypt[3];

                Encrypt[0] = (UCHAR)Remote->Handle;
                Encrypt[1] = (UCHAR)(Remote->Handle >> 8);
                Encrypt[2] = 0x01;
                BthHciQueueCommand(Dev, HCI_SET_CONNECTION_ENCRYPTION, Encrypt, sizeof(Encrypt));
            }
            if (Remote->Pairing)
            {
                NTSTATUS Status = BthConnStatus(Parameters[0]);

                if (NT_SUCCESS(Status))
                    Status = Remote->PendingLinkKey ? BthConnPublishKey(Dev, Remote) : STATUS_ACCESS_DENIED;
                BthConnFinishAuthentication(Remote, Status);
                if (NT_SUCCESS(Status))
                    BthComDevicePaired(Dev, Remote);
            }
            if (Parameters[0])
            {
                Remote->Securing = FALSE;
                BthL2capLinkChanged(Dev, Remote, STATUS_ACCESS_DENIED);
            }
            return TRUE;

        case HCI_EV_ENCRYPTION_CHANGE:
            if (ParameterLength >= 4)
            {
                Remote = BthRadioFindHandle(Dev, (USHORT)((Parameters[1] | (Parameters[2] << 8)) & 0x0FFF));
                if (Remote)
                {
                    Remote->Encrypted = !Parameters[0] && Parameters[3] != 0;
                    Remote->Securing = FALSE;
                    BthL2capLinkChanged(Dev, Remote, Remote->Encrypted ? STATUS_SUCCESS : STATUS_ACCESS_DENIED);
                }
            }
            return TRUE;

        case HCI_EV_ENCRYPTION_KEY_REFRESH:
            return TRUE;

        case HCI_EV_PIN_CODE_REQUEST:
            if (ParameterLength >= 6)
                BthConnReplyAddress(Dev, HCI_PIN_CODE_REQUEST_NEG_REPLY, Parameters, 0);
            return TRUE;

        case HCI_EV_LINK_KEY_REQUEST:
            if (ParameterLength < 6)
                return TRUE;
            Remote = BthRadioFindRemote(Dev, BthReadAddress(Parameters));
            if (Remote && Remote->HasLinkKey && !Remote->Pairing)
            {
                UCHAR Reply[22];

                RtlCopyMemory(Reply, Parameters, 6);
                RtlCopyMemory(Reply + 6, Remote->LinkKey, sizeof(Remote->LinkKey));
                BthHciQueueCommand(Dev, HCI_LINK_KEY_REQUEST_REPLY, Reply, sizeof(Reply));
            }
            else
            {
                BthConnReplyAddress(Dev, HCI_LINK_KEY_REQUEST_NEG_REPLY, Parameters, 0);
            }
            return TRUE;

        case HCI_EV_LINK_KEY_NOTIFICATION:
            if (ParameterLength < 23)
                return TRUE;
            Remote = BthRadioGetRemote(Dev, BthReadAddress(Parameters));
            if (!Remote || Remote->PairingAborted)
                return TRUE;
            RtlCopyMemory(Remote->LinkKey, Parameters + 6, sizeof(Remote->LinkKey));
            Remote->LinkKeyType = Parameters[22];
            if (Remote->Pairing)
            {
                ASSERT(!Remote->HasLinkKey);
                Remote->PendingLinkKey = TRUE;
            }
            else if (!NT_SUCCESS(BthConnPublishKey(Dev, Remote)))
            {
                DPRINT1("BTHMINI: could not store link key\n");
            }
            return TRUE;

        case HCI_EV_IO_CAPABILITY_REQUEST:
            if (ParameterLength < 6)
                return TRUE;
            Remote = Dev->AuthForwarding ? BthRadioGetRemote(Dev, BthReadAddress(Parameters))
                                         : BthRadioFindRemote(Dev, BthReadAddress(Parameters));
            if (Remote && (Remote->Pairing || Dev->AuthForwarding))
            {
                UCHAR Reply[9];

                RtlCopyMemory(Reply, Parameters, 6);
                Reply[6] = HCI_IO_DISPLAY_YES_NO;
                Reply[7] = 0x00;
                Reply[8] = Remote->Pairing ? HCI_AUTH_MITM_DEDICATED_BONDING : (UCHAR)(Remote->RemoteAuthentication | 0x01);
                BthHciQueueCommand(Dev, HCI_IO_CAPABILITY_REPLY, Reply, sizeof(Reply));
            }
            else
            {
                BthConnReplyAddress(Dev, HCI_IO_CAPABILITY_NEG_REPLY, Parameters, HCI_PAIRING_NOT_ALLOWED);
            }
            return TRUE;

        case HCI_EV_IO_CAPABILITY_RESPONSE:
            if (ParameterLength >= 9)
            {
                Remote = BthRadioFindRemote(Dev, BthReadAddress(Parameters));
                if (Remote)
                {
                    Remote->RemoteIoCapability = Parameters[6];
                    Remote->RemoteAuthentication = Parameters[8];
                }
            }
            return TRUE;

        case HCI_EV_USER_CONFIRMATION:
            if (ParameterLength < 10)
                return TRUE;
            Remote = BthRadioFindRemote(Dev, BthReadAddress(Parameters));
            if (Remote && Remote->Pairing && Remote->RemoteIoCapability == HCI_IO_NO_INPUT_NO_OUTPUT)
            {
                BthConnReplyAddress(Dev, HCI_USER_CONFIRMATION_REPLY, Parameters, 0);
            }
            else if (Remote && !Remote->Prompting &&
                     BthConnPrompt(Dev, Remote, BTHMINI_AUTH_NUMERIC_COMPARISON,
                                   Parameters[6] | (Parameters[7] << 8) | (Parameters[8] << 16) | ((ULONG)Parameters[9] << 24)))
            {
                Remote->Prompting = TRUE;
                Remote->PromptMethod = BTHMINI_AUTH_NUMERIC_COMPARISON;
                Remote->PromptDeadline = KeQueryInterruptTime() / 10000 + BTHMINI_PROMPT_TIMEOUT_MS;
            }
            else
            {
                BthConnReplyAddress(Dev, HCI_USER_CONFIRMATION_NEG_REPLY, Parameters, 0);
            }
            return TRUE;

        case HCI_EV_USER_PASSKEY_NOTIFICATION:
            if (ParameterLength < 10)
                return TRUE;
            Remote = BthRadioFindRemote(Dev, BthReadAddress(Parameters));
            if (Remote)
                BthConnPrompt(Dev, Remote, BTHMINI_AUTH_PASSKEY_NOTIFICATION,
                              Parameters[6] | (Parameters[7] << 8) | (Parameters[8] << 16) | ((ULONG)Parameters[9] << 24));
            return TRUE;

        case HCI_EV_USER_PASSKEY_REQUEST:
            if (ParameterLength >= 6)
                BthConnReplyAddress(Dev, HCI_USER_PASSKEY_NEG_REPLY, Parameters, 0);
            return TRUE;

        case HCI_EV_SIMPLE_PAIRING_COMPLETE:
            if (ParameterLength < 7)
                return TRUE;
            Remote = BthRadioFindRemote(Dev, BthReadAddress(Parameters + 1));
            if (!Remote)
                return TRUE;
            BthConnFinishPrompt(Remote, Parameters[0] == 0);
            if (Parameters[0] && Remote->Pairing)
                BthConnFinishAuthentication(Remote, BthConnStatus(Parameters[0]));
            return TRUE;

        default:
            return FALSE;
    }
}

static
VOID
NTAPI
BthAuthEvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode)
{
    PBTHMINI_DEVICE Dev = BthAuthGetContext(WdfIoQueueGetDevice(Queue))->Dev;

    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    if (IoControlCode != IOCTL_WINEBTH_AUTH_REGISTER)
    {
        WdfRequestComplete(Request, STATUS_NOT_SUPPORTED);
        return;
    }
    Dev->AuthForwarding = TRUE;
    WdfRequestComplete(Request, STATUS_SUCCESS);
}

NTSTATUS
BthAuthCreatePdo(
    _In_ PBTHMINI_DEVICE Dev)
{
    DECLARE_CONST_UNICODE_STRING(Name, BTHMINI_AUTH_DEVICE_NAME);
    DECLARE_CONST_UNICODE_STRING(Link, BTHMINI_AUTH_LINK_NAME);
    DECLARE_CONST_UNICODE_STRING(DeviceId, L"BTH\\WINEBTHAUTH");
    DECLARE_CONST_UNICODE_STRING(InstanceId, L"0");
    DECLARE_CONST_UNICODE_STRING(Description, L"Bluetooth pairing requests");
    WDF_DEVICE_PNP_CAPABILITIES Capabilities;
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_IO_QUEUE_CONFIG QueueConfig;
    PWDFDEVICE_INIT Init;
    WDFDEVICE Child;
    NTSTATUS Status;

    Init = WdfPdoInitAllocate(Dev->Device);
    if (!Init)
        return STATUS_INSUFFICIENT_RESOURCES;
    WdfDeviceInitSetDeviceType(Init, FILE_DEVICE_BLUETOOTH);
    Status = WdfDeviceInitAssignName(Init, &Name);
    if (NT_SUCCESS(Status))
        Status = WdfDeviceInitAssignSDDLString(Init, &SDDL_DEVOBJ_SYS_ALL_ADM_RWX_WORLD_RW_RES_R);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAssignRawDevice(Init, &GUID_DEVCLASS_BLUETOOTH);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAssignDeviceID(Init, &DeviceId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddHardwareID(Init, &DeviceId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAssignInstanceID(Init, &InstanceId);
    if (NT_SUCCESS(Status))
        Status = WdfPdoInitAddDeviceText(Init, &Description, &Description, 0x409);
    if (!NT_SUCCESS(Status))
    {
        WdfDeviceInitFree(Init);
        return Status;
    }
    WdfPdoInitSetDefaultLocale(Init, 0x409);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, BTHMINI_AUTH_CONTEXT);
    Status = WdfDeviceCreate(&Init, &Attributes, &Child);
    if (!NT_SUCCESS(Status))
    {
        WdfDeviceInitFree(Init);
        return Status;
    }
    BthAuthGetContext(Child)->Dev = Dev;

    WDF_DEVICE_PNP_CAPABILITIES_INIT(&Capabilities);
    Capabilities.NoDisplayInUI = WdfTrue;
    WdfDeviceSetPnpCapabilities(Child, &Capabilities);

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&QueueConfig, WdfIoQueueDispatchParallel);
    QueueConfig.EvtIoDeviceControl = BthAuthEvtIoDeviceControl;
    QueueConfig.PowerManaged = WdfFalse;
    Status = WdfIoQueueCreate(Child, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (NT_SUCCESS(Status))
        Status = WdfDeviceCreateSymbolicLink(Child, &Link);
    if (NT_SUCCESS(Status))
        Status = WdfFdoAddStaticChild(Dev->Device, Child);
    if (!NT_SUCCESS(Status))
    {
        WdfObjectDelete(Child);
        return Status;
    }
    Dev->AuthPdo = Child;
    return STATUS_SUCCESS;
}
