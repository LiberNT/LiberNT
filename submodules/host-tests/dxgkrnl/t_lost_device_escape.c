/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An escape names a lost device before it judges the data that came with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/d3dkmt.c"
#include <hostrt.h>

#define ADAPTER_HANDLE 0x40000001
#define DEVICE_HANDLE 0x40000002

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKRNL_PROCESS Process;
static LONG AdapterReferences;
static LONG DeviceReferences;
static LONG ProcessReferences;
static LONG Callbacks;
static ULONG DriverCalls;

NTSTATUS
NTAPI
DxgkReferenceAdapterByHandle(
    _In_ D3DKMT_HANDLE Handle,
    _In_opt_ PEPROCESS OwnerProcess,
    _Outptr_ PDXGKRNL_ADAPTER *Referenced)
{
    if (Handle != ADAPTER_HANDLE)
        return STATUS_INVALID_HANDLE;
    AdapterReferences++;
    *Referenced = &Adapter;
    return STATUS_SUCCESS;
}

VOID
NTAPI
DxgkDereferenceAdapter(
    _In_ PDXGKRNL_ADAPTER Dereferenced)
{
    HOST_CHECK_MSG(Dereferenced == &Adapter, "the escaped adapter is released");
    AdapterReferences--;
}

PDXGKRNL_DEVICE
NTAPI
DxgkLookupDeviceByHandle(
    _In_ D3DKMT_HANDLE hDevice,
    _Outptr_opt_ PDXGKRNL_ADAPTER *ppAdapter)
{
    if (hDevice != DEVICE_HANDLE)
        return NULL;
    DeviceReferences++;
    if (ppAdapter != NULL)
        *ppAdapter = &Adapter;
    return &Device;
}

VOID
NTAPI
DxgkDereferenceDevice(
    _In_ PDXGKRNL_DEVICE Dereferenced)
{
    HOST_CHECK_MSG(Dereferenced == &Device, "the escaped device is released");
    DeviceReferences--;
}

NTSTATUS
NTAPI
DxgkReferenceProcessRecordByAdapter(
    _In_ PDXGKRNL_ADAPTER OwnerAdapter,
    _In_ PEPROCESS OwnerProcess,
    _Outptr_ PDXGKRNL_PROCESS *Record)
{
    ProcessReferences++;
    *Record = &Process;
    return STATUS_SUCCESS;
}

VOID
NTAPI
DxgkDereferenceProcessRecord(
    _In_ PDXGKRNL_PROCESS Record)
{
    ProcessReferences--;
}

BOOLEAN
NTAPI
DxgkAcquireMiniportCallbackAcrossReset(
    _Inout_ PDXGKRNL_ADAPTER CalledAdapter,
    _In_opt_ PDXGKRNL_DEVICE CalledDevice)
{
    Callbacks++;
    return TRUE;
}

VOID
NTAPI
DxgkReleaseMiniportCallback(
    _Inout_ PDXGKRNL_ADAPTER CalledAdapter)
{
    Callbacks--;
}

static NTSTATUS
APIENTRY
DriverEscape(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_ESCAPE *Escape)
{
    DriverCalls++;
    return STATUS_SUCCESS;
}

static NTSTATUS
CallEscape(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ D3DKMT_ESCAPETYPE Type,
    _In_opt_ PVOID Data,
    _In_ UINT Size)
{
    D3DKMT_ESCAPE Escape;
    NTSTATUS Status;

    RtlZeroMemory(&Escape, sizeof(Escape));
    Escape.hAdapter = ADAPTER_HANDLE;
    Escape.hDevice = hDevice;
    Escape.Type = Type;
    Escape.pPrivateDriverData = Data;
    Escape.PrivateDriverDataSize = Size;
    Status = DxgkpEscapeCaptured(&Escape);
    HOST_CHECK_MSG(AdapterReferences == 0 && DeviceReferences == 0 && ProcessReferences == 0 && Callbacks == 0,
                   "every reference is dropped (%d adapter, %d device, %d process, %d callback)",
                   AdapterReferences, DeviceReferences, ProcessReferences, Callbacks);
    return Status;
}

static VOID
CheckStatus(
    _In_ NTSTATUS Status,
    _In_ NTSTATUS Expected,
    _In_ PCSTR What)
{
    HOST_CHECK_MSG(Status == Expected, "%s: 0x%08x, expected 0x%08x", What, (unsigned)Status, (unsigned)Expected);
}

int main(void)
{
    static const D3DKMT_DEVICEEXECUTION_STATE Lost[] = { D3DKMT_DEVICEEXECUTION_RESET, D3DKMT_DEVICEEXECUTION_HUNG, D3DKMT_DEVICEEXECUTION_STOPPED };
    UCHAR Data[16] = {0};
    ULONG Index;

    Adapter.MiniportContext = &Miniport;
    Miniport.InitData.s.DxgkDdiEscape = DriverEscape;
    Device.Adapter = &Adapter;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;

    CheckStatus(CallEscape(DEVICE_HANDLE, D3DKMT_ESCAPE_DRIVERPRIVATE, NULL, 0), STATUS_INVALID_PARAMETER, "no data for a working device");
    CheckStatus(CallEscape(0, D3DKMT_ESCAPE_DRIVERPRIVATE, NULL, 0), STATUS_INVALID_PARAMETER, "no data and no device");
    CheckStatus(CallEscape(0x1234, D3DKMT_ESCAPE_DRIVERPRIVATE, NULL, 0), STATUS_INVALID_PARAMETER, "no data for an unknown device");
    HOST_CHECK_MSG(DriverCalls == 0, "the driver hears of no refused escape");
    CheckStatus(CallEscape(DEVICE_HANDLE, D3DKMT_ESCAPE_DRIVERPRIVATE, Data, sizeof(Data)), STATUS_SUCCESS, "data for a working device");
    HOST_CHECK_MSG(DriverCalls == 1, "the driver gets the escape of a working device");

    for (Index = 0; Index < RTL_NUMBER_OF(Lost); ++Index)
    {
        Device.ExecutionState = Lost[Index];
        CheckStatus(CallEscape(DEVICE_HANDLE, D3DKMT_ESCAPE_DRIVERPRIVATE, NULL, 0), STATUS_DEVICE_REMOVED, "no data for a lost device");
        CheckStatus(CallEscape(DEVICE_HANDLE, D3DKMT_ESCAPE_DRIVERPRIVATE, Data, 0), STATUS_DEVICE_REMOVED, "a pointer without a size for a lost device");
        CheckStatus(CallEscape(DEVICE_HANDLE, D3DKMT_ESCAPE_DRIVERPRIVATE, NULL, sizeof(Data)), STATUS_DEVICE_REMOVED, "a size without a pointer for a lost device");
        CheckStatus(CallEscape(DEVICE_HANDLE, D3DKMT_ESCAPE_DRIVERPRIVATE, Data, sizeof(Data)), STATUS_DEVICE_REMOVED, "data for a lost device");
        CheckStatus(CallEscape(0, D3DKMT_ESCAPE_DRIVERPRIVATE, NULL, 0), STATUS_INVALID_PARAMETER, "no data and no device while a device is lost");
    }
    HOST_CHECK_MSG(DriverCalls == 1, "the driver gets no escape of a lost device");

    Miniport.InitData.s.DxgkDdiEscape = NULL;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    CheckStatus(CallEscape(DEVICE_HANDLE, D3DKMT_ESCAPE_DRIVERPRIVATE, NULL, 0), STATUS_NOT_SUPPORTED, "no data for a driver without escapes");
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_RESET;
    CheckStatus(CallEscape(DEVICE_HANDLE, D3DKMT_ESCAPE_DRIVERPRIVATE, NULL, 0), STATUS_DEVICE_REMOVED, "no data for a lost device of a driver without escapes");
    return HOST_CHECK_DONE();
}
