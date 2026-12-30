/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private crash-dump storage-provider interface
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

/*
 * A dump provider polls its own miniport with interrupts disabled, one
 * microsecond per iteration. This bounds a single request at ~5 seconds.
 */
#define ROS_DUMP_POLL_ITERATIONS 5000000

#define ROS_STORAGE_DUMP_INTERFACE_VERSION 1
#define IOCTL_REACTOS_STORAGE_GET_DUMP_INTERFACE CTL_CODE(FILE_DEVICE_MASS_STORAGE, 0x900, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define ROS_USB_DUMP_INTERFACE_VERSION 4
#define IOCTL_INTERNAL_REACTOS_USB_GET_DUMP_INTERFACE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x900, METHOD_NEITHER, FILE_ANY_ACCESS)

typedef NTSTATUS(NTAPI *PROS_STORAGE_DUMP_PREPARE)(_In_ PVOID Context);

typedef NTSTATUS(NTAPI *PROS_STORAGE_DUMP_WRITE)(_In_ PVOID Context, _In_ ULONG64 DiskByteOffset, _In_ PHYSICAL_ADDRESS Buffer, _In_ ULONG Length);

typedef NTSTATUS(NTAPI *PROS_STORAGE_DUMP_FLUSH)(_In_ PVOID Context);

typedef struct _ROS_STORAGE_DUMP_INTERFACE
{
    ULONG Version;
    ULONG Size;
    PVOID Context;
    /* In/out: caller supplies and provider confirms the logical sector size. */
    ULONG BytesPerSector;
    ULONG MaximumTransferLength;
    PROS_STORAGE_DUMP_PREPARE Prepare;
    PROS_STORAGE_DUMP_WRITE WriteRoutine;
    PROS_STORAGE_DUMP_FLUSH Flush;
} ROS_STORAGE_DUMP_INTERFACE, *PROS_STORAGE_DUMP_INTERFACE;

/* StorPort asks a virtual miniport for its crash-time path with this adapter control, only when the miniport lists it. */
#define ROS_ADAPTER_CONTROL_DUMP_INTERFACE 0x80

typedef struct _ROS_ADAPTER_CONTROL_DUMP
{
    ULONG Size;
    UCHAR PathId;
    UCHAR TargetId;
    UCHAR Lun;
    UCHAR Reserved;
    NTSTATUS Status;
    PROS_STORAGE_DUMP_INTERFACE Interface;
} ROS_ADAPTER_CONTROL_DUMP, *PROS_ADAPTER_CONTROL_DUMP;

typedef NTSTATUS(NTAPI *PROS_USB_DUMP_PREPARE)(_In_ PVOID Context);

typedef NTSTATUS(NTAPI *PROS_USB_DUMP_TRANSFER)(_In_ PVOID Context, _In_ BOOLEAN DirectionIn, _In_reads_bytes_(Length) PVOID Buffer, _In_ ULONG Length);

typedef NTSTATUS(NTAPI *PROS_USB_DUMP_TRANSFER_PHYSICAL)(_In_ PVOID Context, _In_ PHYSICAL_ADDRESS Buffer, _In_ ULONG Length);

typedef NTSTATUS(NTAPI *PROS_USB_DUMP_START_STATUS_READ)(_In_ PVOID Context, _In_ ULONG Length);

typedef NTSTATUS(NTAPI *PROS_USB_DUMP_FINISH_STATUS_READ)(_In_ PVOID Context, _Out_writes_bytes_(Length) PVOID Buffer, _In_ ULONG Length, _Out_ PULONG ReturnedLength);

/*
 * This interface is private to USBSTOR, LNTUAS, USBHUB, and USBPORT. USBHUB supplies
 * DeviceHandle while forwarding the request to the root host-controller
 * stack. USBPORT replaces the request fields with the crash-safe callbacks.
 * A caller with a DataOutPipe speaks USB Attached SCSI: BulkOutPipe carries
 * its commands, BulkInPipe their status, and TransferPhysical the data. A
 * status that arrives before the data was taken ends TransferPhysical with
 * STATUS_CANCELLED.
 */
typedef struct _ROS_USB_DUMP_INTERFACE
{
    ULONG Version;
    ULONG Size;
    PVOID DeviceHandle;
    PVOID BulkInPipe;
    PVOID BulkOutPipe;
    UCHAR InterfaceNumber;
    UCHAR BulkInEndpointAddress;
    UCHAR BulkOutEndpointAddress;
    UCHAR DataOutEndpointAddress;
    PVOID DataOutPipe;
    PVOID Context;
    PROS_USB_DUMP_PREPARE Prepare;
    PROS_USB_DUMP_TRANSFER Transfer;
    PROS_USB_DUMP_TRANSFER_PHYSICAL TransferPhysical;
    PROS_USB_DUMP_START_STATUS_READ StartStatusRead;
    PROS_USB_DUMP_FINISH_STATUS_READ FinishStatusRead;
    ULONG MaximumTransferLength;
} ROS_USB_DUMP_INTERFACE, *PROS_USB_DUMP_INTERFACE;

#define ROS_USB_KEYBOARD_INTERFACE_VERSION 1
#define IOCTL_INTERNAL_REACTOS_USB_GET_KEYBOARD_INTERFACE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x901, METHOD_NEITHER, FILE_ANY_ACCESS)
#define ROS_USB_KEYBOARD_CALLBACK_NAME L"\\Callback\\DebuggerKeyboard"
#define ROS_USB_KEYBOARD_BOOT_REPORT_SIZE 8
#define ROS_USB_KEYBOARD_POLL_WHILE_RUNNING 0x01

typedef NTSTATUS(NTAPI *PROS_USB_KEYBOARD_PREPARE)(_In_ PVOID Context);

typedef NTSTATUS(NTAPI *PROS_USB_KEYBOARD_POLL)(_In_ PVOID Context, _Out_writes_bytes_(Length) PUCHAR Report, _In_ ULONG Length, _Out_ PULONG ReturnedLength);

typedef VOID(NTAPI *PROS_USB_KEYBOARD_RELEASE)(_In_ PVOID Context);

typedef struct _ROS_USB_KEYBOARD_INTERFACE
{
    ULONG Version;
    ULONG Size;
    PVOID DeviceHandle;
    PVOID InterruptInPipe;
    UCHAR InterfaceNumber;
    UCHAR Flags;
    UCHAR Reserved[2];
    PVOID Context;
    PROS_USB_KEYBOARD_PREPARE Prepare;
    PROS_USB_KEYBOARD_POLL Poll;
    PROS_USB_KEYBOARD_RELEASE Release;
} ROS_USB_KEYBOARD_INTERFACE, *PROS_USB_KEYBOARD_INTERFACE;
