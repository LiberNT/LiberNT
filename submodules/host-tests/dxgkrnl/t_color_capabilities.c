/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The color capabilities a display device reports from the EDID of its monitor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

#define MONITOR_TARGET 7

static DXGKRNL_ADAPTER Adapter;
static DXGK_CHILD_PDO_EXTENSION Child;
static DXGKP_DISPLAY_BRIDGE Bridge;
static DXGKP_SOURCE_DISPLAY Display;
static NTSTATUS ResolveStatus;
static D3DDDI_VIDEO_PRESENT_SOURCE_ID AskedSource;

/* Red 0.680 0.320, green 0.265 0.690, blue 0.150 0.060, white 0.3127 0.3290, in the 1/1024 of the EDID */
static const USHORT Chromaticity[8] = { 696, 328, 271, 707, 154, 61, 320, 337 };

/* The same coordinates times 10000, to the nearest */
static const LONG Expected[8] = { 6797, 3203, 2646, 6904, 1504, 596, 3125, 3291 };

NTSTATUS
DxgkVidPnResolveTargetForSource(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, D3DDDI_VIDEO_PRESENT_TARGET_ID *Target)
{
    HOST_CHECK(a == &Adapter);
    AskedSource = Source;
    *Target = NT_SUCCESS(ResolveStatus) ? MONITOR_TARGET : D3DDDI_ID_UNINITIALIZED;
    return ResolveStatus;
}

BOOLEAN
DxgkVidPnGetSourcePrimarySize(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, PULONG Width, PULONG Height)
{
    return FALSE;
}

static UCHAR
LowBits(ULONG First)
{
    return (UCHAR)(((Chromaticity[First] & 3) << 6) | ((Chromaticity[First + 1] & 3) << 4) |
                   ((Chromaticity[First + 2] & 3) << 2) | (Chromaticity[First + 3] & 3));
}

static VOID
SetEdid(UCHAR Revision, UCHAR Input, UCHAR Gamma, UCHAR Features)
{
    static const UCHAR Header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    UCHAR *Edid = Child.Edid;
    ULONG Index;

    RtlZeroMemory(Edid, sizeof(Child.Edid));
    RtlCopyMemory(Edid, Header, sizeof(Header));
    Edid[18] = 1;
    Edid[19] = Revision;
    Edid[20] = Input;
    Edid[23] = Gamma;
    Edid[24] = Features;
    Edid[25] = LowBits(0);
    Edid[26] = LowBits(4);
    for (Index = 0; Index < 8; Index++)
        Edid[27 + Index] = (UCHAR)(Chromaticity[Index] >> 2);
    Child.EdidValid = TRUE;
    Child.EdidExtensionCount = 0;
}

static PIRP
NewRequest(PVOID Buffer, ULONG OutputLength)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_VIDEO_QUERY_COLOR_CAPABILITIES;
    Stack->Parameters.DeviceIoControl.InputBufferLength = 0;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    IoSetNextIrpStackLocation(Irp);
    Irp->RequestorMode = KernelMode;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    return Irp;
}

static IO_STATUS_BLOCK
Query(BOOLEAN Primary, PVOID Buffer, ULONG OutputLength)
{
    ULONG Completed = HostCompletedIrps;
    PIRP Irp = NewRequest(Buffer, OutputLength);
    IO_STATUS_BLOCK Result;
    NTSTATUS Status;

    AskedSource = D3DDDI_ID_UNINITIALIZED;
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
CheckReported(BOOLEAN Primary, ULONG Flags, LONG Gamma)
{
    VIDEO_COLOR_CAPABILITIES Capabilities;
    IO_STATUS_BLOCK Result;
    const char *Device = Primary ? "the primary" : "a source";

    RtlFillMemory(&Capabilities, sizeof(Capabilities), 0xCC);
    Result = Query(Primary, &Capabilities, sizeof(Capabilities));
    HOST_CHECK_MSG(Result.Status == STATUS_SUCCESS, "%s reports the colors of its monitor: 0x%08X", Device, Result.Status);
    HOST_CHECK_MSG(Result.Information == sizeof(Capabilities), "%s returns %u bytes", Device, (ULONG)Result.Information);
    HOST_CHECK_MSG(AskedSource == (Primary ? 0 : Display.VidPnSourceId), "%s asks for the target of source %u", Device, AskedSource);
    if (!NT_SUCCESS(Result.Status))
        return;

    HOST_CHECK(Capabilities.Length == sizeof(Capabilities));
    HOST_CHECK_MSG(Capabilities.AttributeFlags == Flags, "%s: flags %#x, expected %#x", Device, Capabilities.AttributeFlags, Flags);
    HOST_CHECK(Capabilities.RedPhosphoreDecay == 0);
    HOST_CHECK(Capabilities.GreenPhosphoreDecay == 0);
    HOST_CHECK(Capabilities.BluePhosphoreDecay == 0);
    HOST_CHECK_MSG(Capabilities.RedChromaticity_x == Expected[0], "red x %d", Capabilities.RedChromaticity_x);
    HOST_CHECK_MSG(Capabilities.RedChromaticity_y == Expected[1], "red y %d", Capabilities.RedChromaticity_y);
    HOST_CHECK_MSG(Capabilities.GreenChromaticity_x == Expected[2], "green x %d", Capabilities.GreenChromaticity_x);
    HOST_CHECK_MSG(Capabilities.GreenChromaticity_y == Expected[3], "green y %d", Capabilities.GreenChromaticity_y);
    HOST_CHECK_MSG(Capabilities.BlueChromaticity_x == Expected[4], "blue x %d", Capabilities.BlueChromaticity_x);
    HOST_CHECK_MSG(Capabilities.BlueChromaticity_y == Expected[5], "blue y %d", Capabilities.BlueChromaticity_y);
    HOST_CHECK_MSG(Capabilities.WhiteChromaticity_x == Expected[6], "white x %d", Capabilities.WhiteChromaticity_x);
    HOST_CHECK_MSG(Capabilities.WhiteChromaticity_y == Expected[7], "white y %d", Capabilities.WhiteChromaticity_y);
    HOST_CHECK_MSG(Capabilities.WhiteChromaticity_Y == 10000, "white luminance %d", Capabilities.WhiteChromaticity_Y);
    HOST_CHECK_MSG(Capabilities.WhiteGamma == Gamma, "%s: white gamma %d, expected %d", Device, Capabilities.WhiteGamma, Gamma);
    HOST_CHECK(Capabilities.RedGamma == Gamma);
    HOST_CHECK(Capabilities.GreenGamma == Gamma);
    HOST_CHECK(Capabilities.BlueGamma == Gamma);
}

static VOID
CheckRefused(BOOLEAN Primary, ULONG OutputLength, NTSTATUS Expected, const char *Why)
{
    VIDEO_COLOR_CAPABILITIES Capabilities;
    IO_STATUS_BLOCK Result;

    Result = Query(Primary, OutputLength != 0 ? &Capabilities : NULL, OutputLength);
    HOST_CHECK_MSG(Result.Status == Expected, "%s (%s): 0x%08X, expected 0x%08X", Why, Primary ? "primary" : "source",
                   Result.Status, Expected);
    HOST_CHECK_MSG(Result.Information == 0, "%s returns %u bytes", Why, (ULONG)Result.Information);
}

static VOID
CheckDevice(BOOLEAN Primary)
{
    /* EDID 1.4, digital: every color encoding is RGB at least */
    SetEdid(4, 0x80, 120, 0x00);
    CheckReported(Primary, VIDEO_DEVICE_COLOR, 22000);
    SetEdid(4, 0x80, 140, 0x18);
    CheckReported(Primary, VIDEO_DEVICE_COLOR, 24000);

    /* EDID 1.3: display type 00 is monochrome, 01 RGB color, 10 non-RGB color */
    SetEdid(3, 0x80, 120, 0x00);
    CheckReported(Primary, 0, 22000);
    SetEdid(3, 0x00, 120, 0x08);
    CheckReported(Primary, VIDEO_DEVICE_COLOR, 22000);
    SetEdid(3, 0x00, 120, 0x10);
    CheckReported(Primary, VIDEO_DEVICE_COLOR, 22000);

    /* A gamma byte of 0xFF states no gamma in the base block */
    SetEdid(4, 0x80, 0xFF, 0x00);
    CheckReported(Primary, VIDEO_DEVICE_COLOR, 0);

    SetEdid(4, 0x80, 120, 0x00);
    CheckRefused(Primary, sizeof(VIDEO_COLOR_CAPABILITIES) - 1, STATUS_BUFFER_TOO_SMALL, "a short buffer");
    CheckRefused(Primary, 0, STATUS_BUFFER_TOO_SMALL, "no buffer");

    Child.EdidValid = FALSE;
    CheckRefused(Primary, sizeof(VIDEO_COLOR_CAPABILITIES), STATUS_NOT_SUPPORTED, "a monitor without an EDID");
    Child.EdidValid = TRUE;

    Child.Present = FALSE;
    CheckRefused(Primary, sizeof(VIDEO_COLOR_CAPABILITIES), STATUS_NOT_SUPPORTED, "a monitor that left");
    Child.Present = TRUE;

    Child.Descriptor.ChildUid = MONITOR_TARGET + 1;
    CheckRefused(Primary, sizeof(VIDEO_COLOR_CAPABILITIES), STATUS_NOT_SUPPORTED, "a monitor on another target");
    Child.Descriptor.ChildUid = MONITOR_TARGET;

    ResolveStatus = STATUS_GRAPHICS_SOURCE_NOT_IN_TOPOLOGY;
    CheckRefused(Primary, sizeof(VIDEO_COLOR_CAPABILITIES), STATUS_NOT_SUPPORTED, "a source on no target");
    ResolveStatus = STATUS_SUCCESS;
}

int
main(void)
{
    KeInitializeSpinLock(&Adapter.ChildListLock);
    InitializeListHead(&Adapter.ChildListHead);
    Child.Present = TRUE;
    Child.Descriptor.ChildUid = MONITOR_TARGET;
    InsertTailList(&Adapter.ChildListHead, &Child.ListEntry);

    Bridge.Adapter = &Adapter;
    ExInitializeRundownProtection(&Bridge.Rundown);
    KeInitializeMutex(&Display.Mutex, 0);
    Display.Adapter = &Adapter;
    Display.VidPnSourceId = 1;
    ResolveStatus = STATUS_SUCCESS;

    CheckDevice(TRUE);
    CheckDevice(FALSE);
    return HOST_CHECK_DONE();
}
