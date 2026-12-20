/*
 * PROJECT:     LiberNT graphics host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise the firmware scanout transaction without a display device
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef int NTSTATUS, BOOLEAN;
typedef int32_t LONG;
typedef uint32_t ULONG, UINT;
typedef uint64_t ULONGLONG;
typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR;
typedef unsigned char *PUCHAR;
typedef void VOID, *PDEVICE_OBJECT;
typedef struct { int64_t QuadPart; } PHYSICAL_ADDRESS;
typedef struct {
    UINT Width, Height, Pitch, ColorFormat;
    PHYSICAL_ADDRESS PhysicAddress;
    UINT TargetId, AcpiId;
} DXGK_DISPLAY_INFORMATION, *PDXGK_DISPLAY_INFORMATION;
typedef struct {
    UINT Type;
    struct { struct { PHYSICAL_ADDRESS Start; UINT Length; } Memory; } u;
} RESOURCE, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct { UINT Count; RESOURCE PartialDescriptors[2]; } PARTIAL, *PCM_PARTIAL_RESOURCE_LIST;
typedef struct { UINT Count; struct { PARTIAL PartialResourceList; } List[1]; } RESOURCES;
typedef struct { void *PhysicalDeviceObject; RESOURCES *TranslatedResourceList; } DXGK_DEVICE_INFO;
typedef struct {
    void *DeviceHandle;
    NTSTATUS (*DxgkCbGetDeviceInformation)(void *, DXGK_DEVICE_INFO *);
    NTSTATUS (*DxgkCbAcquirePostDisplayOwnership)(void *, PDXGK_DISPLAY_INFORMATION);
} INTERFACE, *PDXGKRNL_INTERFACE;
typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct { struct { LONG x, y; } SourcePoint; RECT DestRect; } MOVE;
typedef struct {
    UINT VidPnSourceId, NumMoves, BytesPerPixel, NumDirtyRects;
    struct { UINT Value; } Flags;
    LONG Pitch;
    void *pSource;
    RECT *pDirtyRect;
    MOVE *pMoves;
} DXGKARG_PRESENT_DISPLAYONLY;

#define TRUE 1
#define FALSE 0
#define MAXLONGLONG INT64_MAX
#define MAXULONG_PTR UINTPTR_MAX
#define D3DDDI_ID_UNINITIALIZED UINT32_MAX
#define NT_SUCCESS(x) ((x) >= 0)
#define NT_ASSERT assert
#define RtlZeroMemory(p,n) memset(p,0,n)
#define RtlCopyMemory memcpy
#define KeMemoryBarrier() ((void)0)
enum { STATUS_SUCCESS, STATUS_INVALID_DEVICE_STATE = -10, STATUS_DEVICE_NOT_READY,
       STATUS_NOT_SUPPORTED, STATUS_DEVICE_CONFIGURATION_ERROR, STATUS_INSUFFICIENT_RESOURCES,
       STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE, STATUS_INVALID_PARAMETER };
enum { D3DDDIFMT_X8R8G8B8 = 22, D3DDDIFMT_A8R8G8B8 = 21, MmWriteCombined = 2,
       CmResourceTypeMemory = 3, PagedPool = 1 };
static RESOURCES Resources = {1, {{{2, {
    {CmResourceTypeMemory, {{{0xfe400000}, 0x6000}}},
    {CmResourceTypeMemory, {{{0xfe807000}, 0x100}}}
}}}}};
static DXGK_DEVICE_INFO Device = {&Resources, &Resources};
static DXGK_DISPLAY_INFORMATION Firmware = {3, 3, 16, D3DDDIFMT_X8R8G8B8, {0x12345000}, UINT32_MAX, 42};
static NTSTATUS AcquireStatus;
static unsigned Calls, Maps, Unmaps, FailMap, FailPool;
static unsigned char Buffer[50];

static NTSTATUS Info(void *DeviceHandle, DXGK_DEVICE_INFO *Out)
{
    assert(DeviceHandle == &Device);
    *Out = Device;
    return STATUS_SUCCESS;
}
static NTSTATUS Acquire(void *DeviceHandle, PDXGK_DISPLAY_INFORMATION Out)
{
    assert(DeviceHandle == &Device);
    ++Calls;
    *Out = Firmware;
    return AcquireStatus;
}
static PUCHAR MmMapIoSpace(PHYSICAL_ADDRESS Pa, SIZE_T Length, int Type)
{
    assert(Pa.QuadPart == Firmware.PhysicAddress.QuadPart && Type == MmWriteCombined && Length == 48);
    ++Maps;
    return FailMap ? NULL : Buffer + 1;
}
static void MmUnmapIoSpace(PUCHAR Va, SIZE_T Length)
{
    assert(Va == Buffer + 1 && Length == 48);
    ++Unmaps;
}
#define ExAllocatePoolWithTag(pool,bytes,tag) (FailPool ? NULL : malloc(bytes))
#define ExFreePoolWithTag(ptr,tag) free(ptr)
#include "../../../drivers/directx/rpi4v3d/display/scanout.h"

int main(void)
{
    INTERFACE Iface = {&Device, Info, Acquire};
    PI4_SCANOUT S = {0};
    DXGK_DISPLAY_INFORMATION Saved = Firmware, Out;
    unsigned char Src[60], Original[50], Expected[50];
    RECT Rects[2] = {{1,1,3,3}, {0,0,1,1}};
    DXGKARG_PRESENT_DISPLAYONLY P = {.BytesPerPixel=4, .NumDirtyRects=2, .Pitch=20, .pSource=Src, .pDirtyRect=Rects};

    assert(Pi4Acquire(&S, &Iface, &Iface, TRUE) == STATUS_DEVICE_CONFIGURATION_ERROR);
    Resources.List[0].PartialResourceList.Count = 1;
    assert(Pi4Acquire(&S, &Resources, &Iface, TRUE) == STATUS_DEVICE_CONFIGURATION_ERROR && !Calls);
    Resources.List[0].PartialResourceList.Count = 2;
    AcquireStatus = STATUS_NOT_SUPPORTED;
    assert(Pi4Acquire(&S, &Resources, &Iface, TRUE) == AcquireStatus && !Maps);
    AcquireStatus = STATUS_SUCCESS;
#define REJECT(field,value,status) do { Firmware.field = (value); \
    assert(Pi4Acquire(&S, &Resources, &Iface, TRUE) == (status) && !S.Pixels && !Maps); Firmware = Saved; } while (0)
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
    assert(Pi4Acquire(&S, &Resources, &Iface, TRUE) == STATUS_INSUFFICIENT_RESOURCES);
    assert(Pi4Release(&S, 0, &Out) == STATUS_DEVICE_NOT_READY && !Out.Width && !Unmaps);
    FailMap = 0;
    Resources.List[0].PartialResourceList.Count = 1;
    assert(Pi4Acquire(&S, &Resources, &Iface, FALSE) == STATUS_SUCCESS && S.Bytes == 48);
    Pi4Drop(&S);
    Resources.List[0].PartialResourceList.Count = 2;
    assert(Pi4Acquire(&S, &Resources, &Iface, TRUE) == STATUS_SUCCESS && S.Bytes == 48);
    assert(Pi4Acquire(&S, &Resources, &Iface, TRUE) == STATUS_INVALID_DEVICE_STATE && Maps == 3);
    memset(Buffer, 0x5a, sizeof(Buffer));
    memcpy(Original, Buffer, sizeof(Buffer));
    memcpy(Expected, Buffer, sizeof(Buffer));
    for (unsigned I = 0; I < sizeof(Src); ++I) Src[I] = (unsigned char)I;
    Rects[1].bottom = 4;
    assert(Pi4CopyDirty(&S, &P) == STATUS_INVALID_PARAMETER && !memcmp(Buffer, Original, sizeof(Buffer)));
    Rects[1].bottom = 1;
    P.NumMoves = 1;
    MOVE Move = {{0, 0}, {2, 0, 3, 1}};
    P.pMoves = &Move;
    P.Pitch = -1;
    assert(Pi4CopyDirty(&S, &P) == STATUS_INVALID_PARAMETER);
    P.Pitch = 20;
    Rects[1].bottom = 4;
    assert(Pi4CopyDirty(&S, &P) == STATUS_INVALID_PARAMETER && !memcmp(Buffer, Original, sizeof(Buffer)));
    Rects[1].bottom = 1;
    assert(Pi4CopyDirty(&S, &P) == STATUS_SUCCESS);
    memcpy(Expected + 9, Src + 8, 4);
    P.NumMoves = 0;
    memcpy(Expected + 1, Src, 4);
    memcpy(Expected + 21, Src + 24, 8);
    memcpy(Expected + 37, Src + 44, 8);
    assert(!memcmp(Buffer, Expected, sizeof(Buffer)));
    FailPool = 1;
    assert(Pi4SetVisible(&S, FALSE) == STATUS_INSUFFICIENT_RESOURCES && !S.Hidden);
    assert(!memcmp(Buffer, Expected, sizeof(Buffer)));
    FailPool = 0;
    assert(Pi4SetVisible(&S, FALSE) == STATUS_SUCCESS && S.Hidden);
    for (unsigned Y = 0; Y < 3; ++Y) memset(Original + 1 + Y * 16, 0, 12);
    assert(!memcmp(Buffer, Original, sizeof(Buffer)));
    P.NumDirtyRects = 1;
    Rects[0] = (RECT){1,0,2,1};
    assert(Pi4CopyDirty(&S, &P) == STATUS_SUCCESS && !memcmp(Buffer, Original, sizeof(Buffer)));
    memcpy(Expected + 5, Src + 4, 4);
    assert(Pi4SetVisible(&S, TRUE) == STATUS_SUCCESS && !memcmp(Buffer, Expected, sizeof(Buffer)));
    assert(Pi4Release(&S, 3, &Out) == STATUS_NOT_SUPPORTED && !Out.Width && Unmaps == 1);
    assert(Pi4Release(&S, D3DDDI_ID_UNINITIALIZED, &Out) == STATUS_SUCCESS);
    assert(Out.AcpiId == 42 && Out.TargetId == 0 && Out.Pitch == 16 && Out.Height == 3 && Out.Width == 3 &&
           Out.PhysicAddress.QuadPart == Firmware.PhysicAddress.QuadPart && Out.ColorFormat == Firmware.ColorFormat);
    assert(!memcmp(Buffer, Original, sizeof(Buffer)) && !S.Pixels && !S.Bytes && Unmaps == 2);
    assert(Pi4CopyDirty(&S, &P) == STATUS_DEVICE_NOT_READY);
    Pi4Drop(&S);
    Firmware.PhysicAddress.QuadPart += 4096;
    Firmware.ColorFormat = D3DDDIFMT_A8R8G8B8;
    assert(Pi4Acquire(&S, &Resources, &Iface, TRUE) == STATUS_SUCCESS);
    assert(S.Mode.PhysicAddress.QuadPart == Firmware.PhysicAddress.QuadPart);
    assert(Pi4SetVisible(&S, FALSE) == STATUS_SUCCESS);
    Pi4Drop(&S);
    assert(!S.Hidden && Unmaps == 3);
    return 0;
}
