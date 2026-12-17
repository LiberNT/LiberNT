/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window surface requests of a display device that does not host the desktop
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

static DXGKP_SOURCE_DISPLAY Display;
static DXGKRNL_ADAPTER Adapter;
static ULONG Reached, SizeQueries;
static NTSTATUS DriverStatus;

/* The GPU may be waited for here: the pointer needs the mutex, and the adapter must stay */
static NTSTATUS
Arrive(PDXGKRNL_ADAPTER Serving, ULONG Code)
{
    HOST_CHECK(Serving == &Adapter);
    HOST_CHECK_MSG(KeReadStateMutex(&Display.Mutex) == 1, "request %#x runs with the mutex of the display held", Code);
    HOST_CHECK_MSG(Display.Rundown.Count != 0, "the adapter can leave during request %#x", Code);
    Reached = Code;
    return DriverStatus;
}

NTSTATUS
DxgkCreateRedirectionSurface(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE Device, PDXGK_REDIRECTION_SURFACE_CREATE Create)
{
    HOST_CHECK(Device == NULL);
    return Arrive(a, IOCTL_VIDEO_DXGK_CREATE_REDIRECTION_SURFACE);
}

NTSTATUS
DxgkDestroyRedirectionSurface(PDXGKRNL_ADAPTER a, CONST DXGK_REDIRECTION_SURFACE_DESTROY *Destroy)
{
    return Arrive(a, IOCTL_VIDEO_DXGK_DESTROY_REDIRECTION_SURFACE);
}

NTSTATUS
DxgkAssociateRedirectionSurface(PDXGKRNL_ADAPTER a, const DXGK_REDIRECTION_SURFACE_ASSOCIATE *Associate)
{
    return Arrive(a, IOCTL_VIDEO_DXGK_ASSOCIATE_REDIRECTION_SURFACE);
}

NTSTATUS
DxgkSynchronizeRedirectionSurfaces(PDXGKRNL_ADAPTER a, PDXGK_REDIRECTION_SURFACES_SYNC Sync, ULONG Length)
{
    HOST_CHECK(Sync->StructSize == Length);
    return Arrive(a, IOCTL_VIDEO_DXGK_SYNCHRONIZE_REDIRECTION_SURFACES);
}

BOOLEAN
DxgkVidPnGetSourcePrimarySize(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, PULONG Width, PULONG Height)
{
    HOST_CHECK(KeReadStateMutex(&Display.Mutex) == 0);
    SizeQueries++;
    return FALSE;
}

static IO_STATUS_BLOCK
Send(ULONG Code, KPROCESSOR_MODE Mode, PVOID Buffer, ULONG InputLength, ULONG OutputLength)
{
    ULONG Completed = HostCompletedIrps;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    IO_STATUS_BLOCK Result;
    NTSTATUS Status;

    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    IoSetNextIrpStackLocation(Irp);
    Irp->RequestorMode = Mode;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Reached = 0;
    Status = DxgkpSourceDisplayDispatch(&Display, Irp);
    Result = Irp->IoStatus;
    HOST_CHECK_MSG(Status == Result.Status, "request %#x returns 0x%08X and completes with 0x%08X", Code, Status, Result.Status);
    HOST_CHECK_MSG(HostCompletedIrps == Completed + 1, "request %#x is completed %u times", Code, HostCompletedIrps - Completed);
    HOST_CHECK_MSG(KeReadStateMutex(&Display.Mutex) == 1, "request %#x keeps the mutex", Code);
    HOST_CHECK_MSG(Display.Rundown.Count == 0, "request %#x keeps the adapter", Code);
    IoFreeIrp(Irp);
    return Result;
}

static VOID
CheckRequest(ULONG Code, ULONG InputLength, ULONG OutputLength, ULONG Returned, NTSTATUS Short)
{
    ULONG Buffer[64] = { InputLength };
    IO_STATUS_BLOCK Result;

    HOST_CHECK(InputLength <= sizeof(Buffer));
    Display.Adapter = &Adapter;
    DriverStatus = STATUS_SUCCESS;
    Result = Send(Code, KernelMode, Buffer, InputLength, OutputLength);
    HOST_CHECK_MSG(Result.Status == STATUS_SUCCESS && Reached == Code, "request %#x: 0x%08X", Code, Result.Status);
    HOST_CHECK_MSG(Result.Information == Returned, "request %#x returns %u bytes", Code, (ULONG)Result.Information);

    DriverStatus = STATUS_GRAPHICS_NO_VIDEO_MEMORY;
    Result = Send(Code, KernelMode, Buffer, InputLength, OutputLength);
    HOST_CHECK_MSG(Result.Status == DriverStatus && Result.Information == 0, "request %#x: a failure becomes 0x%08X", Code, Result.Status);

    Result = Send(Code, UserMode, Buffer, InputLength, OutputLength);
    HOST_CHECK_MSG(Result.Status == STATUS_ACCESS_DENIED && Reached == 0, "request %#x from user mode: 0x%08X", Code, Result.Status);

    Result = Send(Code, KernelMode, NULL, 0, OutputLength);
    HOST_CHECK_MSG(Result.Status == Short && Reached == 0, "request %#x without a buffer: 0x%08X", Code, Result.Status);

    Display.Adapter = NULL;
    Result = Send(Code, KernelMode, Buffer, InputLength, OutputLength);
    HOST_CHECK_MSG(Result.Status == STATUS_DEVICE_REMOVED && Reached == 0, "request %#x without an adapter: 0x%08X", Code, Result.Status);
}

int
main(void)
{
    IO_STATUS_BLOCK Result;

    KeInitializeMutex(&Display.Mutex, 0);
    CheckRequest(IOCTL_VIDEO_DXGK_CREATE_REDIRECTION_SURFACE, sizeof(DXGK_REDIRECTION_SURFACE_CREATE),
                 sizeof(DXGK_REDIRECTION_SURFACE_CREATE), sizeof(DXGK_REDIRECTION_SURFACE_CREATE), STATUS_BUFFER_TOO_SMALL);
    CheckRequest(IOCTL_VIDEO_DXGK_DESTROY_REDIRECTION_SURFACE, sizeof(DXGK_REDIRECTION_SURFACE_DESTROY), 0, 0, STATUS_BUFFER_TOO_SMALL);
    CheckRequest(IOCTL_VIDEO_DXGK_ASSOCIATE_REDIRECTION_SURFACE, sizeof(DXGK_REDIRECTION_SURFACE_ASSOCIATE), 0, 0,
                 STATUS_INFO_LENGTH_MISMATCH);
    CheckRequest(IOCTL_VIDEO_DXGK_SYNCHRONIZE_REDIRECTION_SURFACES, sizeof(DXGK_REDIRECTION_SURFACES_SYNC),
                 sizeof(DXGK_REDIRECTION_SURFACES_SYNC), sizeof(DXGK_REDIRECTION_SURFACES_SYNC), STATUS_INFO_LENGTH_MISMATCH);
    HOST_CHECK(SizeQueries == 0);

    /* Every other request runs under the mutex, which the size query checks */
    Display.Adapter = &Adapter;
    Result = Send(IOCTL_VIDEO_RESET_DEVICE, KernelMode, NULL, 0, 0);
    HOST_CHECK(Result.Status == STATUS_SUCCESS && SizeQueries == 1);
    Result = Send(0, KernelMode, NULL, 0, 0);
    HOST_CHECK(Result.Status == STATUS_NOT_SUPPORTED && SizeQueries == 2);
    return HOST_CHECK_DONE();
}
