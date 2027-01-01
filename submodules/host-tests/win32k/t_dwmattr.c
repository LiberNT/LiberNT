/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Blur behind and shape of a window: validation, region capture, frame rectangles, background effects, teardown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/dwmattr.c"
#include <hostrt.h>
#include <string.h>
#include "flipcalls.h"

#define REGION_A ((ULONGLONG)0x2004)
#define REGION_EMPTY ((ULONGLONG)0x2008)
#define REGION_BAD ((ULONGLONG)0x200C)

static W32K_COMPOSE_SESSION State;
static LONG LockDepth;
static LONG DamageLocks;
static LONG RegionLocks;
static ULONG RegionRefs;
static BOOLEAN RegionUnderUserLock;
static ULONG Wakes;
static int AppProcessObject, DwmProcessObject;
static W32K_PROCESS AppProcess, DwmProcess;
static W32K_THREAD AppThread, DwmThread;
static W32K_WINDOW DesktopWindow, Top, Child, Popup, DwmWindow;
static PW32K_WINDOW AllWindows[] = { &DesktopWindow, &Top, &Child, &Popup, &DwmWindow };
static W32K_REDIRECTION RTop, RPopup;
static ULONG EntryCalls;
static BOOLEAN EntryFails;
static ULONG_PTR BackgroundEffect;
static ULONG PropertyCalls;
static W32K_REGION RegionA, RegionEmpty;
static RECT RegionARects[3];
static RECTL BlurRects[DWM_MAX_BLUR_RECTS];
static RECTL ShapeRects[DWM_MAX_SHAPE_RECTS];
static W32K_RGN WindowShape;
static RECT WindowShapeRects[4];

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &State; }

VOID NTAPI W32kEnterUserExclusive(VOID)
{
    HOST_CHECK_MSG(LockDepth == 0, "the user lock is taken twice");
    HOST_CHECK_MSG(RegionLocks == 0, "the user lock is taken under the region lock");
    LockDepth++;
}

VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth == 1, "the user lock is released while not held");
    LockDepth--;
}

VOID W32kLockDamage(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State);
    HOST_CHECK(LockDepth == 1 && DamageLocks == 0);
    DamageLocks++;
}

VOID W32kUnlockDamage(PW32K_COMPOSE_SESSION Session)
{
    HOST_CHECK(Session == &State);
    HOST_CHECK(DamageLocks == 1);
    DamageLocks--;
}

static BOOLEAN ExpectFull = TRUE;

VOID W32kAddDamageLocked(PW32K_COMPOSE_SESSION Session, const RECTL *Rect, BOOLEAN Full)
{
    HOST_CHECK(Session == &State);
    HOST_CHECK_MSG(DamageLocks == 1, "the compositor is woken without the damage lock");
    HOST_CHECK(Rect == NULL);
    HOST_CHECK_MSG(Full == ExpectFull, "%s", Full ? "a window's own look redraws the whole screen" :
                   "a blur request leaves the rest of the screen");
    Wakes++;
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    ULONG Index;

    HOST_CHECK(LockDepth == 1);
    for (Index = 0; Index < ARRAYSIZE(AllWindows); Index++)
    {
        if (AllWindows[Index]->Header.Handle == (HANDLE)Handle)
            return (AllWindows[Index]->Flags & W32K_WINDOW_KERNEL_DESTROYED) ? NULL : AllWindows[Index];
    }
    return NULL;
}

VOID W32kWakeForChildFrames(PW32K_COMPOSE_SESSION State, PW32K_WINDOW Window) { (VOID)State; HOST_CHECK(Window->Redirection == NULL); }

PW32K_WINDOW W32kRedirectionTopLevel(PW32K_WINDOW Window)
{
    PW32K_WINDOW Current;

    if (Window->Flags & W32K_WINDOW_DESKTOP)
        return NULL;
    for (Current = Window; Current->Parent != NULL; Current = Current->Parent)
    {
        if (Current->Parent->Flags & W32K_WINDOW_DESKTOP)
            return Current;
    }
    return NULL;
}

BOOLEAN W32kIsComposedTopLevel(PW32K_WINDOW TopLevel)
{
    return State.Compositor != NULL && !(TopLevel->Flags & W32K_WINDOW_KERNEL_DESTROYED) &&
           TopLevel->Thread->Process->Process != State.Compositor;
}

PW32K_REDIRECTION W32kGetCompositionEntry(PW32K_WINDOW TopLevel)
{
    PW32K_REDIRECTION Redirection = TopLevel == &Top ? &RTop : &RPopup;

    HOST_CHECK(LockDepth == 1);
    HOST_CHECK_MSG((TopLevel == &Top || TopLevel == &Popup) && W32kIsComposedTopLevel(TopLevel),
                   "an entry is made for a window not composed");
    EntryCalls++;
    if (EntryFails)
        return NULL;
    if (TopLevel->Redirection == NULL)
    {
        RtlZeroMemory(Redirection, sizeof(*Redirection));
        Redirection->Window = TopLevel;
        Redirection->SurfaceId = TopLevel == &Top ? 4 : 5;
        InsertTailList(&State.Redirections, &Redirection->Link);
        State.Surfaces[Redirection->SurfaceId] = Redirection;
        TopLevel->Redirection = Redirection;
    }
    return TopLevel->Redirection;
}

static BOOLEAN SameName(PCWSTR First, PCWSTR Second)
{
    while (*First != UNICODE_NULL && *First == *Second)
    {
        First++;
        Second++;
    }
    return *First == *Second;
}

HANDLE W32kGetPropertyByName(PW32K_WINDOW Window, PCWSTR Name)
{
    HOST_CHECK_MSG(LockDepth == 1, "a window property is read without the user lock");
    HOST_CHECK(SameName(Name, DWM_PROP_BACKGROUND_EFFECT));
    PropertyCalls++;
    return Window == &Top ? (HANDLE)BackgroundEffect : NULL;
}

PW32K_REGION NTAPI W32kReferenceRegion(HRGN Handle)
{
    RegionUnderUserLock |= LockDepth != 0;
    if (Handle == (HRGN)(ULONG_PTR)REGION_A)
    {
        RegionRefs++;
        return &RegionA;
    }
    if (Handle == (HRGN)(ULONG_PTR)REGION_EMPTY)
    {
        RegionRefs++;
        return &RegionEmpty;
    }
    return NULL;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    HOST_CHECK(Object == &RegionA || Object == &RegionEmpty);
    HOST_CHECK_MSG(RegionLocks == 0, "a region is released with the region lock held");
    HOST_CHECK_MSG(RegionRefs > 0, "a region is released once too often");
    RegionRefs--;
}

VOID NTAPI W32kLockRegions(VOID)
{
    HOST_CHECK(RegionLocks == 0);
    RegionLocks++;
}

VOID NTAPI W32kUnlockRegions(VOID)
{
    HOST_CHECK(RegionLocks == 1);
    RegionLocks--;
}

const RECT *NTAPI W32kRgnRects(const W32K_RGN *Rgn)
{
    if (Rgn == &RegionA.Rgn || Rgn == &RegionEmpty.Rgn)
        HOST_CHECK_MSG(RegionLocks == 1, "the rectangles of a region are read without the region lock");
    else
        HOST_CHECK_MSG(LockDepth == 1, "the rectangles of a window region are read without the user lock");
    HOST_CHECK(Rgn->Count != 0);
    return Rgn->Count == 1 ? &Rgn->Inline : Rgn->Rects;
}

static VOID SetRect4(PRECT Rect, LONG Left, LONG TopEdge, LONG Right, LONG Bottom)
{
    Rect->left = Left;
    Rect->top = TopEdge;
    Rect->right = Right;
    Rect->bottom = Bottom;
}

static BOOLEAN RectIs(const RECTL *Rect, LONG Left, LONG TopEdge, LONG Right, LONG Bottom)
{
    return Rect->left == Left && Rect->top == TopEdge && Rect->right == Right && Rect->bottom == Bottom;
}

static DWM_BLUR_REQUEST Blur(PW32K_WINDOW Window, ULONG Flags, ULONGLONG Region, ULONG Enable, ULONG Transition)
{
    DWM_BLUR_REQUEST Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.StructSize = sizeof(Request);
    Request.Flags = Flags;
    Request.Window = Window != NULL ? (ULONGLONG)(ULONG_PTR)Window->Header.Handle : 0;
    Request.Region = Region;
    Request.Enable = Enable;
    Request.TransitionOnMaximized = Transition;
    return Request;
}

static NTSTATUS Send(PDWM_BLUR_REQUEST Request)
{
    NTSTATUS Status = W32kDwmSetBlurRequest(Request);

    HOST_CHECK_MSG(LockDepth == 0 && DamageLocks == 0 && RegionLocks == 0, "a blur request returns with a lock held");
    HOST_CHECK_MSG(RegionRefs == 0, "a blur request keeps its region");
    return Status;
}

static NTSTATUS SetBlur(PW32K_WINDOW Window, ULONG Flags, ULONGLONG Region, ULONG Enable, ULONG Transition)
{
    DWM_BLUR_REQUEST Request = Blur(Window, Flags, Region, Enable, Transition);

    return Send(&Request);
}

static VOID CheckRefused(PDWM_BLUR_REQUEST Request, NTSTATUS Expected, const char *What)
{
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    W32K_DWM_BLUR Saved = RTop.Blur;
    ULONG SavedWakes = Wakes;
    NTSTATUS Status = Send(Request);

    HOST_CHECK_MSG(Status == Expected, "%s: %08lx instead of %08lx", What, (unsigned long)Status, (unsigned long)Expected);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Outstanding, "%s: a refused request leaks its region copy", What);
    HOST_CHECK_MSG(RtlEqualMemory(&Saved, &RTop.Blur, sizeof(Saved)), "%s: a refused request changes the blur", What);
    HOST_CHECK_MSG(Wakes == SavedWakes, "%s: a refused request wakes the compositor", What);
}

static VOID Fill(PW32K_REDIRECTION Redirection, PDWM_WIN Out, PULONG Count)
{
    RtlZeroMemory(Out, sizeof(*Out));
    Out->BlurFlags = MAXULONG;
    Out->BlurRectBase = MAXULONG;
    Out->BlurRectCount = MAXULONG;
    Out->ProgressiveBlur = MAXULONG;
    W32kEnterUserExclusive();
    W32kFillFrameBlur(Redirection, Out, BlurRects, Count);
    W32kLeaveUser();
}

static VOID TestRequest(VOID)
{
    DWM_BLUR_REQUEST Request;

    Request = Blur(&Top, DWM_BLUR_REQUEST_ENABLE, 0, 1, 0);
    Request.StructSize--;
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "short request");
    Request = Blur(&Top, 0, 0, 1, 0);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "no flags");
    Request = Blur(&Top, DWM_BLUR_REQUEST_ENABLE | 8, 0, 1, 0);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "unknown flag");
    Request = Blur(NULL, DWM_BLUR_REQUEST_ENABLE, 0, 1, 0);
    CheckRefused(&Request, STATUS_INVALID_PARAMETER, "no window");
    HOST_CHECK_MSG(EntryCalls == 0, "a malformed request reaches the window");

    Request = Blur(&Top, DWM_BLUR_REQUEST_REGION, REGION_BAD, 0, 0);
    CheckRefused(&Request, STATUS_INVALID_HANDLE, "bad region");
    HOST_CHECK_MSG(EntryCalls == 0, "a request with a bad region reaches the window");

    State.Compositor = NULL;
    Request = Blur(&Top, DWM_BLUR_REQUEST_ENABLE | DWM_BLUR_REQUEST_REGION, REGION_A, 1, 0);
    CheckRefused(&Request, STATUS_DEVICE_NOT_READY, "no compositor");
    State.Compositor = (PEPROCESS)&DwmProcessObject;
    HOST_CHECK_MSG(!RegionUnderUserLock, "the blur region is captured under the user lock");

    Request = Blur(&Top, DWM_BLUR_REQUEST_ENABLE, 0, 1, 0);
    Request.Window = 0x1FFE;
    CheckRefused(&Request, STATUS_INVALID_HANDLE, "unknown window");
    Top.Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    Request = Blur(&Top, DWM_BLUR_REQUEST_ENABLE, 0, 1, 0);
    CheckRefused(&Request, STATUS_INVALID_HANDLE, "destroyed window");
    Top.Flags &= ~W32K_WINDOW_KERNEL_DESTROYED;

    Request = Blur(&Child, DWM_BLUR_REQUEST_ENABLE | DWM_BLUR_REQUEST_REGION, REGION_A, 1, 0);
    CheckRefused(&Request, STATUS_SUCCESS, "child window");
    Request = Blur(&DesktopWindow, DWM_BLUR_REQUEST_ENABLE, 0, 1, 0);
    CheckRefused(&Request, STATUS_SUCCESS, "desktop window");
    Request = Blur(&DwmWindow, DWM_BLUR_REQUEST_ENABLE, 0, 1, 0);
    CheckRefused(&Request, STATUS_SUCCESS, "compositor window");
    HOST_CHECK_MSG(EntryCalls == 0 && Top.Redirection == NULL, "a window that is not composed gets an entry");

    EntryFails = TRUE;
    Request = Blur(&Top, DWM_BLUR_REQUEST_ENABLE | DWM_BLUR_REQUEST_REGION, REGION_A, 1, 0);
    CheckRefused(&Request, STATUS_INSUFFICIENT_RESOURCES, "no entry");
    EntryFails = FALSE;
    HOST_CHECK(EntryCalls == 1);
    EntryCalls = 0;
}

static VOID TestState(VOID)
{
    ULONG Allocations;
    ULONG Frees;

    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_ENABLE, 0, 1, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Top.Redirection == &RTop && EntryCalls == 1, "blur behind does not make the window's entry");
    HOST_CHECK(RTop.Blur.Flags == DWM_BLUR_ENABLE && !RTop.Blur.Region && RTop.Blur.Count == 0 && RTop.Blur.Rects == NULL);
    HOST_CHECK_MSG(Wakes == 1 && RTop.WholeDamaged, "a blur change does not redraw the window");

    RTop.WholeDamaged = FALSE;
    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_TRANSITION, 0, 0, 1) == STATUS_SUCCESS);
    HOST_CHECK_MSG(RTop.Blur.Flags == (DWM_BLUR_ENABLE | DWM_BLUR_TRANSITION_ON_MAXIMIZED),
                   "a transition change alone changes the enable state");
    HOST_CHECK(Wakes == 2 && RTop.WholeDamaged);

    Allocations = HostPoolAllocations;
    Frees = HostPoolFrees;
    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_REGION, REGION_A, 0, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(RTop.Blur.Flags == (DWM_BLUR_ENABLE | DWM_BLUR_TRANSITION_ON_MAXIMIZED),
                   "a region change alone changes the enable state");
    HOST_CHECK(RTop.Blur.Region && RTop.Blur.Count == 3 && RTop.Blur.Rects != NULL);
    HOST_CHECK_MSG(RtlEqualMemory(RTop.Blur.Rects, RegionARects, sizeof(RegionARects)), "the region is not copied");
    HOST_CHECK(RectIs((const RECTL *)&RTop.Blur.Bounds, -10, -10, 400, 20));
    HOST_CHECK(HostPoolAllocations == Allocations + 1 && HostPoolFrees == Frees);

    RegionARects[0].right = 999;
    HOST_CHECK_MSG(RTop.Blur.Rects[0].right == 50, "the blur follows the application's region after the call");
    RegionARects[0].right = 50;

    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_REGION, REGION_EMPTY, 0, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(HostPoolFrees == Frees + 1, "the previous blur region leaks");
    HOST_CHECK_MSG(RTop.Blur.Region && RTop.Blur.Count == 0 && RTop.Blur.Rects == NULL,
                   "an empty region blurs the whole client");
    HOST_CHECK(HostPoolAllocations == Allocations + 1);

    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_REGION, REGION_A, 0, 0) == STATUS_SUCCESS);
    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_REGION, 0, 0, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!RTop.Blur.Region && RTop.Blur.Count == 0 && RTop.Blur.Rects == NULL,
                   "a NULL region does not blur the whole client");
    HOST_CHECK(HostPoolAllocations == Allocations + 2 && HostPoolFrees == Frees + 2);

    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_ENABLE | DWM_BLUR_REQUEST_TRANSITION, 0, 0, 0) == STATUS_SUCCESS);
    HOST_CHECK(RTop.Blur.Flags == 0);
    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_ENABLE, 0, 7, 0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(RTop.Blur.Flags == DWM_BLUR_ENABLE, "a non-zero enable value is not taken as TRUE");
    HOST_CHECK(EntryCalls == 8 && Wakes == 8);
}

static VOID TestFrame(VOID)
{
    DWM_WIN Out;
    ULONG Count;

    RTop.Blur.Flags = DWM_BLUR_TRANSITION_ON_MAXIMIZED;
    Count = 3;
    Fill(&RTop, &Out, &Count);
    HOST_CHECK_MSG(Out.BlurFlags == DWM_BLUR_TRANSITION_ON_MAXIMIZED && Out.BlurRectBase == 3 && Out.BlurRectCount == 0 &&
                   Out.ProgressiveBlur == 0 && Count == 3,
                   "a window without blur is given blur fields %08lx %lu %lu", (unsigned long)Out.BlurFlags,
                   (unsigned long)Out.BlurRectBase, (unsigned long)Out.BlurRectCount);
    HOST_CHECK_MSG(PropertyCalls == 0, "the background effect is read for a window without blur");

    RTop.Blur.Flags = DWM_BLUR_ENABLE;
    Count = 0;
    Fill(&RTop, &Out, &Count);
    HOST_CHECK_MSG(Out.BlurFlags == DWM_BLUR_ENABLE && Out.BlurRectBase == 0 && Out.BlurRectCount == 1 && Count == 1,
                   "the whole client of a framed window is not one blur rectangle");
    HOST_CHECK_MSG(RectIs(&BlurRects[0], 8, 31, 292, 192), "the client blur is at (%ld,%ld,%ld,%ld)",
                   (long)BlurRects[0].left, (long)BlurRects[0].top, (long)BlurRects[0].right, (long)BlurRects[0].bottom);

    HOST_CHECK(SetBlur(&Popup, DWM_BLUR_REQUEST_ENABLE, 0, 1, 0) == STATUS_SUCCESS);
    Count = 1;
    Fill(&RPopup, &Out, &Count);
    HOST_CHECK_MSG(Out.BlurFlags == (DWM_BLUR_ENABLE | DWM_BLUR_REGION_ENTIRE_WINDOW) && Out.BlurRectCount == 0 && Count == 1,
                   "the whole client of a window without a frame is not the whole window");

    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_REGION, REGION_A, 0, 0) == STATUS_SUCCESS);
    Count = 10;
    Fill(&RTop, &Out, &Count);
    HOST_CHECK(Out.BlurFlags == DWM_BLUR_ENABLE && Out.BlurRectBase == 10);
    HOST_CHECK_MSG(Out.BlurRectCount == 2 && Count == 12, "a region of 3 rectangles gives %lu in the frame",
                   (unsigned long)Out.BlurRectCount);
    HOST_CHECK_MSG(RectIs(&BlurRects[10], 8, 31, 58, 51), "a region rectangle is not moved into window coordinates");
    HOST_CHECK_MSG(RectIs(&BlurRects[11], 8, 31, 13, 36), "a region rectangle is not clipped to the client");

    Count = DWM_MAX_BLUR_RECTS - 1;
    Fill(&RTop, &Out, &Count);
    HOST_CHECK(Out.BlurRectBase == DWM_MAX_BLUR_RECTS - 1 && Out.BlurRectCount == 1 && Count == DWM_MAX_BLUR_RECTS);
    HOST_CHECK_MSG(RectIs(&BlurRects[DWM_MAX_BLUR_RECTS - 1], 8, 31, 292, 51),
                   "a region past the frame's room does not fall back to its bounds");
    Fill(&RTop, &Out, &Count);
    HOST_CHECK_MSG(Out.BlurFlags == DWM_BLUR_ENABLE && Out.BlurRectBase == DWM_MAX_BLUR_RECTS && Out.BlurRectCount == 0 &&
                   Count == DWM_MAX_BLUR_RECTS,
                   "a full frame takes another blur rectangle");

    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_REGION, REGION_EMPTY, 0, 0) == STATUS_SUCCESS);
    Count = 0;
    Fill(&RTop, &Out, &Count);
    HOST_CHECK_MSG(Out.BlurFlags == DWM_BLUR_ENABLE && Out.BlurRectCount == 0 && Count == 0,
                   "an empty region blurs something");

    PropertyCalls = 0;
    BackgroundEffect = DWM_BACKGROUND_EFFECT_BLUR;
    Fill(&RTop, &Out, &Count);
    HOST_CHECK(PropertyCalls == 1);
    HOST_CHECK(Out.BlurFlags == (DWM_BLUR_ENABLE | DWM_BLUR_BACKGROUND_EFFECT) && Out.ProgressiveBlur == 0);
    BackgroundEffect = DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_BOTTOM, 12);
    Fill(&RTop, &Out, &Count);
    HOST_CHECK_MSG(Out.BlurFlags == (DWM_BLUR_ENABLE | DWM_BLUR_BACKGROUND_EFFECT | DWM_BLUR_PROGRESSIVE) &&
                   Out.ProgressiveBlur == DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_BOTTOM, 12),
                   "a progressive blur is not passed on");
    BackgroundEffect = DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_BOTTOM + 1, 12);
    Fill(&RTop, &Out, &Count);
    HOST_CHECK_MSG(Out.BlurFlags == DWM_BLUR_ENABLE && Out.ProgressiveBlur == 0, "a progressive blur toward no side is taken");
    BackgroundEffect = DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_TOP, 0);
    Fill(&RTop, &Out, &Count);
    HOST_CHECK_MSG(Out.BlurFlags == DWM_BLUR_ENABLE, "a progressive blur of no strength is taken");
    BackgroundEffect = DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_TOP, 4) | 0x1000000u;
    Fill(&RTop, &Out, &Count);
    HOST_CHECK_MSG(Out.BlurFlags == DWM_BLUR_ENABLE, "a background effect with unknown bits is taken");
    if (sizeof(ULONG_PTR) > sizeof(ULONG))
    {
        BackgroundEffect = (ULONG_PTR)DWM_BACKGROUND_EFFECT_BLUR | ((ULONG_PTR)1 << (sizeof(ULONG) * 8));
        Fill(&RTop, &Out, &Count);
        HOST_CHECK_MSG(Out.BlurFlags == DWM_BLUR_ENABLE, "a background effect is read from its low 32 bits only");
    }
    BackgroundEffect = 0;
}

static VOID FillShape(PDWM_WIN Out, PULONG Count)
{
    RtlZeroMemory(Out, sizeof(*Out));
    Out->LayerFlags = DWM_LWA_ALPHA | DWM_WINDOW_SHAPED;
    Out->ShapeRectBase = MAXULONG;
    Out->ShapeRectCount = MAXULONG;
    W32kEnterUserExclusive();
    W32kFillFrameShape(&RTop, Out, ShapeRects, Count);
    W32kLeaveUser();
}

static VOID TestWindowShape(VOID)
{
    DWM_WIN Out;
    ULONG Count;
    ULONG Saved;

    Top.WindowRegion = NULL;
    Count = 6;
    FillShape(&Out, &Count);
    HOST_CHECK_MSG(Out.LayerFlags == DWM_LWA_ALPHA && Out.ShapeRectBase == 6 && Out.ShapeRectCount == 0 && Count == 6,
                   "a window without a region is shaped");

    SetRect4(&WindowShapeRects[0], 0, 0, 300, 10);
    SetRect4(&WindowShapeRects[1], -5, 5, 20, 30);
    SetRect4(&WindowShapeRects[2], 250, 150, 350, 250);
    SetRect4(&WindowShapeRects[3], 400, 0, 500, 10);
    WindowShape.Count = ARRAYSIZE(WindowShapeRects);
    WindowShape.Capacity = ARRAYSIZE(WindowShapeRects);
    WindowShape.Rects = WindowShapeRects;
    SetRect4(&WindowShape.Extents, -5, 0, 500, 250);
    Top.WindowRegion = &WindowShape;
    Count = 2;
    FillShape(&Out, &Count);
    HOST_CHECK(Out.LayerFlags == (DWM_LWA_ALPHA | DWM_WINDOW_SHAPED) && Out.ShapeRectBase == 2);
    HOST_CHECK_MSG(Out.ShapeRectCount == 3 && Count == 5, "a region of 4 rectangles gives %lu in the frame",
                   (unsigned long)Out.ShapeRectCount);
    HOST_CHECK(RectIs(&ShapeRects[2], 0, 0, 300, 10));
    HOST_CHECK_MSG(RectIs(&ShapeRects[3], 0, 5, 20, 30) && RectIs(&ShapeRects[4], 250, 150, 300, 200),
                   "a window region is not limited to its window");

    Count = DWM_MAX_SHAPE_RECTS - 1;
    FillShape(&Out, &Count);
    HOST_CHECK(Out.LayerFlags == (DWM_LWA_ALPHA | DWM_WINDOW_SHAPED) && Out.ShapeRectCount == 1 &&
               Count == DWM_MAX_SHAPE_RECTS);
    HOST_CHECK_MSG(RectIs(&ShapeRects[DWM_MAX_SHAPE_RECTS - 1], 0, 0, 300, 200),
                   "a region past the frame's room does not fall back to its bounds");
    FillShape(&Out, &Count);
    HOST_CHECK_MSG(Out.LayerFlags == DWM_LWA_ALPHA && Out.ShapeRectBase == DWM_MAX_SHAPE_RECTS && Out.ShapeRectCount == 0,
                   "a full frame shapes another window");

    WindowShape.Count = 1;
    WindowShape.Inline = WindowShapeRects[1];
    Count = 0;
    FillShape(&Out, &Count);
    HOST_CHECK_MSG(Out.ShapeRectCount == 1 && RectIs(&ShapeRects[0], 0, 5, 20, 30), "a region of one rectangle is lost");

    WindowShape.Count = 0;
    Count = 0;
    FillShape(&Out, &Count);
    HOST_CHECK_MSG(Out.LayerFlags == (DWM_LWA_ALPHA | DWM_WINDOW_SHAPED) && Out.ShapeRectCount == 0 && Count == 0,
                   "an empty window region shows its window");
    Top.WindowRegion = NULL;

    Saved = Wakes;
    RTop.WholeDamaged = FALSE;
    ExpectFull = FALSE;
    W32kEnterUserExclusive();
    W32kCompositionWindowChanged(&Top);
    W32kCompositionWindowChanged(&Child);
    W32kLeaveUser();
    ExpectFull = TRUE;
    HOST_CHECK_MSG(RTop.WholeDamaged && Wakes == Saved + 1, "a new window region does not redraw the window");
}

static VOID TestFree(VOID)
{
    ULONG Frees;

    HOST_CHECK(SetBlur(&Top, DWM_BLUR_REQUEST_REGION, REGION_A, 0, 0) == STATUS_SUCCESS);
    Frees = HostPoolFrees;
    W32kEnterUserExclusive();
    W32kFreeDwmAttributes(&RTop);
    W32kLeaveUser();
    HOST_CHECK_MSG(HostPoolFrees == Frees + 1, "the blur region of a released entry leaks");
    HOST_CHECK(RTop.Blur.Flags == 0 && !RTop.Blur.Region && RTop.Blur.Count == 0 && RTop.Blur.Rects == NULL);

    W32kEnterUserExclusive();
    W32kFreeDwmAttributes(&RPopup);
    W32kLeaveUser();
    HOST_CHECK(HostPoolFrees == Frees + 1 && RPopup.Blur.Flags == 0);
}

int main(void)
{
    InitializeListHead(&State.Redirections);
    InitializeListHead(&State.Publications);
    State.Compositor = (PEPROCESS)&DwmProcessObject;

    AppProcess.Process = (PEPROCESS)&AppProcessObject;
    DwmProcess.Process = (PEPROCESS)&DwmProcessObject;
    AppThread.Process = &AppProcess;
    DwmThread.Process = &DwmProcess;

    DesktopWindow.Header.Handle = (HANDLE)0x1000;
    DesktopWindow.Flags = W32K_WINDOW_DESKTOP;
    DesktopWindow.Thread = &DwmThread;
    Top.Header.Handle = (HANDLE)0x1002;
    Top.Parent = &DesktopWindow;
    Top.Thread = &AppThread;
    SetRect4(&Top.WindowRect, 100, 100, 400, 300);
    SetRect4(&Top.ClientRect, 108, 131, 392, 292);
    Child.Header.Handle = (HANDLE)0x1004;
    Child.Parent = &Top;
    Child.Thread = &AppThread;
    SetRect4(&Child.ClientRect, 120, 150, 320, 250);
    Child.WindowRect = Child.ClientRect;
    Popup.Header.Handle = (HANDLE)0x1006;
    Popup.Parent = &DesktopWindow;
    Popup.Thread = &AppThread;
    SetRect4(&Popup.WindowRect, 10, 10, 110, 60);
    Popup.ClientRect = Popup.WindowRect;
    DwmWindow.Header.Handle = (HANDLE)0x1008;
    DwmWindow.Parent = &DesktopWindow;
    DwmWindow.Thread = &DwmThread;

    SetRect4(&RegionARects[0], 0, 0, 50, 20);
    SetRect4(&RegionARects[1], -10, -10, 5, 5);
    SetRect4(&RegionARects[2], 300, 0, 400, 10);
    RegionA.Rgn.Count = ARRAYSIZE(RegionARects);
    RegionA.Rgn.Capacity = ARRAYSIZE(RegionARects);
    RegionA.Rgn.Rects = RegionARects;
    SetRect4(&RegionA.Rgn.Extents, -10, -10, 400, 20);

    TestRequest();
    TestState();
    TestFrame();
    TestWindowShape();
    TestFree();
    HOST_CHECK(RegionRefs == 0 && RegionLocks == 0);
    HOST_CHECK(LockDepth == 0 && DamageLocks == 0);
    return HOST_CHECK_DONE();
}
