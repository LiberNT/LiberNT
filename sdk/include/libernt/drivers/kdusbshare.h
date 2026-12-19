/*
 * PROJECT:     LiberNT USB Network Kernel Debugger Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     xHCI controller shared between the USB network debugger and the OS driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define KD_USB_SHARE_SIGNATURE      'SBUK'
#define KD_USB_SHARE_MAX_SLOTS      4
#define KD_USB_SHARE_VALUE          L"Share"
#define KD_USB_SHARE_KEY_PATH       L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\usbxhci\\Debug"

typedef struct _KD_USB_SHARE
{
    ULONG Signature;
    ULONG Size;
    ULONG Port;
    ULONG Interrupter;
    ULONG Phone;
    ULONG SlotCount;
    UCHAR Slots[KD_USB_SHARE_MAX_SLOTS];
    ULONG64 DeviceContexts[KD_USB_SHARE_MAX_SLOTS];
    ULONG64 ContextAddresses[KD_USB_SHARE_MAX_SLOTS];
    ULONG Endpoints[KD_USB_SHARE_MAX_SLOTS];
    ULONG64 Dcbaa;
    ULONG64 ScratchpadArray;
    ULONG64 Registers;
} KD_USB_SHARE, *PKD_USB_SHARE;

/* The OS driver offers the debugger a port through this callback object, which exists only while the debugger wants one */
#define KD_USB_OFFER_CALLBACK       L"\\Callback\\KdUsbOffer"
#define KD_USB_OFFER_SIGNATURE      'OBUK'
#define KD_USB_ADOPT_PORT           1

/* Control carries the type, slot and endpoint bits of the command TRB; called at PASSIVE_LEVEL */
typedef NTSTATUS
(NTAPI *PKD_USB_COMMAND)(
    _In_ PVOID Host,
    _In_ ULONG64 Pointer,
    _In_ ULONG Control,
    _Out_ PUCHAR Slot);

typedef enum _KD_USB_REQUEST
{
    KdUsbAskWanted,
    KdUsbOfferPort,
    KdUsbPortLost
} KD_USB_REQUEST;

typedef struct _KD_USB_OFFER
{
    ULONG Signature;
    ULONG Size;
    KD_USB_REQUEST Request;
    ULONG Port;
    ULONG64 Registers;
    PULONG64 Dcbaa;
    PVOID Host;
    PKD_USB_COMMAND Command;
    BOOLEAN Accepted;
    KD_USB_SHARE Share;
} KD_USB_OFFER, *PKD_USB_OFFER;

typedef struct _KD_USB_ADOPT
{
    struct _KDNET_SHARED_DATA *KdNet;
    PKD_USB_OFFER Offer;
} KD_USB_ADOPT, *PKD_USB_ADOPT;

FORCEINLINE
NTSTATUS
KdUsbShareRead(
    _Out_ PKD_USB_SHARE Share)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(KD_USB_SHARE_KEY_PATH);
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(KD_USB_SHARE_VALUE);
    ULONG Buffer[(FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(KD_USB_SHARE) + sizeof(ULONG) - 1) /
                 sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    OBJECT_ATTRIBUTES ObjectAttributes;
    ULONG Length;
    HANDLE Key;
    NTSTATUS Status;

    RtlZeroMemory(Share, sizeof(*Share));
    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, sizeof(Buffer), &Length);
    ZwClose(Key);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Value->Type != REG_BINARY || Value->DataLength != sizeof(KD_USB_SHARE))
        return STATUS_OBJECT_TYPE_MISMATCH;
    RtlCopyMemory(Share, Value->Data, sizeof(*Share));
    if (Share->Signature != KD_USB_SHARE_SIGNATURE || Share->Size != sizeof(*Share) ||
        Share->SlotCount > KD_USB_SHARE_MAX_SLOTS)
    {
        return STATUS_REVISION_MISMATCH;
    }
    return STATUS_SUCCESS;
}
