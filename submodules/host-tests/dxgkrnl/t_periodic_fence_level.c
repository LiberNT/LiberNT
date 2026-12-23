/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A periodic fence is a bad parameter for a driver that is too old for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/d3dkmt.c"
#include <hostrt.h>

#define DEVICE_HANDLE 0x40000002

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static LONG DeviceReferences;

NTSTATUS
NTAPI
DxgkReferenceOwnedDeviceByHandle(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ PEPROCESS OwnerProcess,
    _Outptr_opt_ PDXGKRNL_ADAPTER *OutAdapter,
    _Outptr_ PDXGKRNL_DEVICE *OutDevice)
{
    if (hDevice != DEVICE_HANDLE)
        return STATUS_INVALID_PARAMETER;
    DeviceReferences++;
    if (OutAdapter != NULL)
        *OutAdapter = &Adapter;
    *OutDevice = &Device;
    return STATUS_SUCCESS;
}

VOID
NTAPI
DxgkDereferenceDevice(
    _In_ PDXGKRNL_DEVICE Dereferenced)
{
    HOST_CHECK_MSG(Dereferenced == &Device, "the looked up device is released");
    DeviceReferences--;
}

static VOID
CheckCreate(
    _In_ ULONG Version,
    _In_ D3DDDI_SYNCHRONIZATIONOBJECT_TYPE Type,
    _In_ NTSTATUS Expected)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create;
    NTSTATUS Status;

    RtlZeroMemory(&Create, sizeof(Create));
    Create.hDevice = DEVICE_HANDLE;
    Create.Info.Type = Type;
    Miniport.InitData.s.Version = Version;
    Status = DxgkCreateSynchronizationObject2(&Create);
    HOST_CHECK_MSG(Status == Expected, "driver 0x%x type %d: 0x%08x, expected 0x%08x",
                   (unsigned)Version, Type, (unsigned)Status, (unsigned)Expected);
    HOST_CHECK_MSG(DeviceReferences == 0, "driver 0x%x type %d: %d device references kept", (unsigned)Version, Type, DeviceReferences);
}

int main(void)
{
    static const ULONG Older[] =
    {
        DXGKDDI_INTERFACE_VERSION_VISTA_SP1, DXGKDDI_INTERFACE_VERSION_WIN7, DXGKDDI_INTERFACE_VERSION_WIN8,
        DXGKDDI_INTERFACE_VERSION_WDDM1_3, DXGKDDI_INTERFACE_VERSION_WDDM2_0, DXGKDDI_INTERFACE_VERSION_WDDM2_1,
    };
    ULONG Index;

    Device.Adapter = &Adapter;
    Adapter.MiniportContext = &Miniport;
    for (Index = 0; Index < RTL_NUMBER_OF(Older); ++Index)
        CheckCreate(Older[Index], D3DDDI_PERIODIC_MONITORED_FENCE, STATUS_INVALID_PARAMETER);
    return HOST_CHECK_DONE();
}
