/*
 * PROJECT:     LiberNT graphics host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise the firmware scanout transaction without a display device
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/directx/rpi4v3d/wddm.c"
#include <hostrt.h>

static union
{
    CM_RESOURCE_LIST List;
    UCHAR Room[sizeof(CM_RESOURCE_LIST) + sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)];
} Resources;
#define RESOURCE_COUNT Resources.List.List[0].PartialResourceList.Count
static DEVICE_OBJECT Pdo, OtherPdo;
static DXGK_DEVICE_INFO Device = {.PhysicalDeviceObject = &Pdo, .TranslatedResourceList = &Resources.List};
static DXGK_DISPLAY_INFORMATION Firmware = {3, 3, 16, D3DDDIFMT_X8R8G8B8, {.QuadPart = 0x12345000}, D3DDDI_ID_UNINITIALIZED, 42};
static NTSTATUS AcquireStatus;
static unsigned Calls, Maps, Unmaps, FailMap;
static unsigned char Buffer[50];

static VOID AddMemory(LONGLONG Start, ULONG Length)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = &Resources.List.List[0].PartialResourceList.PartialDescriptors[RESOURCE_COUNT++];

    Resource->Type = CmResourceTypeMemory;
    Resource->u.Memory.Start.QuadPart = Start;
    Resource->u.Memory.Length = Length;
}

static NTSTATUS APIENTRY DeviceInfo(HANDLE DeviceHandle, PDXGK_DEVICE_INFO Out)
{
    HOST_CHECK(DeviceHandle == &Device);
    *Out = Device;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY Acquire(HANDLE DeviceHandle, PDXGK_DISPLAY_INFORMATION Out)
{
    HOST_CHECK(DeviceHandle == &Device);
    ++Calls;
    *Out = Firmware;
    return AcquireStatus;
}

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Pa, SIZE_T Length, MEMORY_CACHING_TYPE Type)
{
    HOST_CHECK(Pa.QuadPart == Firmware.PhysicAddress.QuadPart && Type == MmWriteCombined && Length == 48);
    ++Maps;
    return FailMap ? NULL : Buffer + 1;
}

VOID NTAPI MmUnmapIoSpace(PVOID Va, SIZE_T Length)
{
    HOST_CHECK(Va == Buffer + 1 && Length == 48);
    ++Unmaps;
}

int main(void)
{
    DXGKRNL_INTERFACE Iface = {.DeviceHandle = &Device, .DxgkCbGetDeviceInformation = DeviceInfo,
                               .DxgkCbAcquirePostDisplayOwnership = Acquire};
    PI4_SCANOUT S = {0};
    DXGK_DISPLAY_INFORMATION Saved = Firmware, Out;
    unsigned char Src[60], Original[50], Expected[50];
    RECT Rects[2] = {{1,1,3,3}, {0,0,1,1}};
    DXGKARG_PRESENT_DISPLAYONLY P = {.BytesPerPixel=4, .NumDirtyRects=2, .Pitch=20, .pSource=Src, .pDirtyRect=Rects};

    Resources.List.Count = 1;
    AddMemory(0xfe400000, 0x6000);
    AddMemory(0xfe807000, 0x100);
    HOST_CHECK(Pi4Acquire(&S, &OtherPdo, &Iface, TRUE) == STATUS_DEVICE_CONFIGURATION_ERROR);
    RESOURCE_COUNT = 1;
    HOST_CHECK(Pi4Acquire(&S, &Pdo, &Iface, TRUE) == STATUS_DEVICE_CONFIGURATION_ERROR && !Calls);
    RESOURCE_COUNT = 2;
    AcquireStatus = STATUS_NOT_SUPPORTED;
    HOST_CHECK(Pi4Acquire(&S, &Pdo, &Iface, TRUE) == AcquireStatus && !Maps);
    AcquireStatus = STATUS_SUCCESS;
#define REJECT(field,value,status) do { Firmware.field = (value); \
    HOST_CHECK(Pi4Acquire(&S, &Pdo, &Iface, TRUE) == (status) && !S.Pixels && !Maps); Firmware = Saved; } while (0)
    REJECT(Width, 0, STATUS_DEVICE_NOT_READY);
    REJECT(Height, 0, STATUS_DEVICE_CONFIGURATION_ERROR);
    REJECT(Width, UINT32_MAX, STATUS_DEVICE_CONFIGURATION_ERROR);
    REJECT(Pitch, 8, STATUS_DEVICE_CONFIGURATION_ERROR);
    REJECT(Pitch, 15, STATUS_DEVICE_CONFIGURATION_ERROR);
    REJECT(Height, UINT32_MAX, STATUS_DEVICE_CONFIGURATION_ERROR);
    REJECT(PhysicAddress.QuadPart, 0, STATUS_DEVICE_CONFIGURATION_ERROR);
    REJECT(PhysicAddress.QuadPart, INT64_MAX - 3, STATUS_DEVICE_CONFIGURATION_ERROR);
    REJECT(ColorFormat, 20, STATUS_NOT_SUPPORTED);
    REJECT(TargetId, 2, STATUS_NOT_SUPPORTED);
    FailMap = 1;
    HOST_CHECK(Pi4Acquire(&S, &Pdo, &Iface, TRUE) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Pi4Release(&S, 0, &Out) == STATUS_DEVICE_NOT_READY && !Out.Width && !Unmaps);
    FailMap = 0;
    RESOURCE_COUNT = 1;
    HOST_CHECK(Pi4Acquire(&S, &Pdo, &Iface, FALSE) == STATUS_SUCCESS && S.Bytes == 48);
    Pi4Drop(&S);
    RESOURCE_COUNT = 2;
    HOST_CHECK(Pi4Acquire(&S, &Pdo, &Iface, TRUE) == STATUS_SUCCESS && S.Bytes == 48);
    HOST_CHECK(Pi4Acquire(&S, &Pdo, &Iface, TRUE) == STATUS_INVALID_DEVICE_STATE && Maps == 3);
    memset(Buffer, 0x5a, sizeof(Buffer));
    memcpy(Original, Buffer, sizeof(Buffer));
    memcpy(Expected, Buffer, sizeof(Buffer));
    for (unsigned I = 0; I < sizeof(Src); ++I) Src[I] = (unsigned char)I;
    Rects[1].bottom = 4;
    HOST_CHECK(Pi4CopyDirty(&S, &P) == STATUS_INVALID_PARAMETER && !memcmp(Buffer, Original, sizeof(Buffer)));
    Rects[1].bottom = 1;
    P.NumMoves = 1;
    D3DKMT_MOVE_RECT Move = {{0, 0}, {2, 0, 3, 1}};
    P.pMoves = &Move;
    P.Pitch = -1;
    HOST_CHECK(Pi4CopyDirty(&S, &P) == STATUS_INVALID_PARAMETER);
    P.Pitch = 20;
    Rects[1].bottom = 4;
    HOST_CHECK(Pi4CopyDirty(&S, &P) == STATUS_INVALID_PARAMETER && !memcmp(Buffer, Original, sizeof(Buffer)));
    Rects[1].bottom = 1;
    HOST_CHECK(Pi4CopyDirty(&S, &P) == STATUS_SUCCESS);
    memcpy(Expected + 9, Src + 8, 4);
    P.NumMoves = 0;
    memcpy(Expected + 1, Src, 4);
    memcpy(Expected + 21, Src + 24, 8);
    memcpy(Expected + 37, Src + 44, 8);
    HOST_CHECK(!memcmp(Buffer, Expected, sizeof(Buffer)));
    HostPoolFailAfter = 0;
    HOST_CHECK(Pi4SetVisible(&S, FALSE) == STATUS_INSUFFICIENT_RESOURCES && !S.Hidden);
    HOST_CHECK(!memcmp(Buffer, Expected, sizeof(Buffer)));
    HOST_CHECK(Pi4SetVisible(&S, FALSE) == STATUS_SUCCESS && S.Hidden);
    for (unsigned Y = 0; Y < 3; ++Y) memset(Original + 1 + Y * 16, 0, 12);
    HOST_CHECK(!memcmp(Buffer, Original, sizeof(Buffer)));
    P.NumDirtyRects = 1;
    Rects[0] = (RECT){1,0,2,1};
    HOST_CHECK(Pi4CopyDirty(&S, &P) == STATUS_SUCCESS && !memcmp(Buffer, Original, sizeof(Buffer)));
    memcpy(Expected + 5, Src + 4, 4);
    HOST_CHECK(Pi4SetVisible(&S, TRUE) == STATUS_SUCCESS && !memcmp(Buffer, Expected, sizeof(Buffer)));
    HOST_CHECK(Pi4Release(&S, 3, &Out) == STATUS_NOT_SUPPORTED && !Out.Width && Unmaps == 1);
    HOST_CHECK(Pi4Release(&S, D3DDDI_ID_UNINITIALIZED, &Out) == STATUS_SUCCESS);
    HOST_CHECK(Out.AcpiId == 42 && Out.TargetId == 0 && Out.Pitch == 16 && Out.Height == 3 && Out.Width == 3 &&
           Out.PhysicAddress.QuadPart == Firmware.PhysicAddress.QuadPart && Out.ColorFormat == Firmware.ColorFormat);
    HOST_CHECK(!memcmp(Buffer, Original, sizeof(Buffer)) && !S.Pixels && !S.Bytes && Unmaps == 2);
    HOST_CHECK(Pi4CopyDirty(&S, &P) == STATUS_DEVICE_NOT_READY);
    Pi4Drop(&S);
    Firmware.PhysicAddress.QuadPart += 4096;
    Firmware.ColorFormat = D3DDDIFMT_A8R8G8B8;
    HOST_CHECK(Pi4Acquire(&S, &Pdo, &Iface, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(S.Mode.PhysicAddress.QuadPart == Firmware.PhysicAddress.QuadPart);
    HOST_CHECK(Pi4SetVisible(&S, FALSE) == STATUS_SUCCESS);
    Pi4Drop(&S);
    HOST_CHECK(!S.Hidden && Unmaps == 3);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
