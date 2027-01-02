/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Graphics kernel hand-over of win32k, kernel-mode part
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define IOCTL_TEST_HANDOVER 1
#define IOCTL_DXGK_WIN32K_HANDOVER CTL_CODE(FILE_DEVICE_VIDEO, 0x815, METHOD_NEITHER, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define HANDOVER_SIZE 0x328
#define HANDOVER_VERSION 0x30
#define HANDOVER_CALLOUTS 98

typedef struct _TEST_HANDOVER
{
    USHORT Size;
    USHORT Version;
    ULONG Reserved;
    PVOID Win32kImage;
    ULONG_PTR Reserved2;
    PVOID Callouts[HANDOVER_CALLOUTS];
} TEST_HANDOVER, *PTEST_HANDOVER;

C_ASSERT(FIELD_OFFSET(TEST_HANDOVER, Callouts) == 0x18 || sizeof(PVOID) != 8);
C_ASSERT(sizeof(TEST_HANDOVER) == HANDOVER_SIZE || sizeof(PVOID) != 8);

NTSYSAPI
PVOID
NTAPI
RtlPcToFileHeader(
    _In_ PVOID PcValue,
    _Out_ PVOID *BaseOfImage);

typedef struct _HANDOVER_CASE
{
    PCSTR Name;
    USHORT Size;
    USHORT Version;
    ULONG Reserved;
    ULONG InLength;
    ULONG OutLength;
    BOOLEAN Internal;
    BOOLEAN KernelImage;
    NTSTATUS Expected;
} HANDOVER_CASE;

static const HANDOVER_CASE HandOverCases[] =
{
    { "version 0x2f", HANDOVER_SIZE, 0x2F, 0, HANDOVER_SIZE, HANDOVER_SIZE, TRUE, FALSE, STATUS_INVALID_PARAMETER },
    { "version 0x31", HANDOVER_SIZE, 0x31, 0, HANDOVER_SIZE, HANDOVER_SIZE, TRUE, FALSE, STATUS_INVALID_PARAMETER },
    { "size 0x327", 0x327, HANDOVER_VERSION, 0, HANDOVER_SIZE, HANDOVER_SIZE, TRUE, FALSE, STATUS_INVALID_PARAMETER },
    { "size 0x330", 0x330, HANDOVER_VERSION, 0, 0x330, 0x330, TRUE, FALSE, STATUS_INVALID_PARAMETER },
    { "two ULONG header", HANDOVER_SIZE, 0, HANDOVER_VERSION, HANDOVER_SIZE, HANDOVER_SIZE, TRUE, FALSE, STATUS_INVALID_PARAMETER },
    { "reserved 1", HANDOVER_SIZE, HANDOVER_VERSION, 1, HANDOVER_SIZE, HANDOVER_SIZE, TRUE, FALSE, STATUS_SUCCESS },
    { "length 0x320", HANDOVER_SIZE, HANDOVER_VERSION, 0, 0x320, 0x320, TRUE, FALSE, STATUS_INVALID_BUFFER_SIZE },
    { "length 0x330", HANDOVER_SIZE, HANDOVER_VERSION, 0, 0x330, 0x330, TRUE, FALSE, STATUS_SUCCESS },
    { "version 0x2f, length 0x320", HANDOVER_SIZE, 0x2F, 0, 0x320, 0x320, TRUE, FALSE, STATUS_INVALID_BUFFER_SIZE },
    { "input 0x320", HANDOVER_SIZE, HANDOVER_VERSION, 0, 0x320, HANDOVER_SIZE, TRUE, FALSE, STATUS_INVALID_BUFFER_SIZE },
    { "output 0x320", HANDOVER_SIZE, HANDOVER_VERSION, 0, HANDOVER_SIZE, 0x320, TRUE, FALSE, STATUS_INVALID_BUFFER_SIZE },
    { "not internal", HANDOVER_SIZE, HANDOVER_VERSION, 0, HANDOVER_SIZE, HANDOVER_SIZE, FALSE, FALSE, STATUS_INVALID_DEVICE_REQUEST },
    { "not internal, version 0x2f", HANDOVER_SIZE, 0x2F, 0, HANDOVER_SIZE, HANDOVER_SIZE, FALSE, FALSE, STATUS_INVALID_DEVICE_REQUEST },
    { "not internal, length 0x320", HANDOVER_SIZE, HANDOVER_VERSION, 0, 0x320, 0x320, FALSE, FALSE, STATUS_INVALID_DEVICE_REQUEST },
    { "image without the names", HANDOVER_SIZE, HANDOVER_VERSION, 0, HANDOVER_SIZE, HANDOVER_SIZE, TRUE, TRUE, STATUS_SUCCESS },
};

static KMT_MESSAGE_HANDLER TestMessageHandler;
static PDRIVER_OBJECT TestDriverObject;

ULONG_PTR
NTAPI
DxgkHandOverTestExport(VOID)
{
    return 0;
}

static
NTSTATUS
SendHandOver(
    _In_ PDEVICE_OBJECT Device,
    _Inout_ PVOID Buffer,
    _In_ ULONG InLength,
    _In_ ULONG OutLength,
    _In_ BOOLEAN Internal,
    _Out_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    *Information = MAXULONG_PTR;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_DXGK_WIN32K_HANDOVER, Device, Buffer, InLength, Buffer, OutLength,
                                        Internal, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    *Information = IoStatus.Information;
    return Status;
}

static
VOID
TestHandOverAccepted(
    _In_ PDEVICE_OBJECT Device)
{
    PTEST_HANDOVER HandOver;
    ULONG_PTR Information;
    PVOID DxgkrnlImage;
    PVOID Image;
    ULONG Index;
    ULONG Outside;
    NTSTATUS Status;

    HandOver = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*HandOver), 'tHxD');
    ok(HandOver != NULL, "no memory for the hand-over\n");
    if (HandOver == NULL)
        return;
    HandOver->Size = HANDOVER_SIZE;
    HandOver->Version = HANDOVER_VERSION;
    HandOver->Win32kImage = TestDriverObject->DriverStart;

    Status = SendHandOver(Device, HandOver, sizeof(*HandOver), sizeof(*HandOver), TRUE, &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok_eq_ulongptr(Information, (ULONG_PTR)HANDOVER_SIZE);
    ok_eq_uint(HandOver->Size, HANDOVER_SIZE);
    ok_eq_uint(HandOver->Version, HANDOVER_VERSION);
    ok_eq_ulong(HandOver->Reserved, 0UL);
    ok_eq_pointer(HandOver->Win32kImage, TestDriverObject->DriverStart);
    ok_eq_ulongptr(HandOver->Reserved2, (ULONG_PTR)0);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(HandOver, 'tHxD');
        return;
    }

    DxgkrnlImage = Device->DriverObject->DriverStart;
    Outside = 0;
    for (Index = 0; Index < HANDOVER_CALLOUTS; Index++)
    {
        Image = NULL;
#ifdef _WIN64
        if (HandOver->Callouts[Index] != NULL)
            RtlPcToFileHeader(HandOver->Callouts[Index], &Image);
#endif
        if (Image != DxgkrnlImage)
        {
            trace("callout %lu = %p, image %p\n", Index, HandOver->Callouts[Index], Image);
            Outside++;
        }
    }
    ok_eq_ulong(Outside, 0UL);
    ok_eq_pointer(HandOver->Callouts[0], HandOver->Callouts[1]);
    ExFreePoolWithTag(HandOver, 'tHxD');
}

static
VOID
TestHandOverCases(
    _In_ PDEVICE_OBJECT Device)
{
    PTEST_HANDOVER HandOver;
    ULONG_PTR Information;
    PVOID NtImage;
    ULONG Index;
    ULONG Slot;
    ULONG Written;
    NTSTATUS Status;

    NtImage = NULL;
#ifdef _WIN64
    RtlPcToFileHeader((PVOID)IofCallDriver, &NtImage);
#endif
    ok(NtImage != NULL, "no image for IofCallDriver\n");

    HandOver = ExAllocatePoolZero(NonPagedPoolNx, 0x330, 'tHxD');
    ok(HandOver != NULL, "no memory for the hand-over\n");
    if (HandOver == NULL)
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(HandOverCases); Index++)
    {
        RtlZeroMemory(HandOver, 0x330);
        HandOver->Size = HandOverCases[Index].Size;
        HandOver->Version = HandOverCases[Index].Version;
        HandOver->Reserved = HandOverCases[Index].Reserved;
        HandOver->Win32kImage = HandOverCases[Index].KernelImage ? NtImage : TestDriverObject->DriverStart;
        Status = SendHandOver(Device, HandOver, HandOverCases[Index].InLength, HandOverCases[Index].OutLength,
                              HandOverCases[Index].Internal, &Information);
        Written = 0;
        for (Slot = 0; Slot < HANDOVER_CALLOUTS; Slot++)
        {
            if (HandOver->Callouts[Slot] != NULL)
                Written++;
        }
        trace("%s: 0x%08lx, header 0x%x/0x%x, %lu callouts written\n", HandOverCases[Index].Name, Status,
              HandOver->Size, HandOver->Version, Written);
        if (HandOverCases[Index].Expected == -1)
            continue;
        ok(Status == HandOverCases[Index].Expected, "%s: 0x%08lx, expected 0x%08lx\n", HandOverCases[Index].Name, Status,
           HandOverCases[Index].Expected);
        ok_eq_uint(HandOver->Size, HandOverCases[Index].Size);
        ok_eq_uint(HandOver->Version, HandOverCases[Index].Version);
        if (NT_SUCCESS(Status))
        {
            ok_eq_ulongptr(Information, (ULONG_PTR)HANDOVER_SIZE);
            ok(Written == HANDOVER_CALLOUTS, "%s: %lu callouts written\n", HandOverCases[Index].Name, Written);
        }
        else
        {
            ok(Written == 0, "%s: %lu callouts written\n", HandOverCases[Index].Name, Written);
        }
    }
    ExFreePoolWithTag(HandOver, 'tHxD');
}

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_opt_ PVOID Buffer,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\DxgKrnl");
    PDEVICE_OBJECT Device;
    PFILE_OBJECT File;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    if (ControlCode != IOCTL_TEST_HANDOVER)
        return STATUS_NOT_SUPPORTED;
    if (sizeof(PVOID) != 8)
    {
        skip(FALSE, "the hand-over layout is the 64-bit one\n");
        return STATUS_SUCCESS;
    }

    Status = IoGetDeviceObjectPointer(&Name, GENERIC_READ | GENERIC_WRITE, &File, &Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return STATUS_SUCCESS;
    TestHandOverAccepted(Device);
    TestHandOverCases(Device);
    ObDereferenceObject(File);
    return STATUS_SUCCESS;
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    TestDriverObject = DriverObject;
    *DeviceName = L"DxgkWin32kHandOver";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
}
