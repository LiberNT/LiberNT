/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The open, minimize, restore and maximize animations of composed windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"

#define W32K_MOTION_ONE 65536
#define W32K_MOTION_MS 10000LL
#define W32K_MOTION_MINIMIZE (200 * W32K_MOTION_MS)
#define W32K_MOTION_RESTORE (250 * W32K_MOTION_MS)
#define W32K_MOTION_MOVE (175 * W32K_MOTION_MS)
#define W32K_MOTION_SHELL_MS 200
#define W32K_MOTION_SHELL_SIZE 4096
#define W32K_MOTION_SCREEN_LIMIT 32000

static
VOID
W32kMotionRectl(
    _Out_ PRECTL Out,
    _In_ const RECT *Rect)
{
    Out->left = Rect->left;
    Out->top = Rect->top;
    Out->right = Rect->right;
    Out->bottom = Rect->bottom;
}

static
BOOLEAN
W32kIsEmptyRectl(
    _In_ const RECTL *Rect)
{
    return Rect->left >= Rect->right || Rect->top >= Rect->bottom;
}

static
BOOLEAN
W32kMayAnimate(
    _In_ PW32K_WINDOW Window)
{
    return W32kIsCompositorAttached() && W32kGetSystemParameterLocked(SPI_GETANIMATION) != 0 &&
           W32kGetPropertyByName(Window, DWM_PROP_TRANSITIONS_DISABLED) == NULL;
}

static
LONGLONG
W32kScaleMotion(
    _In_ PW32K_WINDOW Window,
    _In_ LONGLONG Duration)
{
    PW32K_WINDOW Desktop = Window->Desktop != NULL ? W32kGetDesktopWindow(Window->Desktop) : NULL;

    if (Desktop == NULL)
        return Duration;
    return DwmScaleAnimation(Duration, (ULONG_PTR)W32kGetPropertyByName(Desktop, DWM_PROP_ANIMATION_SCALE));
}

static
ULONG
W32kCubeRoot(
    _In_ ULONGLONG Value)
{
    ULONG Low = 0;
    ULONG High = W32K_MOTION_ONE;
    ULONG Middle;

    while (Low < High)
    {
        Middle = (Low + High + 1) >> 1;
        if ((ULONGLONG)Middle * Middle * Middle <= Value)
            Low = Middle;
        else
            High = Middle - 1;
    }
    return Low;
}

/* Fast at the start and slow at the end, or the other way round */
static
ULONG
W32kEaseMotion(
    _In_ ULONG Progress,
    _In_ BOOLEAN Accelerate)
{
    ULONGLONG Root;
    ULONGLONG Eased;

    ASSERT(Progress <= W32K_MOTION_ONE);

    if (Accelerate)
        Progress = W32K_MOTION_ONE - Progress;
    Root = W32kCubeRoot((ULONGLONG)Progress << 32);
    Eased = ((3 * Root * Root) >> 16) - ((2 * Root * Root * Root) >> 32);
    Eased = min(Eased, (ULONGLONG)W32K_MOTION_ONE);
    return Accelerate ? W32K_MOTION_ONE - (ULONG)Eased : (ULONG)Eased;
}

static
ULONG
W32kBezierAxis(
    _In_ ULONG Time,
    _In_ ULONG First,
    _In_ ULONG Second)
{
    ULONGLONG Left = W32K_MOTION_ONE - Time;
    ULONGLONG LeftSquare = (Left * Left) >> 16;
    ULONGLONG TimeSquare = ((ULONGLONG)Time * Time) >> 16;

    ASSERT(Time <= W32K_MOTION_ONE);
    ASSERT(First <= W32K_MOTION_ONE);
    ASSERT(Second <= W32K_MOTION_ONE);

    return (ULONG)(((3 * ((LeftSquare * Time) >> 16) * First) >> 16) +
                   ((3 * ((Left * TimeSquare) >> 16) * Second) >> 16) + ((TimeSquare * Time) >> 16));
}

ULONG
W32kMotionCurve(
    _In_ ULONG Progress,
    _In_ ULONG Curve)
{
    ULONG X1 = ((Curve >> 24) & 0xFF) * W32K_MOTION_ONE / 255;
    ULONG Y1 = ((Curve >> 16) & 0xFF) * W32K_MOTION_ONE / 255;
    ULONG X2 = ((Curve >> 8) & 0xFF) * W32K_MOTION_ONE / 255;
    ULONG Y2 = (Curve & 0xFF) * W32K_MOTION_ONE / 255;
    ULONG Low = 0;
    ULONG High = W32K_MOTION_ONE;
    ULONG Middle;

    ASSERT(Progress <= W32K_MOTION_ONE);

    if (Curve == 0)
        return W32kEaseMotion(Progress, FALSE);
    if (Progress == W32K_MOTION_ONE)
        return W32K_MOTION_ONE;
    while (Low < High)
    {
        Middle = (Low + High) / 2;
        if (W32kBezierAxis(Middle, X1, X2) < Progress)
            Low = Middle + 1;
        else
            High = Middle;
    }
    return min(W32kBezierAxis(Low, Y1, Y2), (ULONG)W32K_MOTION_ONE);
}

LONG
W32kMotionBetween(
    _In_ LONG From,
    _In_ LONG To,
    _In_ ULONG Part)
{
    ASSERT(Part <= W32K_MOTION_ONE);
    return From + (LONG)((((LONGLONG)To - From) * Part) / W32K_MOTION_ONE);
}

/* A theme or a test can hold an animation at a part of its time: the property is that part in thousandths, plus one */
static
LONGLONG
W32kMotionElapsed(
    _In_ PW32K_WINDOW Window,
    _In_ ULONGLONG Now,
    _In_ ULONGLONG Start,
    _In_ LONGLONG Duration)
{
    ULONG_PTR Held = (ULONG_PTR)W32kGetPropertyByName(Window, DWM_PROP_TRANSITION_PROGRESS);

    ASSERT(Duration > 0);

    if (Held != 0 && Held <= 1001)
        return (LONGLONG)(Held - 1) * Duration / 1000;
    return Now > Start ? (LONGLONG)(Now - Start) : 0;
}

static
VOID
W32kAddMotionDamage(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ const RECTL *Damage)
{
    W32kLockDamage(State);
    W32kAddDamageLocked(State, Damage, FALSE);
    W32kUnlockDamage(State);
}

BOOLEAN
W32kIsMinimizing(
    _In_ const W32K_REDIRECTION *Redirection)
{
    ASSERT(W32kIsUserLocked());
    return Redirection->Motion.Kind == DWM_ANIM_MINIMIZE;
}

BOOLEAN
W32kIsMoving(
    _In_ const W32K_REDIRECTION *Redirection)
{
    ASSERT(W32kIsUserLocked());
    return Redirection->Motion.Kind != 0 || Redirection->Motion.Fading;
}

/* A minimized window is composed where it was until its animation ends, a resized one until it has painted */
VOID
W32kMotionPlace(
    _In_ const W32K_REDIRECTION *Redirection,
    _Out_ PRECT WindowRect,
    _Out_ PRECT ClientRect)
{
    if (Redirection->Held.Section != NULL)
    {
        *WindowRect = Redirection->Held.WindowRect;
        *ClientRect = Redirection->Held.ClientRect;
        return;
    }
    if (W32kIsMinimizing(Redirection))
    {
        *WindowRect = Redirection->Motion.WindowRect;
        *ClientRect = Redirection->Motion.ClientRect;
        return;
    }
    *WindowRect = Redirection->Window->WindowRect;
    *ClientRect = Redirection->Window->ClientRect;
}

/* The last picture of an animation belongs neither to the old nor to the new place: nothing else would draw over it */
VOID
W32kEndMotion(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_MOTION Motion = &Redirection->Motion;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Motion->Kind == 0)
        return;
    W32kReleaseHeldPicture(Redirection);
    W32kReleaseMotionFrame(State, Redirection);
    Motion->Kind = 0;
    Redirection->WholeDamaged = TRUE;
    W32kAddMotionDamage(State, &Motion->Damage);
}

/* A minimized window leaves the frame with the end of its animation, not with a last picture at its old place */
VOID
W32kEndPassedMinimize(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONGLONG Now)
{
    PW32K_MOTION Motion = &Redirection->Motion;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32kIsMinimizing(Redirection) &&
        W32kMotionElapsed(Redirection->Window, Now, Motion->Start, Motion->Duration) >= Motion->Duration)
    {
        W32kEndMotion(State, Redirection);
    }
}

static
VOID
W32kStartMotion(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONG Kind,
    _In_ const RECTL *From,
    _In_ const RECTL *To,
    _In_ LONGLONG Duration)
{
    PW32K_MOTION Motion = &Redirection->Motion;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Kind == DWM_ANIM_MINIMIZE || Kind == DWM_ANIM_RESTORE || Kind == DWM_ANIM_MOVE || Kind == DWM_ANIM_MAXIMIZE);

    W32kEndMotion(State, Redirection);
    if (!W32kMayAnimate(Redirection->Window) || W32kIsEmptyRectl(From) || W32kIsEmptyRectl(To))
        return;
    Duration = W32kScaleMotion(Redirection->Window, Duration);
    if (Duration <= 0)
        return;
    Motion->Kind = Kind;
    Motion->From = *From;
    Motion->To = *To;
    Motion->Curve = 0;
    Motion->Start = KeQueryInterruptTime();
    Motion->Duration = Duration;
    Motion->Damage = *From;
    W32kUnionRectl(&Motion->Damage, To);
    W32kAddMotionDamage(State, &Motion->Damage);
}

/* The strip of the taskbar next to the window, where a minimized window goes when the shell names no place */
static
VOID
W32kDefaultMinimizeRect(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Rect)
{
    const RECT *Place = &Window->WindowRect;
    RECT Monitor;
    RECT Work;
    LONG Width = W32kGetSystemMetric(SM_CXMINIMIZED);
    LONG Height = W32kGetSystemMetric(SM_CYSIZE) + 2 * W32kGetSystemMetric(SM_CYSIZEFRAME);

    W32kGetMonitorRectsLocked(Place, MONITOR_DEFAULTTONEAREST, &Monitor, &Work);
    ASSERT(Work.left >= Monitor.left && Work.right <= Monitor.right);
    ASSERT(Work.top >= Monitor.top && Work.bottom <= Monitor.bottom);

    Rect->left = (Place->left + Place->right) / 2 - Width / 2;
    Rect->right = Rect->left + Width;
    Rect->top = (Place->top + Place->bottom) / 2 - Height / 2;
    Rect->bottom = Rect->top + Height;
    if (Work.right < Monitor.right)
    {
        Rect->left = Work.right;
        Rect->right = Monitor.right;
    }
    else if (Work.left > Monitor.left)
    {
        Rect->left = Monitor.left;
        Rect->right = Work.left;
    }
    else if (Work.top > Monitor.top)
    {
        Rect->top = Monitor.top;
        Rect->bottom = Work.top;
    }
    else
    {
        Rect->top = Work.bottom < Monitor.bottom ? Work.bottom : Monitor.bottom - Height;
        Rect->bottom = Monitor.bottom;
    }
}

static
BOOLEAN
W32kIsMinimizeRect(
    _In_ const RECT *Rect)
{
    return Rect->left >= -W32K_MOTION_SCREEN_LIMIT && Rect->top >= -W32K_MOTION_SCREEN_LIMIT &&
           Rect->left <= W32K_MOTION_SCREEN_LIMIT && Rect->top <= W32K_MOTION_SCREEN_LIMIT && Rect->right > Rect->left &&
           Rect->bottom > Rect->top && Rect->right - Rect->left <= W32K_MOTION_SHELL_SIZE &&
           Rect->bottom - Rect->top <= W32K_MOTION_SHELL_SIZE;
}

/* Asks the shell where the button of the window is; the window can be destroyed meanwhile */
VOID
W32kQueryMinimizeRect(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    BOOLEAN Named;
    RECT Rect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Redirection == NULL || Window->Redirection->Child || !(Window->Style & WS_VISIBLE) ||
        !W32kMayAnimate(Window))
    {
        return;
    }
    W32kThreadLock(Window, &Lock);
    Named = W32kAskShellMinimizeRect(Window, W32K_MOTION_SHELL_MS, &Rect) && W32kIsMinimizeRect(&Rect);
    if (W32kWindowAlive(Window) && Window->Redirection != NULL)
    {
        if (!Named)
            W32kDefaultMinimizeRect(Window, &Rect);
        W32kMotionRectl(&Window->Redirection->Motion.MinimizeRect, &Rect);
    }
    W32kThreadUnlock(&Lock);
}

/* Called with the place a window had; WasShown is whether it was on the screen there */
VOID
W32kMotionPlacementChanged(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ const RECT *OldWindow,
    _In_ const RECT *OldClient,
    _In_ BOOLEAN WasShown)
{
    PW32K_WINDOW Window = Redirection->Window;
    PW32K_MOTION Motion = &Redirection->Motion;
    BOOLEAN Minimized = (Window->Style & WS_MINIMIZE) != 0;
    BOOLEAN Maximized = (Window->Style & WS_MAXIMIZE) != 0;
    BOOLEAN WasMinimized = Motion->Minimized;
    BOOLEAN WasMaximized = Motion->Maximized;
    RECTL From;
    RECTL To;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Redirection->Child);

    Motion->Minimized = Minimized;
    Motion->Maximized = Maximized;
    W32kMotionRectl(&From, OldWindow);
    W32kMotionRectl(&To, &Window->WindowRect);
    if (!(Window->Style & WS_VISIBLE) || !WasShown || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        W32kEndMotion(State, Redirection);
    }
    else if (Minimized && !WasMinimized)
    {
        W32kReleaseHeldPicture(Redirection);
        W32kStartMotion(State, Redirection, DWM_ANIM_MINIMIZE, &From, &Motion->MinimizeRect, W32K_MOTION_MINIMIZE);
        if (Motion->Kind == DWM_ANIM_MINIMIZE)
        {
            Motion->WindowRect = *OldWindow;
            Motion->ClientRect = *OldClient;
            W32kKeepMotionFrame(Redirection);
        }
    }
    else if (!Minimized && WasMinimized)
    {
        W32kStartMotion(State, Redirection, DWM_ANIM_RESTORE, &Motion->MinimizeRect, &To, W32K_MOTION_RESTORE);
    }
    else if (!Minimized && Maximized != WasMaximized)
    {
        W32kStartMotion(State, Redirection, Maximized ? DWM_ANIM_MAXIMIZE : DWM_ANIM_MOVE, &From, &To, W32K_MOTION_MOVE);
    }
    else if (Motion->Kind != 0 && !RtlEqualMemory(&From, &To, sizeof(From)))
    {
        W32kEndMotion(State, Redirection);
    }
    ASSERT(Motion->Kind != DWM_ANIM_MINIMIZE || Minimized);
}

/* Slides a window that the user arranged from the place it had */
VOID
W32kAnimateWindowMove(
    _Inout_ PW32K_WINDOW Window,
    _In_ const RECT *From)
{
    RECTL Old;
    RECTL New;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Redirection == NULL || Window->Redirection->Child || !(Window->Style & WS_VISIBLE) ||
        (Window->Style & WS_MINIMIZE) || RtlEqualMemory(From, &Window->WindowRect, sizeof(*From)))
    {
        return;
    }
    W32kMotionRectl(&Old, From);
    W32kMotionRectl(&New, &Window->WindowRect);
    W32kStartMotion(W32kComposeState(), Window->Redirection, DWM_ANIM_MOVE, &Old, &New, W32K_MOTION_MOVE);
}

static
VOID
W32kStartFade(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ const RECTL *From,
    _In_ ULONG FromAlpha,
    _In_ ULONG ToAlpha,
    _In_ LONGLONG Duration,
    _In_ ULONG Curve,
    _In_ ULONGLONG Now)
{
    PW32K_WINDOW Window = Redirection->Window;
    PW32K_MOTION Motion = &Redirection->Motion;
    RECTL To;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(FromAlpha <= 255);
    ASSERT(ToAlpha <= 255);

    W32kMotionRectl(&To, &Window->WindowRect);
    Motion->FromAlpha = FromAlpha;
    Motion->ToAlpha = ToAlpha;
    Motion->FadeCurve = Curve;
    Motion->FadeStart = Now;
    Motion->FadeDuration = W32kScaleMotion(Window, Duration);
    Motion->OffsetX = From->left - To.left;
    Motion->OffsetY = From->top - To.top;
    Motion->Fading = Motion->FadeDuration > 0 && W32kMayAnimate(Window) && !W32kIsEmptyRectl(From);
    if (!Motion->Fading)
        return;
    if (From->right - From->left != To.right - To.left || From->bottom - From->top != To.bottom - To.top)
    {
        Motion->OffsetX = 0;
        Motion->OffsetY = 0;
        W32kStartMotion(State, Redirection, DWM_ANIM_MOVE, From, &To, Duration);
        if (Motion->Kind == DWM_ANIM_MOVE)
        {
            Motion->Start = Now;
            Motion->Curve = Curve;
        }
    }
    Motion->FadeDamage = *From;
    W32kUnionRectl(&Motion->FadeDamage, &To);
}

static
LONG
W32kUnpackMotionCoordinate(
    _In_ ULONG_PTR Value)
{
    return (LONG)(Value & 0xFFFF) - 0x8000;
}

/* A program asks for a fade, from another place if it names one */
static
VOID
W32kStartRequestedFade(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONG Request,
    _In_ ULONGLONG Now)
{
    PW32K_WINDOW Window = Redirection->Window;
    PW32K_MOTION Motion = &Redirection->Motion;
    ULONG_PTR LeftTop = (ULONG_PTR)W32kGetPropertyByName(Window, DWM_PROP_TRANSITION_FROM_LT);
    ULONG_PTR RightBottom = (ULONG_PTR)W32kGetPropertyByName(Window, DWM_PROP_TRANSITION_FROM_RB);
    ULONG FromAlpha = Request & 0xFF;
    LONGLONG Elapsed;
    ULONG Part;
    RECTL From;

    ASSERT((Request >> 24) != 0);

    W32kMotionRectl(&From, &Window->WindowRect);
    if (LeftTop != 0 && RightBottom != 0)
    {
        From.left = W32kUnpackMotionCoordinate(LeftTop);
        From.top = W32kUnpackMotionCoordinate(LeftTop >> 16);
        From.right = W32kUnpackMotionCoordinate(RightBottom);
        From.bottom = W32kUnpackMotionCoordinate(RightBottom >> 16);
    }
    else if (Motion->Fading && Now > Motion->FadeStart && Now - Motion->FadeStart < (ULONGLONG)Motion->FadeDuration)
    {
        Elapsed = (LONGLONG)(Now - Motion->FadeStart);
        Part = W32kMotionCurve((ULONG)(Elapsed * W32K_MOTION_ONE / Motion->FadeDuration), Motion->FadeCurve);
        FromAlpha = (ULONG)W32kMotionBetween((LONG)Motion->FromAlpha, (LONG)Motion->ToAlpha, Part);
        From.left += W32kMotionBetween(Motion->OffsetX, 0, Part);
        From.right += W32kMotionBetween(Motion->OffsetX, 0, Part);
        From.top += W32kMotionBetween(Motion->OffsetY, 0, Part);
        From.bottom += W32kMotionBetween(Motion->OffsetY, 0, Part);
    }
    Motion->Request = Request >> 24;
    W32kStartFade(State, Redirection, &From, FromAlpha, (Request >> 8) & 0xFF,
                  (LONGLONG)((Request >> 16) & 0xFF) * DWM_TRANSITION_UNIT_MS * W32K_MOTION_MS,
                  (ULONG)(ULONG_PTR)W32kGetPropertyByName(Window, DWM_PROP_TRANSITION_CURVE), Now);
}

/* The transition the theme publishes on the desktop for captioned windows that appear */
static
VOID
W32kStartOpenFade(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONGLONG Now)
{
    PW32K_WINDOW Window = Redirection->Window;
    PW32K_WINDOW Desktop = Window->Parent;
    ULONG Open;
    ULONG Scale;
    ULONG Units;
    LONG Width;
    LONG Height;
    RECTL From;

    if (Desktop == NULL || !(Desktop->Flags & W32K_WINDOW_DESKTOP) || (Window->Style & (WS_CHILD | WS_MINIMIZE)) ||
        (Window->Style & WS_CAPTION) != WS_CAPTION || (Window->ExStyle & WS_EX_TOOLWINDOW))
    {
        return;
    }
    Open = (ULONG)(ULONG_PTR)W32kGetPropertyByName(Desktop, DWM_PROP_OPEN_TRANSITION);
    Scale = Open & 0x3FF;
    Units = (Open >> 10) & 0xFF;
    if (Scale == 0 || Scale > 1000 || Units == 0)
        return;
    W32kMotionRectl(&From, &Window->WindowRect);
    Width = (LONG)((LONGLONG)(From.right - From.left) * (1000 - Scale) / 2000);
    Height = (LONG)((LONGLONG)(From.bottom - From.top) * (1000 - Scale) / 2000);
    From.left += Width;
    From.right -= Width;
    From.top += Height;
    From.bottom -= Height;
    W32kStartFade(State, Redirection, &From, 0, 255, (LONGLONG)Units * DWM_TRANSITION_UNIT_MS * W32K_MOTION_MS,
                  (ULONG)(ULONG_PTR)W32kGetPropertyByName(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE), Now);
}

static
VOID
W32kApplyMotion(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONGLONG Now,
    _Inout_ PDWM_WIN Out,
    _Inout_ PRECTL Damage)
{
    PW32K_MOTION Motion = &Redirection->Motion;
    LONGLONG Elapsed = W32kMotionElapsed(Redirection->Window, Now, Motion->Start, Motion->Duration);
    LONG AnchorX;
    LONG AnchorY;
    ULONG Part;
    RECTL Rect;

    ASSERT(W32kIsUserLockedExclusive());

    W32kUnionRectl(Damage, &Motion->Damage);
    if (Elapsed >= Motion->Duration)
    {
        ASSERT(Motion->Kind != DWM_ANIM_MINIMIZE);
        W32kUnionRectl(Damage, &Motion->From);
        W32kUnionRectl(Damage, &Motion->To);
        W32kEndMotion(State, Redirection);
        return;
    }
    Part = (ULONG)(Elapsed * W32K_MOTION_ONE / Motion->Duration);
    switch (Motion->Kind)
    {
        case DWM_ANIM_MINIMIZE:
            Part = W32kEaseMotion(Part, TRUE);
            AnchorX = (Motion->To.left + Motion->To.right) / 2;
            AnchorY = Motion->To.top;
            Rect.left = W32kMotionBetween(Motion->From.left, AnchorX, Part);
            Rect.top = W32kMotionBetween(Motion->From.top, AnchorY, Part);
            Rect.right = W32kMotionBetween(Motion->From.right, AnchorX, Part);
            Rect.bottom = W32kMotionBetween(Motion->From.bottom, AnchorY, Part);
            break;
        case DWM_ANIM_RESTORE:
            Part = W32kEaseMotion(Part, FALSE);
            AnchorX = (Motion->From.left + Motion->From.right) / 2;
            AnchorY = Motion->From.top;
            Rect.left = W32kMotionBetween(AnchorX, Motion->To.left, Part);
            Rect.top = W32kMotionBetween(AnchorY, Motion->To.top, Part);
            Rect.right = W32kMotionBetween(AnchorX, Motion->To.right, Part);
            Rect.bottom = W32kMotionBetween(AnchorY, Motion->To.bottom, Part);
            break;
        default:
            ASSERT(Motion->Kind == DWM_ANIM_MOVE || Motion->Kind == DWM_ANIM_MAXIMIZE);
            Part = W32kMotionCurve(Part, Motion->Curve);
            Rect.left = W32kMotionBetween(Motion->From.left, Motion->To.left, Part);
            Rect.top = W32kMotionBetween(Motion->From.top, Motion->To.top, Part);
            Rect.right = W32kMotionBetween(Motion->From.right, Motion->To.right, Part);
            Rect.bottom = W32kMotionBetween(Motion->From.bottom, Motion->To.bottom, Part);
            break;
    }
    Rect.right = max(Rect.right, Rect.left + 1);
    Rect.bottom = max(Rect.bottom, Rect.top + 1);
    Motion->Damage = Rect;
    W32kUnionRectl(Damage, &Rect);
    Out->AnimFlags = Motion->Kind;
    Out->AnimX = Rect.left;
    Out->AnimY = Rect.top;
    Out->AnimCx = Rect.right - Rect.left;
    Out->AnimCy = Rect.bottom - Rect.top;
}

static
VOID
W32kApplyFade(
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONGLONG Now,
    _Inout_ PDWM_WIN Out,
    _Inout_ PRECTL Damage)
{
    PW32K_MOTION Motion = &Redirection->Motion;
    ULONG Alpha = Motion->ToAlpha;
    LONGLONG Elapsed;
    ULONG Part;
    RECTL Rect;

    ASSERT(W32kIsUserLockedExclusive());

    if (Motion->Fading)
    {
        W32kUnionRectl(Damage, &Motion->FadeDamage);
        Elapsed = W32kMotionElapsed(Redirection->Window, Now, Motion->FadeStart, Motion->FadeDuration);
        Rect.left = Out->x;
        Rect.top = Out->y;
        if (Elapsed >= Motion->FadeDuration)
        {
            Motion->Fading = FALSE;
        }
        else
        {
            Part = W32kMotionCurve((ULONG)(Elapsed * W32K_MOTION_ONE / Motion->FadeDuration), Motion->FadeCurve);
            Alpha = (ULONG)W32kMotionBetween((LONG)Motion->FromAlpha, (LONG)Motion->ToAlpha, Part);
            Rect.left += W32kMotionBetween(Motion->OffsetX, 0, Part);
            Rect.top += W32kMotionBetween(Motion->OffsetY, 0, Part);
            if (Out->AnimFlags == 0)
            {
                Out->x = Rect.left;
                Out->y = Rect.top;
            }
        }
        Rect.right = Rect.left + Out->cx;
        Rect.bottom = Rect.top + Out->cy;
        Motion->FadeDamage = Rect;
        W32kUnionRectl(Damage, &Rect);
    }
    ASSERT(Alpha <= 255);
    if (Alpha == 255)
        return;
    Out->Alpha = Out->Alpha * Alpha / 255;
    Out->LayerFlags |= DWM_LWA_ALPHA;
}

/* Puts the animations of a window into its frame; returns whether one still runs, so that another frame has to follow */
BOOLEAN
W32kFillFrameMotion(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONGLONG Now,
    _Inout_ PDWM_WIN Out,
    _Inout_ PRECTL Damage)
{
    PW32K_WINDOW Window = Redirection->Window;
    PW32K_MOTION Motion = &Redirection->Motion;
    ULONG Request = (ULONG)(ULONG_PTR)W32kGetPropertyByName(Window, DWM_PROP_TRANSITION);
    BOOLEAN Running;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Redirection->Child);
    ASSERT(Out->AnimFlags == 0);

    if (Window->Flags & W32K_WINDOW_CLOAKED)
    {
        W32kEndMotion(State, Redirection);
        Motion->Fading = FALSE;
        return FALSE;
    }
    if ((Request >> 24) != 0 && (Request >> 24) != Motion->Request)
        W32kStartRequestedFade(State, Redirection, Request, Now);
    if (!Motion->Opened)
    {
        Motion->Opened = TRUE;
        W32kStartOpenFade(State, Redirection, Now);
    }
    Running = W32kIsMoving(Redirection);
    if (Motion->Kind != 0)
        W32kApplyMotion(State, Redirection, Now, Out, Damage);
    W32kApplyFade(Redirection, Now, Out, Damage);
    if ((Out->AnimFlags == DWM_ANIM_MOVE || Out->AnimFlags == DWM_ANIM_MAXIMIZE) && (Window->Style & WS_MAXIMIZE) &&
        (Window->ExStyle & WS_EX_WINDOWEDGE))
    {
        Out->LayerFlags |= DWM_WINDOW_NC_SHADOW;
    }
    ASSERT(Running || !W32kIsMoving(Redirection));
    return Running;
}
