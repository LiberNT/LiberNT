/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A displayed flip buffer stays busy through window teardown until the replacement latches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <win32k.h>

static UCHAR Producer, Compositor;
static PVOID Caller;
PEPROCESS NTAPI IoGetCurrentProcess(VOID) { return (PEPROCESS)Caller; }
#include "subsystems/win/win32k/user/ntuser/composition.c"
#include <hostrt.h>

static WND Window, Desktop;
static THREADINFO Thread;
static PROCESSINFO Owner;
static KEVENT ReleaseEvent;
static POBJECT_TYPE EventType;
static union { DWM_FRAME_HEADER Header; UCHAR Bytes[DWM_FRAME_BYTES]; } Frame;

POBJECT_TYPE *ExEventObjectType = &EventType;
PMDEVOBJ gpmdev;
HDC ScreenDeviceContext;
HDC hSystemBM;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return Caller == &Producer ? &Owner : NULL; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
PWND FASTCALL UserGetWindowObject(HWND Handle) { return Handle == Window.head.h ? &Window : NULL; }
PWND FASTCALL co_GetDesktopWindow(PWND Wnd) { return &Desktop; }
PWND FASTCALL UserGetDesktopWindow(VOID) { return NULL; }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return &Desktop; }
VOID FASTCALL DceResetActiveDCEs(PWND Wnd) { HOST_CHECK(Wnd == &Window); }
VOID IntDCompositionOnWindowDestroy(PWND Wnd) { HOST_CHECK(Wnd == &Window); }

NTSTATUS WddmBridgeValidateSharedResourceOwner(const LUID *Adapter, ULONG Share)
{
    return Share == 1 && Caller == &Producer ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type,
                                         KPROCESSOR_MODE Mode, PVOID *Object, POBJECT_HANDLE_INFORMATION Info)
{
    if (Handle != &ReleaseEvent || Access != EVENT_MODIFY_STATE || Type != EventType)
        return STATUS_INVALID_HANDLE;
    ObReferenceObject(&ReleaseEvent);
    *Object = &ReleaseEvent;
    return STATUS_SUCCESS;
}

typedef enum { Unregister, WindowDestroyed, DisplayChange } RETIREMENT;
typedef enum { Release, Idle, IdleBefore, CompositorExit } ENDING;

static void TestRelease(RETIREMENT Reason, BOOL Delivered, BOOL Displayed, ENDING Ending)
{
    DWM_DX_SURFACE_EXCHANGE Exchange = {0};
    DWM_DX_PUBLICATION *Publication;
    NTSTATUS Status;
    LONG References = HostObjectReferences;
    ULONG Fetch;

    Caller = &Producer;
    g_DwmProcess = (PEPROCESS)&Compositor;
    g_DwmAttached = TRUE;
    g_RedirectHighWater = 1;
    g_RedirectWnds[0] = g_Redirects[0].Wnd = &Window;
    KeInitializeEvent(&ReleaseEvent, NotificationEvent, TRUE);
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_PUBLISH;
    Exchange.Window = (ULONG_PTR)Window.head.h;
    Exchange.GlobalShare = 1;
    Exchange.ReadyEvent = (ULONG_PTR)&ReleaseEvent;
    Exchange.Flags = DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP | (Displayed ? DWM_DX_PUBLISH_SCANOUT : 0);
    Exchange.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    Exchange.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    Exchange.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Exchange.Info.Width = Exchange.UpdateRect.right = Window.rcClient.right;
    Exchange.Info.Height = Exchange.UpdateRect.bottom = Window.rcClient.bottom;
    Exchange.Rotation = DWM_DX_ROTATION_IDENTITY;
    Status = IntCompositionDwmDxSurface(&Exchange);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "publish %#x", Status);
    if (!NT_SUCCESS(Status))
        return;
    HOST_CHECK(KeReadStateEvent(&ReleaseEvent) == 0);
    if (Delivered)
    {
        Caller = &Compositor;
        Publication = IntCompositionShownDxPublication(&g_Redirects[0]);
        HOST_CHECK(Publication != NULL);
        if (!Publication)
            return;
        Publication->Delivered = TRUE;
        Exchange.Action = DWM_DX_SURFACE_CONSUMED;
        HOST_CHECK(IntCompositionDwmDxSurface(&Exchange) == STATUS_SUCCESS);
        HOST_CHECK(KeReadStateEvent(&ReleaseEvent) == 0);
        if (Ending == IdleBefore)
        {
            Exchange.Action = DWM_DX_SURFACE_IDLE;
            HOST_CHECK(IntCompositionDwmDxSurface(&Exchange) == STATUS_SUCCESS);
            HOST_CHECK(KeReadStateEvent(&ReleaseEvent) == 0);
        }
        Caller = &Producer;
    }
    switch (Reason)
    {
        case Unregister:
            Exchange.Action = DWM_DX_SURFACE_UNREGISTER;
            HOST_CHECK(IntCompositionDwmDxSurface(&Exchange) == STATUS_SUCCESS);
            break;
        case WindowDestroyed:
            IntCompositionOnWindowDestroy(&Window);
            break;
        case DisplayChange:
            IntCompositionOnDisplayChangeBegin();
            g_DisplayChange = CompositionDisplayStable;
            HOST_CHECK(KeReadStateEvent(&ReleaseEvent) == 0);
            HOST_CHECK(IntCompositionCurrentDxPublication(&g_Redirects[0]) != NULL);
            Exchange.Action = DWM_DX_SURFACE_UNREGISTER;
            HOST_CHECK(IntCompositionDwmDxSurface(&Exchange) == STATUS_SUCCESS);
            break;
    }
    HOST_CHECK(KeReadStateEvent(&ReleaseEvent) == !Delivered);
    if (Delivered)
    {
        Caller = &Compositor;
        Frame.Header.Magic = DWM_FRAME_MAGIC;
        Frame.Header.BufBytes = sizeof(Frame.Bytes);
        for (Fetch = 0; Fetch < 2; ++Fetch)
        {
            BOOL Free = !Displayed || Ending == IdleBefore;

            /* No screen DC, so this GETFRAME cannot lead to a replacement flip. */
            Status = IntCompositionDwmGetFrame(&Frame);
            HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_READY, "GETFRAME %#x", Status);
            HOST_CHECK_MSG((KeReadStateEvent(&ReleaseEvent) != 0) == Free, "teardown %d, GETFRAME %u: the %s buffer is %s", Reason,
                           (unsigned)Fetch, Displayed ? "displayed" : "copied", Free ? "still busy" : "released");
        }
        if (Ending == CompositorExit)
        {
            IntCompositionOrphanDxPublications((PEPROCESS)&Compositor);
        }
        else
        {
            BOOL Held = Displayed && Ending != IdleBefore;

            Exchange.Action = Ending == Release ? DWM_DX_SURFACE_RELEASE : DWM_DX_SURFACE_IDLE;
            Status = IntCompositionDwmDxSurface(&Exchange);
            HOST_CHECK_MSG(Status == (Held ? STATUS_SUCCESS : STATUS_NOT_FOUND), "teardown %d, ending %d after replacement %#x",
                           Reason, Ending, Status);
        }
        HOST_CHECK(KeReadStateEvent(&ReleaseEvent) != 0);
    }
    HOST_CHECK(HostObjectReferences == References);
}

int main(void)
{
    ENDING Ending;

    Owner.peProcess = (PEPROCESS)&Producer;
    Thread.ppi = &Owner;
    Window.head.h = (HANDLE)&Window;
    Window.head.pti = &Thread;
    Window.spwndParent = &Desktop;
    Window.style = WS_VISIBLE | WS_POPUP;
    RECTL_vSetRect(&Window.rcWindow, 0, 0, 1920, 1080);
    Window.rcClient = Window.rcWindow;
    g_DwmProcess = (PEPROCESS)&Compositor;
    gbCompositionEnabled = g_DwmAttached = TRUE;
    TestRelease(Unregister, FALSE, TRUE, Release);
    for (Ending = Release; Ending <= CompositorExit; ++Ending)
    {
        TestRelease(Unregister, TRUE, TRUE, Ending);
        TestRelease(DisplayChange, TRUE, TRUE, Ending);
        TestRelease(WindowDestroyed, TRUE, TRUE, Ending);
    }
    TestRelease(Unregister, TRUE, FALSE, Release);
    TestRelease(DisplayChange, TRUE, FALSE, Release);
    TestRelease(WindowDestroyed, TRUE, FALSE, Release);
    return HOST_CHECK_DONE();
}
