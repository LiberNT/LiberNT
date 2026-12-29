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
static NTSTATUS RebuildStatus, VisibilityStatus;
static ULONG Rebuilds, Shown, Hidden, Forgotten;

static NTSTATUS APIENTRY
DriverCommit(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_COMMITVIDPN_CONST Args)
{
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
DriverSetVisibility(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SETVIDPNSOURCEVISIBILITY Args)
{
    if (Args->Visible)
        Shown++;
    else
        Hidden++;
    return VisibilityStatus;
}

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a) { return TRUE; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER a) { return TRUE; }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a) { }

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
VOID DxgkVidPnForgetOffDesktopModes(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { Forgotten++; }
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

/* The first source of an adapter is reached through the device of the adapter */
static NTSTATUS
FirstSourceControl(ULONG Code, KPROCESSOR_MODE Mode, PVOID Buffer, ULONG InputLength, ULONG OutputLength, PULONG_PTR Returned)
{
    static DXGKP_DISPLAY_BRIDGE Bridge;
    IO_STACK_LOCATION Stack = { 0 };
    IRP Irp = { 0 };
    NTSTATUS Status;

    ExInitializeRundownProtection(&Bridge.Rundown);
    Bridge.Adapter = &Adapter;
    Stack.Parameters.DeviceIoControl.IoControlCode = Code;
    Stack.Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Stack.Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    Irp.AssociatedIrp.SystemBuffer = Buffer;
    Irp.RequestorMode = Mode;
    Status = DxgkpDisplayDispatch(&Bridge, &Irp);
    HOST_CHECK(Status == Irp.IoStatus.Status);
    *Returned = Irp.IoStatus.Information;
    return Status;
}

static ULONG
IsOnDesktop(ULONG Source)
{
    ULONG OnDesktop = MAXULONG;
    ULONG_PTR Returned;
    NTSTATUS Status = Control(Source, IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP, &OnDesktop, 0, sizeof(OnDesktop), &Returned);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Returned == sizeof(OnDesktop), "source %u: 0x%08X", Source, Status);
    return OnDesktop;
}

static VOID
SetOnDesktop(ULONG Source, ULONG OnDesktop)
{
    ULONG Buffer = OnDesktop;
    ULONG_PTR Returned;
    NTSTATUS Status = Control(Source, IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP, &Buffer, sizeof(Buffer), sizeof(Buffer), &Returned);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "source %u, on the desktop %u: 0x%08X", Source, OnDesktop, Status);
    HOST_CHECK(Returned == 0 && Buffer == OnDesktop);
    HOST_CHECK_MSG(IsOnDesktop(Source) == OnDesktop, "source %u is not on the desktop %u", Source, OnDesktop);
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
    RebuildStatus = VisibilityStatus = STATUS_SUCCESS;
    Rebuilds = Forgotten = 0;
}

/* The first desktop switches its displays on. A source that waits for its first picture shows nothing before it. */
static VOID
TestFirstPicture(ULONG Source)
{
    Start();
    Miniport.InitData.s.DxgkDdiSetVidPnSourceVisibility = DriverSetVisibility;
    Shown = Hidden = 0;
    Adapter.DeferredVisibleSourceMask = 1 << Source;
    SetOnDesktop(Source, TRUE);
    HOST_CHECK_MSG(Shown == 0 && Rebuilds == 0, "source %u was shown before its first picture", Source);
    HOST_CHECK(Adapter.DeferredVisibleSourceMask == (1 << Source));

    SetOnDesktop(Source ^ 1, TRUE);
    HOST_CHECK(Shown == 1 && Adapter.DeferredVisibleSourceMask == (1 << Source));

    /* Going off ends the wait */
    RebuildStatus = STATUS_UNSUCCESSFUL;
    SetOnDesktop(Source, FALSE);
    HOST_CHECK(Hidden == 1 && Adapter.DeferredVisibleSourceMask == 0);
    SetOnDesktop(Source, TRUE);
    HOST_CHECK(Shown == 2);
    Miniport.InitData.s.DxgkDdiSetVidPnSourceVisibility = NULL;
}

/* A source that did not go on: the next rebuild, for example after a monitor event, still switches it on, and the caller that
 * gives up switches it off again. It lists its mode then as before. */
static VOID
TestFailedSwitch(ULONG Source)
{
    ULONG Buffer = TRUE, Round;
    ULONG_PTR Returned;

    for (Round = 0; Round < 2; Round++)
    {
        Start();
        Miniport.InitData.s.DxgkDdiSetVidPnSourceVisibility = DriverSetVisibility;
        SetOnDesktop(Source, FALSE);
        CheckModes("off the desktop", Source, TRUE);
        HOST_CHECK(IsOnDesktop(Source) == FALSE && IsOnDesktop(Source ^ 1) == TRUE);

        Forgotten = 0;
        RebuildStatus = STATUS_RETRY;
        VisibilityStatus = STATUS_UNSUCCESSFUL;
        /* Its output is not driven yet */
        Connected[Source] = FALSE;
        Buffer = TRUE;
        HOST_CHECK(Control(Source, IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP, &Buffer, sizeof(Buffer), 0, &Returned) == STATUS_UNSUCCESSFUL);
        HOST_CHECK_MSG(Forgotten == 0, "the modes of source %u are forgotten although it did not go on", Source);
        HOST_CHECK(IsOnDesktop(Source) == TRUE);
        CheckModes("not switched on yet", Source, FALSE);

        VisibilityStatus = STATUS_SUCCESS;
        if (Round == 0)
            RebuildStatus = STATUS_SUCCESS;
        SetOnDesktop(Source, FALSE);
        HOST_CHECK(IsOnDesktop(Source) == FALSE && IsOnDesktop(Source ^ 1) == TRUE);
        CheckModes("off again after a failure", Source, TRUE);
        CheckModes("off again after a failure", Source ^ 1, TRUE);
        Miniport.InitData.s.DxgkDdiSetVidPnSourceVisibility = NULL;
    }
}

/* Without a call that hides the picture, a rebuild that fails leaves the output as it was: the caller hears of it and tries again */
static VOID
TestFailedRebuild(ULONG Source)
{
    ULONG Buffer, On, i;
    ULONG_PTR Returned;

    for (On = 0; On < 2; On++)
    {
        Start();
        if (On)
            SetOnDesktop(Source, FALSE);
        Rebuilds = 0;
        RebuildStatus = STATUS_INSUFFICIENT_RESOURCES;
        for (i = 1; i <= 2; i++)
        {
            Buffer = On;
            HOST_CHECK_MSG(Control(Source, IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP, &Buffer, sizeof(Buffer), 0, &Returned) == STATUS_INSUFFICIENT_RESOURCES,
                           "source %u, on the desktop %u, try %u: the failure is not returned", Source, On, i);
            HOST_CHECK_MSG(Rebuilds == i, "source %u, on the desktop %u, try %u: %u rebuilds", Source, On, i, Rebuilds);
            HOST_CHECK_MSG(IsOnDesktop(Source) == !On, "source %u, on the desktop %u, try %u: the answer claims the change", Source, On, i);
            HOST_CHECK(IsOnDesktop(Source ^ 1) == TRUE);
            CheckModes("after a rebuild that failed", Source, TRUE);
        }
        RebuildStatus = STATUS_SUCCESS;
        SetOnDesktop(Source, On);
        HOST_CHECK(Rebuilds == 3);
        CheckModes("after a rebuild that worked", Source, TRUE);
    }
}

static VOID
TestFirstSource(VOID)
{
    ULONG Buffer, On;
    ULONG_PTR Returned;

    Start();
    for (On = 0; On < 2; On++)
    {
        Buffer = On;
        HOST_CHECK(FirstSourceControl(IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP, KernelMode, &Buffer, sizeof(Buffer), 0, &Returned) == STATUS_SUCCESS);
        HOST_CHECK(Returned == 0 && IsOnDesktop(0) == On && IsOnDesktop(1) == TRUE);
        Buffer = 2;
        HOST_CHECK(FirstSourceControl(IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP, KernelMode, &Buffer, 0, sizeof(Buffer), &Returned) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Returned == sizeof(Buffer) && Buffer == On, "the first source is %u, the answer %u in %u bytes", On, Buffer, (ULONG)Returned);
    }
    Buffer = 2;
    HOST_CHECK(FirstSourceControl(IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP, UserMode, &Buffer, 0, sizeof(Buffer), &Returned) == STATUS_ACCESS_DENIED);
    HOST_CHECK(Returned == 0 && Buffer == 2);
    HOST_CHECK(FirstSourceControl(IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP, KernelMode, &Buffer, 0, sizeof(Buffer) - 1, &Returned) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Returned == 0 && Buffer == 2);
    HOST_CHECK(FirstSourceControl(IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP, KernelMode, NULL, 0, sizeof(Buffer), &Returned) == STATUS_BUFFER_TOO_SMALL);
}

int
main(void)
{
    ULONG Source, Other, Buffer;
    ULONG_PTR Returned;

    TestFirstPicture(0);
    TestFirstPicture(1);
    for (Source = 0; Source < 2; Source++)
    {
        Other = Source ^ 1;
        Start();
        CheckModes("on the desktop", Source, TRUE);
        SetOnDesktop(Source, FALSE);
        HOST_CHECK(Rebuilds == 1 && Forgotten == 0);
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
        HOST_CHECK_MSG(Forgotten == 2, "the modes of two sources that went on are forgotten %u times", Forgotten);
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

    TestFailedSwitch(0);
    TestFailedSwitch(1);
    TestFailedRebuild(0);
    TestFailedRebuild(1);
    TestFirstSource();

    /* Nothing is known about a source that the adapter lacks */
    Buffer = 2;
    HOST_CHECK(Control(SOURCES, IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP, &Buffer, 0, sizeof(Buffer), &Returned) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Returned == 0 && Buffer == 2);
    HOST_CHECK(Control(0, IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP, &Buffer, 0, sizeof(Buffer) - 1, &Returned) == STATUS_BUFFER_TOO_SMALL);
    return HOST_CHECK_DONE();
}
