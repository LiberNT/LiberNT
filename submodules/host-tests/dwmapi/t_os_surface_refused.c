/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An adapter whose miniport refuses the OS redirection surface is reported as having none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/dwmapi/dxsurface.c"
#include <hostcheck.h>

#include <stdio.h>

static NTSTATUS CreateAllocationStatus;
static ULONG CreateAllocationCalls;
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
ULONG NTAPI RtlNtStatusToDosError(NTSTATUS Status) { return Status == STATUS_NOT_SUPPORTED ? ERROR_NOT_SUPPORTED : ERROR_GEN_FAILURE; }

NTSTATUS APIENTRY D3DKMTOpenAdapterFromLuid(const D3DKMT_OPENADAPTERFROMLUID *Open) { ((D3DKMT_OPENADAPTERFROMLUID *)Open)->hAdapter = 0x10; return STATUS_SUCCESS; }
NTSTATUS APIENTRY D3DKMTCreateDevice(D3DKMT_CREATEDEVICE *Create) { Create->hDevice = 0x20; return STATUS_SUCCESS; }
NTSTATUS APIENTRY D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *Close) { return STATUS_SUCCESS; }

NTSTATUS APIENTRY D3DKMTQueryAdapterInfo(const D3DKMT_QUERYADAPTERINFO *Query)
{
    D3DKMT_ADAPTERTYPE *Type = Query->pPrivateDriverData;

    if (Query->Type != KMTQAITYPE_ADAPTERTYPE || Query->PrivateDriverDataSize != sizeof(*Type))
        return STATUS_NOT_SUPPORTED;
    RtlZeroMemory(Type, sizeof(*Type));
    Type->RenderSupported = 1;
    Type->DisplaySupported = 1;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY D3DKMTCreateAllocation(D3DKMT_CREATEALLOCATION *Create)
{
    ++CreateAllocationCalls;
    return CreateAllocationStatus;
}

static NTSTATUS
Register(ULONG Index, NTSTATUS DriverStatus)
{
    DWM_DX_SURFACE Surface;
    LUID Luid;

    Luid.LowPart = 0x100 + Index;
    Luid.HighPart = 0;
    CreateAllocationStatus = DriverStatus;
    RtlZeroMemory(&Surface, sizeof(Surface));
    return DwmDxRegisterSurface((HWND)(ULONG_PTR)0x1234, &Luid, &Surface, 640, 480);
}

/* The display driver is busy or not admitted for now: the next window asks for the OS surface again */
static VOID
CheckRetried(ULONG Index, NTSTATUS DriverStatus)
{
    ULONG Calls = CreateAllocationCalls;

    HOST_CHECK(Register(Index, DriverStatus) == DriverStatus);
    HOST_CHECK(!g_DxDevices[Index].NoOsSurface);
    HOST_CHECK(Register(Index, DriverStatus) == DriverStatus);
    HOST_CHECK(CreateAllocationCalls == Calls + 2);
}

int main(void)
{
    NTSTATUS Status;
    ULONG Calls;

    Calls = CreateAllocationCalls;
    Status = Register(0, STATUS_UNSUCCESSFUL);
    HOST_CHECK(Status == STATUS_NOT_SUPPORTED);
    HOST_CHECK(!g_DxDevices[0].NoOsSurface);
    Status = Register(0, STATUS_UNSUCCESSFUL);
    HOST_CHECK(Status == STATUS_NOT_SUPPORTED);
    HOST_CHECK(CreateAllocationCalls == Calls + 2);

    Status = Register(1, STATUS_NO_MEMORY);
    HOST_CHECK(Status == STATUS_NO_MEMORY);
    HOST_CHECK(!g_DxDevices[1].NoOsSurface);

    Status = Register(2, STATUS_DEVICE_REMOVED);
    HOST_CHECK(Status == STATUS_DEVICE_REMOVED);
    HOST_CHECK(!g_DxDevices[2].NoOsSurface);

    Status = Register(3, STATUS_INVALID_PARAMETER);
    HOST_CHECK(Status == STATUS_NOT_SUPPORTED);
    HOST_CHECK(g_DxDevices[3].NoOsSurface);
    Calls = CreateAllocationCalls;
    Status = Register(3, STATUS_SUCCESS);
    HOST_CHECK(Status == STATUS_NOT_SUPPORTED);
    HOST_CHECK(CreateAllocationCalls == Calls);

    CheckRetried(4, STATUS_DELETE_PENDING);
    CheckRetried(5, STATUS_DEVICE_NOT_READY);
    CheckRetried(6, STATUS_DEVICE_BUSY);
    CheckRetried(7, STATUS_IO_TIMEOUT);

    return HOST_CHECK_DONE();
}
