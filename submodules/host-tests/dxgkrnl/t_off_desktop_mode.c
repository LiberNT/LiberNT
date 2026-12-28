/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every source of an adapter keeps listing its mode while it is off the desktop
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

#define SOURCES 3

static const D3DKMDT_2DREGION Size[SOURCES] = { { 1920, 1080 }, { 3840, 2160 }, { 1280, 1024 } };
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static BOOLEAN Connected[SOURCES];
static NTSTATUS RebuildStatus;
static ULONG Rebuilds;

static NTSTATUS APIENTRY
DriverCommit(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_COMMITVIDPN_CONST Args)
{
    return STATUS_SUCCESS;
}

/* A source without an output has no size, and one off the desktop has no output */
BOOLEAN
DxgkVidPnGetSourcePrimarySize(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, PULONG Width, PULONG Height)
{
    if (Source >= SOURCES || !Connected[Source] || (Adapter.OffDesktopSourceMask & (1 << Source)))
        return FALSE;
    *Width = Size[Source].cx;
    *Height = Size[Source].cy;
    return TRUE;
}

NTSTATUS DxgkVidPnRebuildForHotPlug(PDXGKRNL_ADAPTER a) { Rebuilds++; return RebuildStatus; }

/* The list of the adapter belongs to no source here */
VOID DxgkVidPnKeepOffDesktopModes(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { }
VOID DxgkVidPnForgetOffDesktopModes(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { }
BOOLEAN DxgkVidPnListsOffDesktopModes(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { return FALSE; }

NTSTATUS
DxgkVidPnQueryVideoModes(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, PVIDEO_MODE_INFORMATION Modes, ULONG Capacity,
                         PULONG Count, BOOLEAN CurrentOnly)
{
    return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;
}

static NTSTATUS
Control(ULONG Source, ULONG Code, PVOID Buffer, ULONG InputLength, ULONG OutputLength, PULONG_PTR Returned)
{
    DXGKP_SOURCE_DISPLAY Display;

    RtlZeroMemory(&Display, sizeof(Display));
    Display.Adapter = &Adapter;
    Display.VidPnSourceId = Source;
    return DxgkpSourceDisplayControl(&Display, Code, KernelMode, Buffer, InputLength, OutputLength, Returned);
}

static VOID
SetOnDesktop(ULONG Source, ULONG OnDesktop)
{
    ULONG Was = (Adapter.OffDesktopSourceMask & (1u << Source)) == 0, Buffer = OnDesktop;
    ULONG_PTR Returned;
    NTSTATUS Status = Control(Source, IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP, &Buffer, sizeof(Buffer), sizeof(Buffer), &Returned);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "source %u, on the desktop %u: 0x%08X", Source, OnDesktop, Status);
    HOST_CHECK_MSG(Returned == sizeof(Buffer) && Buffer == Was, "source %u was on the desktop: %u, returned %u", Source, Was, Buffer);
    Buffer = OnDesktop;
    Status = Control(Source, IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP, &Buffer, sizeof(Buffer), 0, &Returned);
    HOST_CHECK(Status == STATUS_SUCCESS && Returned == 0 && Buffer == OnDesktop);
}

static VOID
CheckModes(PCSTR When, ULONG Source, BOOLEAN Listed)
{
    VIDEO_MODE_INFORMATION Mode;
    VIDEO_NUM_MODES Modes;
    ULONG_PTR Returned;
    NTSTATUS Status;

    RtlFillMemory(&Modes, sizeof(Modes), 0xCC);
    RtlZeroMemory(&Mode, sizeof(Mode));
    Status = Control(Source, IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES, &Modes, 0, sizeof(Modes), &Returned);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Returned == sizeof(Modes), "%s, source %u: 0x%08X", When, Source, Status);
    HOST_CHECK_MSG(Modes.NumModes == Listed, "%s, source %u: %u modes, expected %u", When, Source, Modes.NumModes, Listed);
    Status = Control(Source, IOCTL_VIDEO_QUERY_AVAIL_MODES, &Mode, 0, sizeof(Mode), &Returned);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Returned == (Listed ? sizeof(Mode) : 0), "%s, source %u: 0x%08X with %u bytes", When, Source,
                   Status, (ULONG)Returned);
    if (Listed)
    {
        HOST_CHECK_MSG(Mode.VisScreenWidth == Size[Source].cx && Mode.VisScreenHeight == Size[Source].cy,
                       "%s, source %u: the mode is %ux%u", When, Source, Mode.VisScreenWidth, Mode.VisScreenHeight);
        HOST_CHECK(Mode.Length == sizeof(Mode) && Mode.BitsPerPlane == 32 && Mode.ModeIndex == 0);
    }
}

static VOID
CheckCurrentMode(PCSTR When, ULONG Source, NTSTATUS Expected)
{
    VIDEO_MODE_INFORMATION Mode;
    ULONG_PTR Returned;
    NTSTATUS Status = Control(Source, IOCTL_VIDEO_QUERY_CURRENT_MODE, &Mode, 0, sizeof(Mode), &Returned);

    HOST_CHECK_MSG(Status == Expected, "%s, source %u: the current mode returns 0x%08X", When, Source, Status);
}

static VOID
Start(VOID)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.MiniportContext = &Miniport;
    Adapter.NumberOfVideoPresentSources = SOURCES;
    Adapter.VidPnCommitted = TRUE;
    Adapter.VidPn = &Adapter;
    Miniport.InitData.s.DxgkDdiCommitVidPn = DriverCommit;
    Connected[0] = Connected[1] = TRUE;
    Connected[2] = FALSE;
    RebuildStatus = STATUS_SUCCESS;
    Rebuilds = 0;
}

int
main(void)
{
    ULONG Source, Other, Buffer;
    ULONG_PTR Returned;

    for (Source = 0; Source < 2; Source++)
    {
        Other = Source ^ 1;
        Start();
        CheckModes("on the desktop", Source, TRUE);
        SetOnDesktop(Source, FALSE);
        HOST_CHECK(Rebuilds == 1);
        CheckModes("off the desktop", Source, TRUE);
        CheckCurrentMode("off the desktop", Source, STATUS_DEVICE_NOT_READY);
        CheckModes("the other one is off", Other, TRUE);

        SetOnDesktop(Source, FALSE);
        CheckModes("switched off again", Source, TRUE);
        SetOnDesktop(Other, FALSE);
        CheckModes("both are off", Source, TRUE);
        CheckModes("both are off", Other, TRUE);
        SetOnDesktop(Other, TRUE);
        CheckModes("the other one is back", Source, TRUE);
        CheckModes("back", Other, TRUE);
        SetOnDesktop(Source, TRUE);
        CheckModes("both are back", Source, TRUE);
        CheckCurrentMode("both are back", Source, STATUS_SUCCESS);

        /* The mode was kept for the time off the desktop only */
        Connected[Source] = FALSE;
        CheckModes("back, without its monitor", Source, FALSE);
        SetOnDesktop(Source, FALSE);
        CheckModes("off the desktop without a monitor", Source, FALSE);
    }
    Start();
    CheckModes("never connected", 2, FALSE);
    SetOnDesktop(2, FALSE);
    CheckModes("never connected, off the desktop", 2, FALSE);

    /* The driver tells what the source was before even when the rebuild fails, and nothing about a source it lacks */
    Buffer = TRUE;
    HOST_CHECK(Control(SOURCES, IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP, &Buffer, sizeof(Buffer), sizeof(Buffer), &Returned) == STATUS_SUCCESS);
    HOST_CHECK(Returned == 0);
    return HOST_CHECK_DONE();
}
