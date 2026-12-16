/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify display mode refresh rate and EDID physical panel size reporting (LNT-75)
 * COPYRIGHT:   Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

static DXGKP_SOURCE_DISPLAY Display;
static DXGKRNL_ADAPTER Adapter;
static DXGK_CHILD_PDO_EXTENSION ChildPdo;
static BOOLEAN StubLive;
static ULONG StubWidth;
static ULONG StubHeight;
static NTSTATUS StubCurrentModeStatus;
static D3DKMT_DISPLAYMODE StubCurrentMode;
static NTSTATUS StubResolveTargetStatus;
static D3DDDI_VIDEO_PRESENT_TARGET_ID StubTargetId;

BOOLEAN
DxgkVidPnGetSourcePrimarySize(
    _In_ PDXGKRNL_ADAPTER a,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID Source,
    _Out_ PULONG Width,
    _Out_ PULONG Height)
{
    HOST_CHECK(a == &Adapter);
    HOST_CHECK(Source == Display.VidPnSourceId);
    *Width = StubWidth;
    *Height = StubHeight;
    return StubLive;
}

NTSTATUS
DxgkVidPnQueryVideoModes(
    _In_ PDXGKRNL_ADAPTER a,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_writes_opt_(Capacity) PVIDEO_MODE_INFORMATION Modes,
    _In_ ULONG Capacity,
    _Out_ PULONG Count,
    _In_ BOOLEAN CurrentOnly)
{
    (void)a;
    (void)VidPnSourceId;
    (void)Modes;
    (void)Capacity;
    (void)CurrentOnly;
    if (Count != NULL)
        *Count = 0;
    return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;
}

NTSTATUS
DxgkVidPnQueryCurrentDisplayMode(
    _In_ PDXGKRNL_ADAPTER a,
    _Inout_ D3DKMT_CURRENTDISPLAYMODE *pCurrentDisplayMode)
{
    HOST_CHECK(a == &Adapter);
    if (!NT_SUCCESS(StubCurrentModeStatus))
        return StubCurrentModeStatus;
    pCurrentDisplayMode->DisplayMode = StubCurrentMode;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidPnResolveTargetForSource(
    _In_ PDXGKRNL_ADAPTER a,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ D3DDDI_VIDEO_PRESENT_TARGET_ID *VidPnTargetId)
{
    HOST_CHECK(a == &Adapter);
    (void)VidPnSourceId;
    *VidPnTargetId = StubTargetId;
    return StubResolveTargetStatus;
}

static VOID
InitEdidHeader(_Out_writes_bytes_(128) UCHAR *Edid)
{
    static const UCHAR Header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };

    RtlZeroMemory(Edid, 128);
    RtlCopyMemory(Edid, Header, sizeof(Header));
}

static VOID
SetEdidDtd0Size(_Inout_updates_bytes_(128) UCHAR *Edid, _In_ ULONG WidthMm, _In_ ULONG HeightMm)
{
    /* Non-zero pixel clock marks bytes 54..71 as a Detailed Timing Descriptor. */
    Edid[54] = 0x02;
    Edid[55] = 0x3A;
    Edid[66] = (UCHAR)(WidthMm & 0xFF);
    Edid[67] = (UCHAR)(HeightMm & 0xFF);
    Edid[68] = (UCHAR)((((WidthMm >> 8) & 0x0F) << 4) | ((HeightMm >> 8) & 0x0F));
}

static IO_STATUS_BLOCK
SendSourceIoctl(_In_ ULONG Code, _Inout_ PVOID Buffer, _In_ ULONG OutputLength)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    IO_STATUS_BLOCK Result;

    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = 0;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    IoSetNextIrpStackLocation(Irp);
    Irp->RequestorMode = KernelMode;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    (VOID)DxgkpSourceDisplayDispatch(&Display, Irp);
    Result = Irp->IoStatus;
    IoFreeIrp(Irp);
    return Result;
}

static VOID
TestEdidPhysicalSizeCore(VOID)
{
    UCHAR Edid[128];
    ULONG WidthMm = 0, HeightMm = 0;

    /* 1. Invalid header rejected. */
    RtlZeroMemory(Edid, sizeof(Edid));
    Edid[21] = 60;
    Edid[22] = 34;
    HOST_CHECK(!DxgkDisplayCoreEdidPhysicalSize(Edid, &WidthMm, &HeightMm));

    /* 2. DTD0 millimetre precision (597x336 mm 27" panel, exercises upper 4-bit nibbles). */
    InitEdidHeader(Edid);
    Edid[21] = 60;
    Edid[22] = 34;
    SetEdidDtd0Size(Edid, 597, 336);
    HOST_CHECK(DxgkDisplayCoreEdidPhysicalSize(Edid, &WidthMm, &HeightMm));
    HOST_CHECK_MSG(WidthMm == 597 && HeightMm == 336, "DTD0 mm: got %ux%u", WidthMm, HeightMm);

    /* 3. Basic display parameters fallback (cm * 10) when DTD0 is absent. */
    InitEdidHeader(Edid);
    Edid[21] = 53;
    Edid[22] = 30;
    HOST_CHECK(DxgkDisplayCoreEdidPhysicalSize(Edid, &WidthMm, &HeightMm));
    HOST_CHECK_MSG(WidthMm == 530 && HeightMm == 300, "basic cm*10: got %ux%u", WidthMm, HeightMm);

    /* 4. EDID 1.4 aspect-ratio-only encoding (one byte zero) must not be treated as cm. */
    InitEdidHeader(Edid);
    Edid[21] = 79; /* 16:9 landscape aspect ratio */
    Edid[22] = 0;
    HOST_CHECK(!DxgkDisplayCoreEdidPhysicalSize(Edid, &WidthMm, &HeightMm));

    InitEdidHeader(Edid);
    Edid[21] = 0;
    Edid[22] = 79; /* 9:16 portrait aspect ratio */
    HOST_CHECK(!DxgkDisplayCoreEdidPhysicalSize(Edid, &WidthMm, &HeightMm));
}

static VOID
TestRefreshRateNormalization(VOID)
{
    HOST_CHECK(DxgkDisplayCoreNormalizeRefreshRate(144, 0, 0) == 144);
    HOST_CHECK(DxgkDisplayCoreNormalizeRefreshRate(0, 143855, 1000) == 144);
    HOST_CHECK(DxgkDisplayCoreNormalizeRefreshRate(0, 59940, 1000) == 60);
    HOST_CHECK(DxgkDisplayCoreNormalizeRefreshRate(0, 119880, 1000) == 120);
    HOST_CHECK(DxgkDisplayCoreNormalizeRefreshRate(0, 0, 0) == 60);
    HOST_CHECK(DxgkDisplayCoreNormalizeRefreshRate(0, 144000, 0) == 60);
}

static VOID
TestSourceDisplayModeQuery(VOID)
{
    VIDEO_MODE_INFORMATION ModeInfo;
    IO_STATUS_BLOCK Result;

    KeInitializeMutex(&Display.Mutex, 0);
    KeInitializeSpinLock(&Adapter.ChildListLock);
    InitializeListHead(&Adapter.ChildListHead);

    Display.Adapter = &Adapter;
    Display.VidPnSourceId = 1;
    StubLive = TRUE;
    StubWidth = 2560;
    StubHeight = 1440;

    /* Pinned 165 Hz mode + 597x336 mm monitor EDID on target 2. */
    RtlZeroMemory(&ChildPdo, sizeof(ChildPdo));
    ChildPdo.Present = TRUE;
    ChildPdo.Descriptor.ChildUid = 2;
    ChildPdo.EdidValid = TRUE;
    InitEdidHeader(ChildPdo.Edid);
    SetEdidDtd0Size(ChildPdo.Edid, 597, 336);
    InsertTailList(&Adapter.ChildListHead, &ChildPdo.ListEntry);

    RtlZeroMemory(&StubCurrentMode, sizeof(StubCurrentMode));
    StubCurrentMode.Width = 2560;
    StubCurrentMode.Height = 1440;
    StubCurrentMode.IntegerRefreshRate = 165;
    StubCurrentModeStatus = STATUS_SUCCESS;
    StubResolveTargetStatus = STATUS_SUCCESS;
    StubTargetId = 2;

    Result = SendSourceIoctl(IOCTL_VIDEO_QUERY_CURRENT_MODE, &ModeInfo, sizeof(ModeInfo));
    HOST_CHECK(Result.Status == STATUS_SUCCESS && Result.Information == sizeof(ModeInfo));
    HOST_CHECK_MSG(ModeInfo.Frequency == 165, "expected 165 Hz, got %u", ModeInfo.Frequency);
    HOST_CHECK_MSG(ModeInfo.XMillimeter == 597 && ModeInfo.YMillimeter == 336,
                   "expected 597x336 mm, got %ux%u", ModeInfo.XMillimeter, ModeInfo.YMillimeter);

    /* Fallback when no pinned mode or EDID is present: 60 Hz, 320x240 mm. */
    ChildPdo.EdidValid = FALSE;
    StubCurrentModeStatus = STATUS_GRAPHICS_SOURCE_NOT_IN_TOPOLOGY;
    StubResolveTargetStatus = STATUS_GRAPHICS_SOURCE_NOT_IN_TOPOLOGY;

    Result = SendSourceIoctl(IOCTL_VIDEO_QUERY_CURRENT_MODE, &ModeInfo, sizeof(ModeInfo));
    HOST_CHECK(Result.Status == STATUS_SUCCESS && Result.Information == sizeof(ModeInfo));
    HOST_CHECK(ModeInfo.Frequency == 60);
    HOST_CHECK(ModeInfo.XMillimeter == 320 && ModeInfo.YMillimeter == 240);
}

int
main(void)
{
    TestEdidPhysicalSizeCore();
    TestRefreshRateNormalization();
    TestSourceDisplayModeQuery();
    return HOST_CHECK_DONE();
}
