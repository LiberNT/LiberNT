/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The window attributes the compositor draws behind and around a window's content: blur behind, shape and cloaking
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"

#define W32K_BLUR_STATE_FLAGS (DWM_BLUR_ENABLE | DWM_BLUR_TRANSITION_ON_MAXIMIZED)

VOID
W32kFreeDwmAttributes(
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DWM_BLUR Blur = &Redirection->Blur;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Blur->Count == 0) == (Blur->Rects == NULL));
    ASSERT(Blur->Region || Blur->Rects == NULL);

    if (Blur->Rects != NULL)
        ExFreePoolWithTag(Blur->Rects, W32K_TAG_COMPOSE);
    RtlZeroMemory(Blur, sizeof(*Blur));
}

static
VOID
W32kFillBackgroundEffect(
    _In_ PW32K_WINDOW Window,
    _Inout_ PDWM_WIN Out)
{
    ULONG_PTR Data = (ULONG_PTR)W32kGetPropertyByName(Window, DWM_PROP_BACKGROUND_EFFECT);
    ULONG Effect = (ULONG)Data;

    if (Data > MAXULONG)
        return;
    if (Effect == DWM_BACKGROUND_EFFECT_BLUR)
    {
        Out->BlurFlags |= DWM_BLUR_BACKGROUND_EFFECT;
        return;
    }
    if (DWM_BACKGROUND_EFFECT_KIND(Effect) == DWM_BACKGROUND_EFFECT_KIND(DWM_BACKGROUND_EFFECT_PROGRESSIVE(0, 0)) &&
        DWM_PROGRESSIVE_SIDE(Effect) <= DWM_PROGRESSIVE_BOTTOM && DWM_PROGRESSIVE_STRENGTH(Effect) != 0 &&
        Effect == DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_SIDE(Effect), DWM_PROGRESSIVE_STRENGTH(Effect)))
    {
        Out->BlurFlags |= DWM_BLUR_BACKGROUND_EFFECT | DWM_BLUR_PROGRESSIVE;
        Out->ProgressiveBlur = Effect;
    }
}

static
BOOLEAN
W32kPlaceRect(
    _In_ const RECT *Rect,
    _In_ LONG OffsetX,
    _In_ LONG OffsetY,
    _In_ const RECT *Client,
    _Out_ PRECTL Out)
{
    LONGLONG Left = max((LONGLONG)Rect->left + OffsetX, (LONGLONG)Client->left);
    LONGLONG Top = max((LONGLONG)Rect->top + OffsetY, (LONGLONG)Client->top);
    LONGLONG Right = min((LONGLONG)Rect->right + OffsetX, (LONGLONG)Client->right);
    LONGLONG Bottom = min((LONGLONG)Rect->bottom + OffsetY, (LONGLONG)Client->bottom);

    if (Left >= Right || Top >= Bottom)
        return FALSE;
    Out->left = (LONG)Left;
    Out->top = (LONG)Top;
    Out->right = (LONG)Right;
    Out->bottom = (LONG)Bottom;
    return TRUE;
}

VOID
W32kFillFrameBlur(
    _In_ PW32K_REDIRECTION Redirection,
    _Inout_ PDWM_WIN Out,
    _Inout_updates_(DWM_MAX_BLUR_RECTS) PRECTL BlurRects,
    _Inout_ PULONG BlurCount)
{
    const W32K_DWM_BLUR *Blur = &Redirection->Blur;
    PW32K_WINDOW Window = Redirection->Window;
    const RECT *Rects;
    RECT Client;
    LONG OffsetX = 0;
    LONG OffsetY = 0;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(*BlurCount <= DWM_MAX_BLUR_RECTS);
    ASSERT((Blur->Flags & ~W32K_BLUR_STATE_FLAGS) == 0);
    ASSERT((Blur->Count == 0) == (Blur->Rects == NULL));

    Out->BlurFlags = Blur->Flags;
    Out->BlurRectBase = *BlurCount;
    Out->BlurRectCount = 0;
    Out->ProgressiveBlur = 0;
    if (!(Blur->Flags & DWM_BLUR_ENABLE))
        return;
    W32kFillBackgroundEffect(Window, Out);

    Client.left = Window->ClientRect.left - Window->WindowRect.left;
    Client.top = Window->ClientRect.top - Window->WindowRect.top;
    Client.right = Window->ClientRect.right - Window->WindowRect.left;
    Client.bottom = Window->ClientRect.bottom - Window->WindowRect.top;
    if (!Blur->Region)
    {
        if (Client.left == 0 && Client.top == 0 && Client.right == Window->WindowRect.right - Window->WindowRect.left &&
            Client.bottom == Window->WindowRect.bottom - Window->WindowRect.top)
        {
            Out->BlurFlags |= DWM_BLUR_REGION_ENTIRE_WINDOW;
            return;
        }
        Rects = &Client;
        Count = 1;
    }
    else
    {
        Rects = Blur->Rects;
        Count = Blur->Count;
        OffsetX = Client.left;
        OffsetY = Client.top;
    }
    if (Count > DWM_MAX_BLUR_RECTS - *BlurCount)
    {
        /* FIXME: a blur region with more rectangles than the frame has room for blurs its bounding box */
        if (*BlurCount == DWM_MAX_BLUR_RECTS)
            return;
        Rects = &Blur->Bounds;
        Count = 1;
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (W32kPlaceRect(&Rects[Index], OffsetX, OffsetY, &Client, &BlurRects[*BlurCount]))
            (*BlurCount)++;
    }
    ASSERT(*BlurCount <= DWM_MAX_BLUR_RECTS);
    Out->BlurRectCount = *BlurCount - Out->BlurRectBase;
}

VOID
W32kFillFrameShape(
    _In_ PW32K_REDIRECTION Redirection,
    _Inout_ PDWM_WIN Out,
    _Inout_updates_(DWM_MAX_SHAPE_RECTS) PRECTL ShapeRects,
    _Inout_ PULONG ShapeCount)
{
    PW32K_WINDOW Window = Redirection->Window;
    const W32K_RGN *Region = Window->WindowRegion;
    const RECT *Rects;
    RECT Bounds;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(*ShapeCount <= DWM_MAX_SHAPE_RECTS);

    Out->LayerFlags &= ~DWM_WINDOW_SHAPED;
    Out->ShapeRectBase = *ShapeCount;
    Out->ShapeRectCount = 0;
    /* No other monitor shows the part the monitor of a maximized window cuts off */
    if (Region == NULL || (Window->MonitorRegion && W32kGetSystemMetric(SM_CMONITORS) <= 1))
        return;

    Bounds.left = 0;
    Bounds.top = 0;
    Bounds.right = Window->WindowRect.right - Window->WindowRect.left;
    Bounds.bottom = Window->WindowRect.bottom - Window->WindowRect.top;
    Count = Region->Count;
    Rects = Count != 0 ? W32kRgnRects(Region) : NULL;
    if (Count > DWM_MAX_SHAPE_RECTS - *ShapeCount)
    {
        /* FIXME: a window region with more rectangles than the frame has room for shows its bounding box, or the whole window once the frame is full */
        if (*ShapeCount == DWM_MAX_SHAPE_RECTS)
            return;
        Rects = &Region->Extents;
        Count = 1;
    }
    Out->LayerFlags |= DWM_WINDOW_SHAPED;
    for (Index = 0; Index < Count; Index++)
    {
        if (W32kPlaceRect(&Rects[Index], 0, 0, &Bounds, &ShapeRects[*ShapeCount]))
            (*ShapeCount)++;
    }
    ASSERT(*ShapeCount <= DWM_MAX_SHAPE_RECTS);
    Out->ShapeRectCount = *ShapeCount - Out->ShapeRectBase;
}

VOID
W32kCompositionWindowChanged(
    _In_ PW32K_WINDOW Window)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_REDIRECTION Redirection = Window->Redirection;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Redirection == NULL)
    {
        W32kWakeForChildFrames(State, Window);
        return;
    }
    ASSERT(Redirection->Window == Window);
    W32kFlipLookChanged(State, Window);
    Redirection->WholeDamaged = TRUE;
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, FALSE);
    W32kUnlockDamage(State);
}

static
NTSTATUS
W32kCaptureBlurRegion(
    _In_ HRGN Handle,
    _Out_ PRECT *Rects,
    _Out_ PULONG Count,
    _Out_ PRECT Bounds)
{
    PW32K_REGION Region;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG RegionCount;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    *Rects = NULL;
    *Count = 0;
    RtlZeroMemory(Bounds, sizeof(*Bounds));
    Region = W32kReferenceRegion(Handle);
    if (Region == NULL)
        return STATUS_INVALID_HANDLE;

    W32kLockRegions();
    RegionCount = Region->Rgn.Count;
    if (RegionCount != 0 && sizeof(RECT) > MAXSIZE_T / RegionCount)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    else if (RegionCount != 0)
    {
        *Rects = ExAllocatePoolWithTag(PagedPool, (SIZE_T)RegionCount * sizeof(RECT), W32K_TAG_COMPOSE);
        if (*Rects == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            RtlCopyMemory(*Rects, W32kRgnRects(&Region->Rgn), (SIZE_T)RegionCount * sizeof(RECT));
            *Count = RegionCount;
            *Bounds = Region->Rgn.Extents;
        }
    }
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    return Status;
}

static
NTSTATUS
W32kSetBlurLocked(
    _In_ const DWM_BLUR_REQUEST *Request,
    _Inout_ PRECT *Rects,
    _In_ ULONG Count,
    _In_ const RECT *Bounds)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_REDIRECTION Redirection;
    PW32K_WINDOW TopLevel;
    PW32K_WINDOW Window;
    PW32K_DWM_BLUR Blur;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Count == 0) == (*Rects == NULL));

    if (State->Compositor == NULL)
        return STATUS_DEVICE_NOT_READY;
    Window = W32kValidateWindow((HWND)(ULONG_PTR)Request->Window);
    if (Window == NULL)
        return STATUS_INVALID_HANDLE;
    TopLevel = W32kRedirectionTopLevel(Window);
    if (TopLevel != Window || !W32kIsComposedTopLevel(TopLevel))
    {
        /* FIXME: blur behind a child window, the desktop window or a window of the compositor is accepted and not drawn */
        return STATUS_SUCCESS;
    }
    /* TODO: refuse a window of another process if the caller may not change it */
    Redirection = W32kGetCompositionEntry(TopLevel);
    if (Redirection == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Blur = &Redirection->Blur;
    if (Request->Flags & DWM_BLUR_REQUEST_ENABLE)
    {
        if (Request->Enable)
            Blur->Flags |= DWM_BLUR_ENABLE;
        else
            Blur->Flags &= ~DWM_BLUR_ENABLE;
    }
    if (Request->Flags & DWM_BLUR_REQUEST_TRANSITION)
    {
        if (Request->TransitionOnMaximized)
            Blur->Flags |= DWM_BLUR_TRANSITION_ON_MAXIMIZED;
        else
            Blur->Flags &= ~DWM_BLUR_TRANSITION_ON_MAXIMIZED;
    }
    if (Request->Flags & DWM_BLUR_REQUEST_REGION)
    {
        if (Blur->Rects != NULL)
            ExFreePoolWithTag(Blur->Rects, W32K_TAG_COMPOSE);
        Blur->Region = Request->Region != 0;
        Blur->Rects = *Rects;
        Blur->Count = Count;
        Blur->Bounds = *Bounds;
        *Rects = NULL;
    }

    W32kFlipLookChanged(State, Redirection->Window);
    /* What the blur shows lies anywhere behind the window */
    Redirection->WholeDamaged = TRUE;
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, TRUE);
    W32kUnlockDamage(State);
    return STATUS_SUCCESS;
}

NTSTATUS
W32kDwmSetBlurRequest(
    _In_ PVOID User)
{
    DWM_BLUR_REQUEST Request;
    PRECT Rects = NULL;
    ULONG Count = 0;
    NTSTATUS Status;
    RECT Bounds;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(Request), sizeof(ULONG));
        Request = *(volatile DWM_BLUR_REQUEST *)User;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.StructSize != sizeof(Request) || Request.Flags == 0 ||
        (Request.Flags & ~DWM_BLUR_REQUEST_VALID_FLAGS) != 0 || Request.Window == 0 ||
        Request.Window > (ULONGLONG)MAXULONG_PTR || Request.Region > (ULONGLONG)MAXULONG_PTR)
    {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(&Bounds, sizeof(Bounds));
    if ((Request.Flags & DWM_BLUR_REQUEST_REGION) && Request.Region != 0)
    {
        Status = W32kCaptureBlurRegion((HRGN)(ULONG_PTR)Request.Region, &Rects, &Count, &Bounds);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    W32kEnterUserExclusive();
    Status = W32kSetBlurLocked(&Request, &Rects, Count, &Bounds);
    W32kLeaveUser();

    if (Rects != NULL)
        ExFreePoolWithTag(Rects, W32K_TAG_COMPOSE);
    return Status;
}

/* Cloaking a window or uncloaking it does the same to every window it owns */
static
VOID
W32kMarkCloakedLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Cloak)
{
    PW32K_WINDOW Other;
    PW32K_WINDOW Owner;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Parent != NULL);
    ASSERT(Window->Parent->Flags & W32K_WINDOW_DESKTOP);

    for (Link = Window->Parent->Children.Flink; Link != &Window->Parent->Children; Link = Link->Flink)
    {
        Other = CONTAINING_RECORD(Link, W32K_WINDOW, SiblingLink);
        for (Owner = Other; Owner != NULL && Owner != Window; Owner = Owner->Owner)
            ;
        if (Owner == NULL || !(Other->Flags & W32K_WINDOW_CLOAKED) == !Cloak)
            continue;
        Other->Flags ^= W32K_WINDOW_CLOAKED;
        W32kCompositionWindowChanged(Other);
    }
}

VOID
W32kInheritCloak(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Owner == NULL || !(Window->Owner->Flags & W32K_WINDOW_CLOAKED))
        return;
    if (Window->Parent == NULL || !(Window->Parent->Flags & W32K_WINDOW_DESKTOP))
        return;
    Window->Flags |= W32K_WINDOW_CLOAKED;
    W32kCompositionWindowChanged(Window);
    W32kMarkCloakedLocked(Window, TRUE);
}

NTSTATUS
W32kDwmCloakRequest(
    _In_ HWND Handle,
    _In_ BOOLEAN Cloak)
{
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || Window->Parent == NULL || !(Window->Parent->Flags & W32K_WINDOW_DESKTOP))
        Status = STATUS_INVALID_HANDLE;
    else if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
        Status = STATUS_ACCESS_DENIED;
    else if (!Cloak && Window->Owner != NULL && (Window->Owner->Flags & W32K_WINDOW_CLOAKED))
        Status = STATUS_INVALID_PARAMETER;
    else
        W32kMarkCloakedLocked(Window, Cloak);
    W32kLeaveUser();
    return Status;
}

INT
W32kDwmIsCloakedRequest(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    INT Cloaked;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    Cloaked = (Window != NULL && (Window->Flags & W32K_WINDOW_CLOAKED)) ? 1 : 0;
    W32kLeaveUser();
    return Cloaked;
}
