/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display device answers the window manager's internal requests in their METHOD_NEITHER form
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER Adapter;
static DXGKP_DISPLAY_BRIDGE Bridge;
static DXGKP_SOURCE_DISPLAY Display;
static UCHAR PhysicalDevice[0x100];

static LONG Forwarded;
static ULONG CurrentSession;

const DEVPROPKEY DEVPKEY_Device_InstanceId = { { 0x78c34fc8, 0x104a, 0x4aca, { 0x9e, 0xa4, 0x52, 0x4d, 0x52, 0x99, 0x6e, 0x57 } }, 256 };

ULONG
PsGetCurrentProcessSessionId(VOID)
{
    return CurrentSession;
}

NTSTATUS
IoGetDevicePropertyData(PDEVICE_OBJECT Pdo, CONST DEVPROPKEY *PropertyKey, LCID Lcid, ULONG Flags, ULONG Size, PVOID Data,
                        PULONG RequiredSize, PDEVPROPTYPE Type)
{
    /* A physical display adapter on the PCI bus */
    static const WCHAR InstanceId[] = L"PCI\\VEN_1234&DEV_1111&SUBSYS_11001AF4&REV_02\\3&267A616A&0&10";

    (void)Lcid; (void)Flags;
    HOST_CHECK(Pdo == (PDEVICE_OBJECT)PhysicalDevice);
    HOST_CHECK(memcmp(PropertyKey, &DEVPKEY_Device_InstanceId, sizeof(DEVPROPKEY)) == 0);
    *RequiredSize = sizeof(InstanceId);
    *Type = DEVPROP_TYPE_STRING;
    if (Size < sizeof(InstanceId))
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Data, InstanceId, sizeof(InstanceId));
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkpDispatchBufferedIoctl(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    (void)Irp; (void)Stack;
    /* The graphics kernel's own dispatcher has no such request */
    Forwarded++;
    return STATUS_NOT_SUPPORTED;
}

BOOLEAN
DxgkVidPnGetSourcePrimarySize(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, PULONG Width, PULONG Height)
{
    (void)a; (void)Source; (void)Width; (void)Height;
    return FALSE;
}

static VOID
CheckInit(BOOLEAN Primary)
{
    const char *Device = Primary ? "the primary" : "a source";
    VIDEO_WIN32K_CALLBACKS Callbacks;
    ULONG Completed = HostCompletedIrps;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    NTSTATUS Status;

    RtlZeroMemory(&Callbacks, sizeof(Callbacks));
    Callbacks.PhysDisp = &Callbacks;
    /* The engine's request: internal, kernel mode, IOCTL 0x23201F, one 40-byte structure in and out */
    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = 0x23201F;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Callbacks);
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(Callbacks);
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = &Callbacks;
    IoSetNextIrpStackLocation(Irp);
    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = &Callbacks;
    Irp->AssociatedIrp.SystemBuffer = NULL;

    Status = Primary ? DxgkpDisplayDispatch(&Bridge, Irp) : DxgkpSourceDisplayDispatch(&Display, Irp);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s answers the callback request with 0x%08X", Device, Status);
    HOST_CHECK(Irp->IoStatus.Status == Status);
    HOST_CHECK_MSG(Irp->IoStatus.Information == 40, "%s returns %u bytes", Device, (ULONG)Irp->IoStatus.Information);
    HOST_CHECK_MSG(Callbacks.pPhysDeviceObject == (HANDLE)PhysicalDevice, "%s gives its adapter's physical device", Device);
    HOST_CHECK(Callbacks.PhysDisp == &Callbacks);
    HOST_CHECK_MSG(Forwarded == 0, "%s keeps the request from the graphics kernel's dispatcher", Device);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(Bridge.Rundown.Count == 0);
    HOST_CHECK(KeReadStateMutex(&Display.Mutex) == 1);
    IoFreeIrp(Irp);
}

static PIRP
NewRequest(UCHAR Major, KPROCESSOR_MODE Mode, ULONG Code, PVOID Buffer, ULONG InputLength, ULONG OutputLength)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    Stack->MajorFunction = Major;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = InputLength != 0 ? Buffer : NULL;
    IoSetNextIrpStackLocation(Irp);
    Irp->RequestorMode = Mode;
    Irp->UserBuffer = Buffer;
    Irp->AssociatedIrp.SystemBuffer = NULL;
    return Irp;
}

static IO_STATUS_BLOCK
Send(BOOLEAN Primary, PIRP Irp)
{
    ULONG Completed = HostCompletedIrps;
    IO_STATUS_BLOCK Result;
    NTSTATUS Status;

    Status = Primary ? DxgkpDisplayDispatch(&Bridge, Irp) : DxgkpSourceDisplayDispatch(&Display, Irp);
    Result = Irp->IoStatus;
    HOST_CHECK_MSG(Status == Result.Status, "returns 0x%08X and completes with 0x%08X", Status, Result.Status);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(Bridge.Rundown.Count == 0);
    HOST_CHECK(KeReadStateMutex(&Display.Mutex) == 1);
    IoFreeIrp(Irp);
    return Result;
}

static VOID
CheckAdapterQuery(BOOLEAN Primary)
{
    const char *Device = Primary ? "the primary" : "a source";
    UCHAR Answer[0x40];
    IO_STATUS_BLOCK Result;
    ULONG Index;

    /* The engine's adapter query: internal, kernel mode, IOCTL 0x232033, nothing in, 32 bytes out */
    RtlFillMemory(Answer, sizeof(Answer), 0xCC);
    Result = Send(Primary, NewRequest(IRP_MJ_INTERNAL_DEVICE_CONTROL, KernelMode, 0x232033, Answer, 0, 32));
    HOST_CHECK_MSG(Result.Status == STATUS_SUCCESS, "%s answers the adapter query with 0x%08X", Device, Result.Status);
    HOST_CHECK_MSG(Result.Information == 32, "%s returns %u bytes", Device, (ULONG)Result.Information);
    HOST_CHECK_MSG(*(ULONG *)&Answer[0] == 2, "%s reports kind %u", Device, *(ULONG *)&Answer[0]);
    HOST_CHECK(*(ULONG *)&Answer[4] == 0);
    HOST_CHECK_MSG(*(PVOID *)&Answer[8] == &Adapter, "%s names its adapter", Device);
    HOST_CHECK_MSG(*(ULONG *)&Answer[0x10] == Adapter.AdapterLuid.LowPart, "%s gives the adapter LUID", Device);
    HOST_CHECK(*(LONG *)&Answer[0x14] == Adapter.AdapterLuid.HighPart);
    HOST_CHECK(*(ULONG64 *)&Answer[0x18] == 0);
    for (Index = 32; Index < sizeof(Answer) && Answer[Index] == 0xCC; Index++)
        ;
    HOST_CHECK_MSG(Index == sizeof(Answer), "%s writes past the 32 bytes at %u", Device, Index);

    Result = Send(Primary, NewRequest(IRP_MJ_INTERNAL_DEVICE_CONTROL, KernelMode, 0x232033, Answer, 0, 31));
    HOST_CHECK_MSG(Result.Status == STATUS_BUFFER_TOO_SMALL, "%s refuses 31 bytes with 0x%08X", Device, Result.Status);
    HOST_CHECK(Result.Information == 0);

    Result = Send(Primary, NewRequest(IRP_MJ_DEVICE_CONTROL, UserMode, 0x232033, Answer, 0, 32));
    HOST_CHECK_MSG(Result.Status == STATUS_INVALID_DEVICE_REQUEST, "%s refuses the query from user mode with 0x%08X", Device, Result.Status);
    HOST_CHECK(Result.Information == 0);
}

static VOID
CheckInitRefused(BOOLEAN Primary)
{
    const char *Device = Primary ? "the primary" : "a source";
    VIDEO_WIN32K_CALLBACKS Callbacks;
    IO_STATUS_BLOCK Result;
    PIRP Irp;

    RtlZeroMemory(&Callbacks, sizeof(Callbacks));
    Result = Send(Primary, NewRequest(IRP_MJ_DEVICE_CONTROL, UserMode, 0x23201F, &Callbacks, sizeof(Callbacks), sizeof(Callbacks)));
    HOST_CHECK_MSG(Result.Status == STATUS_INVALID_DEVICE_REQUEST, "%s refuses the callback request from user mode with 0x%08X", Device, Result.Status);
    HOST_CHECK(Callbacks.pPhysDeviceObject == NULL);

    Irp = NewRequest(IRP_MJ_INTERNAL_DEVICE_CONTROL, KernelMode, 0x23201F, &Callbacks, sizeof(Callbacks), sizeof(Callbacks));
    Irp->UserBuffer = (PUCHAR)&Callbacks + 8;
    Result = Send(Primary, Irp);
    HOST_CHECK_MSG(Result.Status == STATUS_INVALID_DEVICE_REQUEST, "%s refuses split buffers with 0x%08X", Device, Result.Status);
    HOST_CHECK(Callbacks.pPhysDeviceObject == NULL);
}

static VOID
UseInSession(BOOLEAN Primary, ULONG Session, BOOL Enable)
{
    const char *Device = Primary ? "the primary" : "a source";
    VIDEO_DEVICE_SESSION_STATUS SessionStatus;
    IO_STATUS_BLOCK Result;

    /* The engine's session request: internal, kernel mode, IOCTL 0x23202B, one 8-byte structure in and out */
    CurrentSession = Session;
    SessionStatus.bEnable = Enable;
    SessionStatus.bSuccess = FALSE;
    Result = Send(Primary, NewRequest(IRP_MJ_INTERNAL_DEVICE_CONTROL, KernelMode, 0x23202B, &SessionStatus,
                                      sizeof(SessionStatus), sizeof(SessionStatus)));
    HOST_CHECK_MSG(Result.Status == STATUS_SUCCESS, "%s answers session %lu's request with 0x%08X", Device, Session, Result.Status);
    HOST_CHECK(Result.Information == sizeof(SessionStatus));
    HOST_CHECK(SessionStatus.bEnable == Enable);
    HOST_CHECK_MSG(SessionStatus.bSuccess == TRUE, "%s refuses session %lu %s the device", Device, Session, Enable ? "the use of" : "the release of");
}

static VOID
CheckUseInSession(BOOLEAN Primary)
{
    PULONG Owner = Primary ? &Bridge.UseSessionId : &Display.UseSessionId;

    *Owner = MAXULONG;
    UseInSession(Primary, 0, TRUE);
    HOST_CHECK(*Owner == 0);
    UseInSession(Primary, 0, FALSE);
    HOST_CHECK(*Owner == MAXULONG);
    UseInSession(Primary, 1, TRUE);
    HOST_CHECK(*Owner == 1);
    *Owner = MAXULONG;
    CurrentSession = 0;
}

int
main(void)
{
    C_ASSERT(sizeof(VIDEO_WIN32K_CALLBACKS) == 40 || sizeof(PVOID) != 8);
    Adapter.PhysicalDeviceObject = (PDEVICE_OBJECT)PhysicalDevice;
    Bridge.Adapter = &Adapter;
    ExInitializeRundownProtection(&Bridge.Rundown);
    KeInitializeMutex(&Display.Mutex, 0);
    Display.Adapter = &Adapter;
    Display.VidPnSourceId = 1;

    Adapter.AdapterLuid.LowPart = 0x6676;
    Adapter.AdapterLuid.HighPart = 0;

    CheckInitRefused(TRUE);
    CheckInitRefused(FALSE);
    CheckInit(TRUE);
    CheckInit(FALSE);
    CheckAdapterQuery(TRUE);
    CheckAdapterQuery(FALSE);
    CheckUseInSession(TRUE);
    CheckUseInSession(FALSE);
    return HOST_CHECK_DONE();
}
