/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window DCs: the DC cache, class and private DCs, and visible regions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdi/gdip.h"
#include "dpivirt.h"

#define W32K_TAG_DCE 'oK3W'

#define W32K_DCX_CLIP_FLAGS (DCX_PARENTCLIP | DCX_CLIPSIBLINGS | DCX_CLIPCHILDREN | DCX_WINDOW)
#define W32K_DCX_USER_FLAGS (W32K_DCX_CLIP_FLAGS | DCX_NORESETATTRS | DCX_LOCKWINDOWUPDATE)
#define W32K_DCX_REGION_FLAGS (DCX_INTERSECTRGN | DCX_EXCLUDERGN)

struct _W32K_DCE
{
    LIST_ENTRY Link;
    HDC Handle;
    PW32K_DC Dc;
    PW32K_WINDOW Window;
    PW32K_CLASS Class;
    PW32K_THREAD Thread;
    PW32K_REGION Clip;
    HRGN ClipHandle;
    ULONG Flags;
    BOOLEAN InUse;
    BOOLEAN Own;
};

typedef struct _W32K_DCE_SESSION
{
    LIST_ENTRY W32kDces;
} W32K_DCE_SESSION;

W32K_DEFINE_SESSION_PART(W32kDceSession, W32K_DCE_SESSION, NULL);

#define W32kDceSessionOf() W32K_FULL_SESSION(W32kDceSession, W32K_DCE_SESSION)
#define W32kDces (W32kDceSessionOf()->W32kDces)

VOID
W32kInitializeDces(VOID)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    InitializeListHead(&W32kDces);
}

static
BOOLEAN
W32kIsDesktop(
    _In_ PW32K_WINDOW Window)
{
    return (Window->Flags & W32K_WINDOW_DESKTOP) != 0;
}

static
BOOLEAN
W32kIsDceWindowVisible(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Current;

    for (Current = Window; Current != NULL; Current = Current->Parent)
    {
        if (!(Current->Style & WS_VISIBLE) || (Current->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            return FALSE;
        if (Current->Parent != NULL && (Current->Parent->Style & WS_MINIMIZE))
            return FALSE;
        if (Current->Parent == NULL && !W32kIsDesktop(Current))
            return FALSE;
    }
    return TRUE;
}

VOID
W32kClientAreaRect(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Rect)
{
    Rect->left = max(Window->ClientRect.left, Window->WindowRect.left);
    Rect->top = max(Window->ClientRect.top, Window->WindowRect.top);
    Rect->right = min(Window->ClientRect.right, Window->WindowRect.right);
    Rect->bottom = min(Window->ClientRect.bottom, Window->WindowRect.bottom);
    if (Rect->right < Rect->left)
        Rect->right = Rect->left;
    if (Rect->bottom < Rect->top)
        Rect->bottom = Rect->top;
}

static
BOOLEAN
W32kClipWindowRegion(
    _In_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region,
    _In_ INT Mode)
{
    W32K_RGN Shape;
    BOOLEAN Result;

    ASSERT(Window->WindowRegion != NULL);

    /* The window region is relative to the window rectangle and limited to it */
    W32kRgnInitialize(&Shape);
    Result = W32kRgnCopy(&Shape, Window->WindowRegion);
    if (Result)
    {
        W32kRgnOffset(&Shape, Window->WindowRect.left, Window->WindowRect.top);
        Result = W32kRgnCombineRect(&Shape, &Shape, &Window->WindowRect, RGN_AND) &&
                 W32kRgnCombine(Region, Region, &Shape, Mode);
    }
    W32kRgnFree(&Shape);
    return Result;
}

/* Such a child shows nothing, so the windows beneath it draw as if it was not there */
BOOLEAN
W32kIsLayeredWithoutPicture(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());

    if (!(Window->ExStyle & WS_EX_LAYERED) || Window->Parent == NULL || W32kIsDesktop(Window->Parent))
        return FALSE;
    return (Window->ExStyle & WS_EX_NOREDIRECTIONBITMAP) ||
           !(Window->Flags & (W32K_WINDOW_LAYERED_INFO | W32K_WINDOW_LAYERED_DRAWN));
}

static
BOOLEAN
W32kClipChildWindows(
    _In_ PW32K_WINDOW Parent,
    _In_opt_ PW32K_WINDOW Last,
    _Inout_ PW32K_RGN Region)
{
    PW32K_WINDOW Child;
    PLIST_ENTRY Entry;

    for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
    {
        Child = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Child == Last)
            break;
        if (!(Child->Style & WS_VISIBLE) || (Child->ExStyle & WS_EX_TRANSPARENT) || W32kIsLayeredWithoutPicture(Child) ||
            W32kHasLayer(Child))
        {
            continue;
        }
        if (Child->WindowRegion != NULL)
        {
            if (!W32kClipWindowRegion(Child, Region, RGN_DIFF))
                return FALSE;
        }
        else if (!W32kRgnCombineRect(Region, Region, &Child->WindowRect, RGN_DIFF))
        {
            return FALSE;
        }
        if (W32kRgnComplexity(Region) == NULLREGION)
            break;
    }
    return TRUE;
}

static
BOOLEAN
W32kIsClippedToSiblings(
    _In_ PW32K_WINDOW Window)
{
    return (Window->Style & WS_CLIPSIBLINGS) && Window->Parent != NULL && !W32kHasLayer(Window) &&
           !W32kIsInCompositedWindow(Window);
}

BOOLEAN
W32kClipToPlace(
    _In_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (Window->WindowRegion != NULL && !W32kClipWindowRegion(Window, Region, RGN_AND))
        return FALSE;
    return !W32kIsClippedToSiblings(Window) || W32kClipChildWindows(Window->Parent, Window, Region);
}

BOOLEAN
W32kClipSiblingWindow(
    _In_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (!W32kIsClippedToSiblings(Window) || !(Window->Style & WS_VISIBLE) ||
        (Window->ExStyle & WS_EX_TRANSPARENT) || W32kIsLayeredWithoutPicture(Window))
    {
        return TRUE;
    }
    if (Window->WindowRegion != NULL)
        return W32kClipWindowRegion(Window, Region, RGN_DIFF);
    return W32kRgnCombineRect(Region, Region, &Window->WindowRect, RGN_DIFF);
}

/* Whatever the styles say, for a window that the compositor draws over the bitmap of the windows above it */
#define W32K_DCX_CLIPABOVE 0x00020000UL

/* Holder is the window whose bitmap takes the drawing, NULL for the screen */
static
BOOLEAN
W32kComputeVisibleRegion(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Flags,
    _In_opt_ PW32K_WINDOW Holder,
    _Inout_ PW32K_RGN Region)
{
    PW32K_WINDOW Current;
    PW32K_WINDOW Parent;
    BOOLEAN ClipSiblings;
    RECT Rect;

    ASSERT(W32kIsUserLocked());

    if (Flags & DCX_PARENTCLIP)
        Flags &= ~DCX_CLIPSIBLINGS;
    W32kRgnSetRect(Region, 0, 0, 0, 0);
    if (!W32kIsDceWindowVisible(Window) || W32kIsLayeredWithoutPicture(Window))
        return TRUE;
    /* FIXME: until the first SwitchDesktop every desktop draws; which desktop Windows shows then is not measured */
    if (!W32kIsInputDesktop(Window->Desktop))
        return TRUE;
    /* Nothing of a window under LockWindowUpdate reaches the screen, except through DCX_LOCKWINDOWUPDATE */
    if (!(Flags & DCX_LOCKWINDOWUPDATE) && W32kIsUpdateLocked(Window))
        return TRUE;
    if (W32kIsDesktop(Window))
    {
        W32kRgnSetRect(Region, Window->WindowRect.left, Window->WindowRect.top, Window->WindowRect.right,
                       Window->WindowRect.bottom);
        return TRUE;
    }

    if ((Flags & DCX_PARENTCLIP) && Window->Parent != NULL && !W32kIsDesktop(Window->Parent))
        W32kClientAreaRect(Window->Parent, &Rect);
    else if (Flags & DCX_WINDOW)
        Rect = Window->WindowRect;
    else
        W32kClientAreaRect(Window, &Rect);
    W32kRgnSetRect(Region, Rect.left, Rect.top, Rect.right, Rect.bottom);
    if (Window->WindowRegion != NULL && !W32kClipWindowRegion(Window, Region, RGN_AND))
        return FALSE;

    if ((Flags & DCX_CLIPCHILDREN) && !W32kClipChildWindows(Window, NULL, Region))
        return FALSE;

    Current = Window;
    ClipSiblings = (Flags & (DCX_CLIPSIBLINGS | W32K_DCX_CLIPABOVE)) != 0;
    while (Current->Parent != NULL && W32kRgnComplexity(Region) != NULLREGION)
    {
        Parent = Current->Parent;
        if (Current == Holder)
        {
            /* Only UpdateLayeredWindow changes the picture it gave the window */
            if ((Current->Flags & W32K_WINDOW_LAYERED_DRAWN) && !W32kIsWindowPrinting(Current))
                W32kRgnSetRect(Region, 0, 0, 0, 0);
            break;
        }
        if ((ClipSiblings || W32kIsDesktop(Parent)) && !W32kClipChildWindows(Parent, Current, Region))
            return FALSE;
        if (W32kIsDesktop(Parent))
        {
            Rect = Parent->WindowRect;
        }
        else
        {
            W32kClientAreaRect(Parent, &Rect);
        }
        if (!W32kRgnCombineRect(Region, Region, &Rect, RGN_AND))
            return FALSE;
        if (W32kIsDesktop(Parent))
            break;
        Current = Parent;
        ClipSiblings = (Current->Style & WS_CLIPSIBLINGS) || (Flags & W32K_DCX_CLIPABOVE);
    }
    return TRUE;
}

static
VOID
W32kDceDeviceRect(
    _In_ PW32K_DCE Dce,
    _Out_ PRECT Device)
{
    ASSERT(Dce->Window != NULL);

    if ((Dce->Flags & DCX_WINDOW) || W32kIsDesktop(Dce->Window))
        *Device = Dce->Window->WindowRect;
    else
        *Device = Dce->Window->ClientRect;
}

static
PW32K_SURFACE
W32kDceRedirection(
    _In_ PW32K_DCE Dce,
    _Out_ PPOINT Origin)
{
    PW32K_REDIRECTION Redirection;
    PW32K_SURFACE Surface;
    PW32K_WINDOW Holder;

    ASSERT(W32kIsUserLockedExclusive());

    Origin->x = 0;
    Origin->y = 0;
    Holder = W32kRedirectionHolder(Dce->Window);
    if (Holder == NULL)
        return NULL;
    Redirection = W32kCreateOrGetRedirectionBitmap(Holder);
    if (Redirection == NULL)
        return NULL;
    Surface = W32kRedirectionSurface(Redirection);
    /* FIXME: GDI drawing into a WS_EX_NOREDIRECTIONBITMAP window reaches the primary surface instead of nowhere */
    if (Surface == NULL)
        return NULL;
    Origin->x = Holder->WindowRect.left;
    Origin->y = Holder->WindowRect.top;
    return Surface;
}

/* The system DPI when the DC draws into the part of the picture that is kept at 96 DPI: everything but the frame of the
 * top-level window */
static
ULONG
W32kFrameVirtualDpi(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Window);

    if (TopLevel == NULL || (Window == TopLevel && !(TopLevel->Flags & W32K_WINDOW_LAYERED_DRAWN)))
        return 0;
    return W32kWindowVirtualDpi(TopLevel);
}

static
ULONG
W32kDceVirtualDpi(
    _In_ PW32K_DCE Dce)
{
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Dce->Window);

    ASSERT(TopLevel != NULL);
    if (W32kRedirectionHolder(Dce->Window) != TopLevel)
        return 0;
    return (Dce->Flags & DCX_WINDOW) ? W32kFrameVirtualDpi(Dce->Window) : W32kWindowVirtualDpi(TopLevel);
}

/* From screen pixels to the picture of the window; the offset gives the logical screen position back */
static
VOID
W32kMapDceToContent(
    _In_ PW32K_WINDOW TopLevel,
    _In_ ULONG Dpi,
    _Inout_ PW32K_RGN Region,
    _Inout_ PRECT Device,
    _Out_ PPOINT ScreenOffset)
{
    POINT Physical;
    POINT Offset;
    RECT Area;
    SIZE Size;

    W32kDpiContentArea(TopLevel, &TopLevel->WindowRect, &TopLevel->ClientRect, &Area, &Size);
    Physical.x = Area.left;
    Physical.y = Area.top;
    Offset.x = Area.left - TopLevel->WindowRect.left;
    Offset.y = Area.top - TopLevel->WindowRect.top;
    ScreenOffset->x = W32kDpiToLogical(Area.left, Dpi) - Offset.x;
    ScreenOffset->y = W32kDpiToLogical(Area.top, Dpi) - Offset.y;

    W32kRgnOffset(Region, -Physical.x, -Physical.y);
    if (!W32kDpiConvertRegion(Region, Physical, Dpi, TRUE))
        W32kRgnSetRect(Region, 0, 0, 0, 0);
    W32kRgnOffset(Region, Offset.x, Offset.y);
    Area.left = Offset.x;
    Area.top = Offset.y;
    Area.right = Offset.x + max(Size.cx, 0);
    Area.bottom = Offset.y + max(Size.cy, 0);
    if (!W32kRgnCombineRect(Region, Region, &Area, RGN_AND))
        W32kRgnSetRect(Region, 0, 0, 0, 0);
    W32kDpiRectToLogical(Device, Dpi);
    W32kOffsetRect(Device, -ScreenOffset->x, -ScreenOffset->y);
}

static
VOID
W32kUpdateDceVisibleRegion(
    _Inout_ PW32K_DCE Dce)
{
    PW32K_SURFACE Surface;
    W32K_RGN Region;
    W32K_RGN Clip;
    RECT Device;
    POINT Origin;
    BOOLEAN Valid;
    ULONG Dpi;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Dce->Window != NULL);

    Surface = W32kDceRedirection(Dce, &Origin);
    W32kRgnInitialize(&Region);
    Valid = W32kComputeVisibleRegion(Dce->Window, Dce->Flags,
                                     Surface != NULL ? W32kRedirectionHolder(Dce->Window) : NULL, &Region);
    if (Valid && (Dce->Flags & W32K_DCX_REGION_FLAGS))
    {
        W32kRgnInitialize(&Clip);
        if (Dce->Clip != NULL)
        {
            W32kLockRegions();
            Valid = W32kRgnCopy(&Clip, &Dce->Clip->Rgn);
            W32kUnlockRegions();
        }
        if (Valid)
            Valid = W32kRgnCombine(&Region, &Region, &Clip, (Dce->Flags & DCX_INTERSECTRGN) ? RGN_AND : RGN_DIFF);
        W32kRgnFree(&Clip);
    }
    if (!Valid)
        W32kRgnSetRect(&Region, 0, 0, 0, 0);
    W32kDceDeviceRect(Dce, &Device);
    if (Surface == NULL)
    {
        Origin.x = 0;
        Origin.y = 0;
    }
    else if ((Dpi = W32kDceVirtualDpi(Dce)) != 0)
    {
        W32kMapDceToContent(W32kRedirectionTopLevel(Dce->Window), Dpi, &Region, &Device, &Origin);
    }
    else
    {
        W32kRgnOffset(&Region, -Origin.x, -Origin.y);
        W32kOffsetRect(&Device, -Origin.x, -Origin.y);
    }
    W32kRedirectDc(Dce->Dc, Surface, &Region, &Device, Origin);
    W32kRgnFree(&Region);
}

static
BOOLEAN
W32kIsDceActive(
    _In_ PW32K_DCE Dce)
{
    if (Dce->Window == NULL)
        return FALSE;
    return !(Dce->Flags & DCX_CACHE) || Dce->InUse;
}

VOID
W32kChangeRedirectionParentInDces(
    _In_ PW32K_WINDOW Holder)
{
    PLIST_ENTRY Entry;
    PW32K_DCE Dce;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Holder->Redirection != NULL);

    for (Entry = W32kDces.Flink; Entry != &W32kDces; Entry = Entry->Flink)
    {
        Dce = CONTAINING_RECORD(Entry, W32K_DCE, Link);
        if (W32kIsDceActive(Dce) && W32kRedirectionHolder(Dce->Window) == Holder)
            W32kUpdateDceVisibleRegion(Dce);
    }
}

VOID
W32kReleaseRedirectedDces(
    _In_ PW32K_SURFACE Surface)
{
    static const POINT Unmoved = { 0, 0 };
    PLIST_ENTRY Entry;
    PW32K_DCE Dce;
    RECT Device;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = W32kDces.Flink; Entry != &W32kDces; Entry = Entry->Flink)
    {
        Dce = CONTAINING_RECORD(Entry, W32K_DCE, Link);
        if (!W32kIsDcRedirectedTo(Dce->Dc, Surface))
            continue;
        if (Dce->Window != NULL)
            W32kDceDeviceRect(Dce, &Device);
        else
            RtlZeroMemory(&Device, sizeof(Device));
        W32kRedirectDc(Dce->Dc, NULL, NULL, &Device, Unmoved);
    }
}

VOID
W32kInvalidateDces(VOID)
{
    PLIST_ENTRY Entry;
    PW32K_DCE Dce;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = W32kDces.Flink; Entry != &W32kDces; Entry = Entry->Flink)
    {
        Dce = CONTAINING_RECORD(Entry, W32K_DCE, Link);
        if (W32kIsDceActive(Dce))
            W32kUpdateDceVisibleRegion(Dce);
    }
}

static
VOID
W32kDeleteDceClip(
    _Inout_ PW32K_DCE Dce,
    _In_ BOOLEAN DeleteHandle)
{
    PW32K_REGION Clip = Dce->Clip;
    HRGN Handle = Dce->ClipHandle;

    Dce->Flags &= ~W32K_DCX_REGION_FLAGS;
    Dce->Clip = NULL;
    Dce->ClipHandle = NULL;
    if (Clip == NULL)
        return;
    if (DeleteHandle)
        W32kDeleteGdiHandle(Handle, W32kGdiTypeRegion);
    W32kDereferenceGdiObject(Clip);
}

static
PW32K_DCE
W32kAllocateDce(
    _In_ ULONG Flags)
{
    PW32K_DCE Dce;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Dce = ExAllocatePoolZero(PagedPool, sizeof(*Dce), W32K_TAG_DCE);
    if (Dce == NULL)
        return NULL;
    Dce->Dc = W32kCreatePrimaryDc(W32kDcDisplay, TRUE, &Dce->Handle);
    if (Dce->Dc == NULL)
    {
        ExFreePoolWithTag(Dce, W32K_TAG_DCE);
        return NULL;
    }
    Dce->Dc->Dce = Dce;
    Dce->Flags = Flags;
    InsertTailList(&W32kDces, &Dce->Link);
    return Dce;
}

static
VOID
W32kDestroyDce(
    _Inout_ PW32K_DCE Dce)
{
    PW32K_DC Dc = Dce->Dc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Dc->Dce == Dce);

    RemoveEntryList(&Dce->Link);
    W32kDeleteDceClip(Dce, TRUE);
    Dc->Dce = NULL;
    W32kSetDcOwner(Dc, FALSE);
    W32kDeleteGdiHandle(Dce->Handle, W32kGdiTypeDc);
    W32kDereferenceGdiObject(Dc);
    ExFreePoolWithTag(Dce, W32K_TAG_DCE);
}

static
VOID
W32kReleaseCacheDce(
    _Inout_ PW32K_DCE Dce)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Dce->Flags & DCX_CACHE);
    ASSERT(Dce->InUse);

    if (!(Dce->Flags & DCX_NORESETATTRS))
        W32kResetDc(Dce->Dc);
    W32kDeleteDceClip(Dce, TRUE);
    W32kEnableDc(Dce->Dc, FALSE);
    W32kSetDcOwner(Dce->Dc, FALSE);
    Dce->InUse = FALSE;
    Dce->Thread = NULL;
    Dce->Window = NULL;
    Dce->Flags = DCX_CACHE;
}

static
BOOLEAN
W32kReleaseDce(
    _Inout_ PW32K_DCE Dce,
    _In_ BOOLEAN EndPaint)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Dce->Window == NULL || ((Dce->Flags & DCX_CACHE) && !Dce->InUse))
        return FALSE;
    if (Dce->Flags & DCX_CACHE)
    {
        W32kReleaseCacheDce(Dce);
        return TRUE;
    }
    if (EndPaint && (Dce->Flags & W32K_DCX_REGION_FLAGS))
    {
        W32kDeleteDceClip(Dce, TRUE);
        W32kUpdateDceVisibleRegion(Dce);
    }
    return TRUE;
}

/* CS_OWNDC gives a window a DC of its own when it is created; with CS_CLASSDC the first window makes the DC of its class */
BOOLEAN
W32kCreateWindowDce(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_CLASS Class = Window->Class;
    PW32K_DCE Dce;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Dce == NULL);

    if (Class == NULL || Window->Thread == NULL || W32kIsDesktop(Window) || !(Class->Style & (CS_OWNDC | CS_CLASSDC)) ||
        (!(Class->Style & CS_OWNDC) && Class->Dce != NULL))
    {
        return TRUE;
    }
    Dce = W32kAllocateDce(0);
    if (Dce == NULL)
        return FALSE;
    if (!W32kSetDcOwner(Dce->Dc, TRUE))
    {
        W32kDestroyDce(Dce);
        return FALSE;
    }
    if (Class->Style & CS_OWNDC)
    {
        Dce->Own = TRUE;
        Dce->Window = Window;
        if (Window->Style & WS_CLIPCHILDREN)
            Dce->Flags |= DCX_CLIPCHILDREN;
        if (Window->Style & WS_CLIPSIBLINGS)
            Dce->Flags |= DCX_CLIPSIBLINGS;
    }
    if ((Class->Style & CS_CLASSDC) && Class->Dce == NULL)
    {
        Dce->Class = Class;
        Class->Dce = Dce;
    }
    Window->Dce = Dce;
    return TRUE;
}

/* The DC of the window that the class style names, or without DCX_USESTYLE the one made for this window; NULL when there is none */
PW32K_DCE
W32kGetWindowDce(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN UseStyle)
{
    PW32K_CLASS Class = Window->Class;
    PW32K_DCE Dce = Window->Dce;

    ASSERT(W32kIsUserLocked());

    if (!UseStyle || (Dce != NULL && Dce->Own))
        return Dce;
    return Class != NULL && !(Class->Style & CS_OWNDC) ? Class->Dce : NULL;
}

static
PW32K_DCE
W32kGetCacheDce(VOID)
{
    PLIST_ENTRY Entry;
    PW32K_DCE Dce;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = W32kDces.Flink; Entry != &W32kDces; Entry = Entry->Flink)
    {
        Dce = CONTAINING_RECORD(Entry, W32K_DCE, Link);
        if ((Dce->Flags & DCX_CACHE) && !Dce->InUse)
        {
            ASSERT(Dce->Window == NULL);
            return Dce;
        }
    }
    return W32kAllocateDce(DCX_CACHE);
}

static
ULONG
W32kFixupDcFlags(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Flags)
{
    PW32K_WINDOW Parent = Window->Parent;

    if ((Flags & DCX_PARENTCLIP) || W32kIsDesktop(Window) || Window->Thread == NULL ||
        PsGetThreadProcess(Window->Thread->Thread) != PsGetCurrentProcess() ||
        ((Flags & W32K_DCX_USESTYLE) &&
         ((Flags & DCX_WINDOW) || Window->Class == NULL || !(Window->Class->Style & (CS_OWNDC | CS_CLASSDC)))))
    {
        Flags |= DCX_CACHE;
    }

    if (Flags & W32K_DCX_USESTYLE)
    {
        Flags &= ~(DCX_CLIPCHILDREN | DCX_CLIPSIBLINGS | DCX_PARENTCLIP);
        if (Window->Style & WS_CLIPSIBLINGS)
            Flags |= DCX_CLIPSIBLINGS;
        if (!(Flags & DCX_WINDOW))
        {
            if (Window->Class != NULL && (Window->Class->Style & CS_PARENTDC))
                Flags |= DCX_PARENTCLIP;
            if ((Window->Style & WS_CLIPCHILDREN) && !(Window->Style & WS_MINIMIZE))
                Flags |= DCX_CLIPCHILDREN;
        }
    }

    if (Flags & DCX_WINDOW)
        Flags &= ~DCX_CLIPCHILDREN;

    if (Parent == NULL || W32kIsDesktop(Parent))
        Flags = (Flags & ~DCX_PARENTCLIP) | DCX_CLIPSIBLINGS;

    if (Flags & (DCX_CLIPSIBLINGS | DCX_CLIPCHILDREN))
        Flags &= ~DCX_PARENTCLIP;

    if ((Flags & DCX_PARENTCLIP) && (Window->Style & WS_VISIBLE) && (Parent->Style & WS_VISIBLE))
    {
        Flags &= ~DCX_CLIPCHILDREN;
        if (Parent->Style & WS_CLIPSIBLINGS)
            Flags |= DCX_CLIPSIBLINGS;
    }
    return Flags;
}

static
BOOLEAN
W32kSetDceClip(
    _Inout_ PW32K_DCE Dce,
    _In_opt_ HRGN Handle,
    _In_ ULONG Flags)
{
    PW32K_REGION Clip = NULL;

    if (Handle != NULL)
    {
        Clip = W32kReferenceRegion(Handle);
        if (Clip == NULL)
            return FALSE;
    }
    if (Dce->ClipHandle != Handle || ((Flags ^ Dce->Flags) & W32K_DCX_REGION_FLAGS))
    {
        W32kDeleteDceClip(Dce, TRUE);
    }
    else if (Dce->Clip != NULL)
    {
        W32kDereferenceGdiObject(Dce->Clip);
        Dce->Clip = NULL;
    }
    Dce->Clip = Clip;
    Dce->ClipHandle = Handle;
    Dce->Flags |= Flags & W32K_DCX_REGION_FLAGS;
    return TRUE;
}

static
HDC
W32kOpenWindowDc(
    _In_ PW32K_WINDOW Window,
    _In_opt_ HRGN ClipRegion,
    _In_ ULONG Flags)
{
    PW32K_DCE Dce;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Flags = W32kFixupDcFlags(Window, Flags);

    if (Flags & DCX_CACHE)
    {
        Dce = W32kGetCacheDce();
        if (Dce == NULL)
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return NULL;
        }
        if (!W32kSetDcOwner(Dce->Dc, TRUE))
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return NULL;
        }
        Dce->InUse = TRUE;
        Dce->Thread = W32kGetCurrentThread();
        W32kEnableDc(Dce->Dc, TRUE);
    }
    else
    {
        Dce = W32kGetWindowDce(Window, (Flags & W32K_DCX_USESTYLE) != 0);
        if (Dce == NULL)
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
        }
        Flags |= DCX_NORESETATTRS;
        if (Dce->Window != Window)
        {
            Dce->Flags &= ~W32K_DCX_REGION_FLAGS;
            if (Dce->Clip != NULL)
                W32kDereferenceGdiObject(Dce->Clip);
            Dce->Clip = NULL;
            Dce->ClipHandle = NULL;
        }
    }

    if ((Flags & W32K_DCX_REGION_FLAGS) && !W32kSetDceClip(Dce, ClipRegion, Flags))
        Flags &= ~W32K_DCX_REGION_FLAGS;

    if (Window->ExStyle & WS_EX_LAYOUTRTL)
        W32kSetDcLayout(Dce->Dc, LAYOUT_RTL);
    else if (Dce->Flags & DCX_CACHE)
        W32kSetDcLayout(Dce->Dc, 0);
    Dce->Window = Window;
    Dce->Flags = (Dce->Flags & ~W32K_DCX_USER_FLAGS) | (Flags & W32K_DCX_USER_FLAGS);
    W32kUpdateDceVisibleRegion(Dce);
    return Dce->Handle;
}

/* The window manager draws every frame in the pixels of the display, also where the picture is kept at 96 DPI */
HDC
W32kGetDcEx(
    _In_ PW32K_WINDOW Window,
    _In_opt_ HRGN ClipRegion,
    _In_ ULONG Flags)
{
    HDC Handle = W32kOpenWindowDc(Window, ClipRegion, Flags);
    ULONG Dpi;

    if (Handle != NULL && (Flags & DCX_WINDOW) && (Dpi = W32kFrameVirtualDpi(Window)) != 0)
        W32kScaleDc(Handle, Dpi, W32K_DEFAULT_DPI);
    return Handle;
}

VOID
W32kFreeWindowDces(
    _Inout_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Entry, Next;
    PW32K_DCE Dce = Window->Dce;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Window->Dce = NULL;
    if (Dce != NULL && Dce->Class == NULL)
    {
        ASSERT(Dce->Window == Window);
        W32kDestroyDce(Dce);
    }
    else if (Dce != NULL)
    {
        Dce->Own = FALSE;
    }

    for (Entry = W32kDces.Flink; Entry != &W32kDces; Entry = Next)
    {
        Next = Entry->Flink;
        Dce = CONTAINING_RECORD(Entry, W32K_DCE, Link);
        if (Dce->Window != Window)
            continue;
        if (Dce->Flags & DCX_CACHE)
        {
            ASSERT(Dce->InUse);
            W32kReleaseCacheDce(Dce);
        }
        else
        {
            ASSERT(Dce->Class != NULL);
            W32kDeleteDceClip(Dce, TRUE);
            Dce->Window = NULL;
        }
    }
    W32kInvalidateDces();
}

VOID
W32kFreeClassDce(
    _Inout_ PW32K_CLASS Class)
{
    PW32K_DCE Dce = Class->Dce;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Dce == NULL)
        return;
    ASSERT(Dce->Class == Class);
    ASSERT(Dce->Window == NULL);
    Class->Dce = NULL;
    W32kDestroyDce(Dce);
}

VOID
W32kReleaseThreadDces(
    _In_ PW32K_THREAD W32Thread)
{
    PLIST_ENTRY Entry;
    PW32K_DCE Dce;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = W32kDces.Flink; Entry != &W32kDces; Entry = Entry->Flink)
    {
        Dce = CONTAINING_RECORD(Entry, W32K_DCE, Link);
        if ((Dce->Flags & DCX_CACHE) && Dce->InUse && Dce->Thread == W32Thread)
            W32kReleaseCacheDce(Dce);
    }
}

BOOLEAN
NTAPI
W32kDeleteDce(
    _In_ HDC Handle)
{
    PW32K_DCE Dce;
    PW32K_DC Dc;
    BOOLEAN Result;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Dc = W32kReferenceDc(Handle);
    if (Dc == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Dce = Dc->Dce;
    W32kDereferenceGdiObject(Dc);
    if (Dce == NULL)
    {
        Result = W32kDeleteGdiHandle(Handle, W32kGdiTypeDc);
    }
    else
    {
        /* The DC goes back to the cache, which keeps its handle */
        if ((Dce->Flags & DCX_CACHE) && Dce->InUse)
            W32kReleaseCacheDce(Dce);
        Result = TRUE;
    }
    W32kLeaveUser();
    return Result;
}

static
PW32K_WINDOW
W32kDcWindow(
    _In_opt_ HWND Handle)
{
    PW32K_THREAD W32Thread;

    if (Handle != NULL)
        return W32kValidateWindow(Handle);
    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL || W32Thread->Desktop == NULL)
        return NULL;
    return W32kGetDesktopWindow(W32Thread->Desktop);
}

/* The DC keeps the converted region in place of the one of the program */
static
HRGN
W32kPhysicalClipRegion(
    _In_ HRGN Handle,
    _In_ ULONG Dpi)
{
    static const POINT Origin = { 0, 0 };
    HRGN Result = NULL;
    W32K_RGN Region;

    if (!W32kCaptureRegion(Handle, &Region))
        return Handle;
    if (W32kDpiConvertRegion(&Region, Origin, Dpi, FALSE))
        Result = NtGdiCreateRectRgn(0, 0, 0, 0);
    if (Result != NULL && !W32kStoreRegion(Result, &Region))
    {
        NtGdiDeleteObjectApp(Result);
        Result = NULL;
    }
    W32kRgnFree(&Region);
    if (Result == NULL)
        return Handle;
    NtGdiDeleteObjectApp(Handle);
    return Result;
}

HDC
NTAPI
NtUserGetDCEx(
    _In_opt_ HWND WindowHandle,
    _In_opt_ HANDLE ClipRegion,
    _In_ ULONG Flags)
{
    PW32K_WINDOW Window;
    HRGN Region = (HRGN)ClipRegion;
    HDC Result;
    ULONG Dpi;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kDcWindow(WindowHandle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0 && Region != NULL && (Flags & W32K_DCX_REGION_FLAGS))
        Region = W32kPhysicalClipRegion(Region, Dpi);
    Result = W32kOpenWindowDc(Window, Region, Flags);
    /* The program draws the frame of its window in logical pixels too */
    Dpi = W32kWindowVirtualDpi(Window);
    if (!(Flags & DCX_WINDOW) || Window != W32kRedirectionTopLevel(Window) ||
        (Window->Flags & W32K_WINDOW_LAYERED_DRAWN))
    {
        Dpi = 0;
    }
    if (Result != NULL)
        W32kSetDcFrameDpi(Result, Dpi);
    if (Result != NULL && Dpi != 0)
        W32kScaleDc(Result, W32K_DEFAULT_DPI, Dpi);
    W32kLeaveUser();
    return Result;
}

HDC
NTAPI
NtUserGetDC(
    _In_opt_ HWND WindowHandle)
{
    PAGED_CODE();

    if (WindowHandle == NULL)
        return NtUserGetDCEx(NULL, NULL, DCX_CACHE | DCX_WINDOW);
    return NtUserGetDCEx(WindowHandle, NULL, W32K_DCX_USESTYLE);
}

HDC
NTAPI
NtUserGetWindowDC(
    _In_opt_ HWND WindowHandle)
{
    PAGED_CODE();

    return NtUserGetDCEx(WindowHandle, NULL, W32K_DCX_USESTYLE | DCX_WINDOW);
}

BOOLEAN
W32kReleaseDc(
    _In_opt_ HDC Handle,
    _In_ BOOLEAN EndPaint)
{
    PW32K_DCE Dce;
    PW32K_DC Dc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Dc = (Handle != NULL) ? W32kReferenceDc(Handle) : NULL;
    if (Dc == NULL)
        return FALSE;
    Dce = Dc->Dce;
    W32kDereferenceGdiObject(Dc);
    return Dce != NULL && W32kReleaseDce(Dce, EndPaint);
}

BOOLEAN
W32kGetWindowVisibleRegion(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Flags,
    _Out_ PW32K_RGN Region)
{
    PW32K_WINDOW Holder;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    Holder = W32kRedirectionHolder(Window);
    if (Holder != NULL && !W32kHasLayer(Holder) && !W32kIsRedirectedTopLevel(Holder))
        Holder = NULL;
    W32kRgnInitialize(Region);
    if (W32kComputeVisibleRegion(Window, Flags, Holder, Region))
        return TRUE;
    W32kRgnFree(Region);
    return FALSE;
}

BOOLEAN
W32kGetWindowPlaceRegion(
    _In_ PW32K_WINDOW Window,
    _Out_ PW32K_RGN Region)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    return W32kGetWindowVisibleRegion(Window, DCX_WINDOW | (W32kIsClippedToSiblings(Window) ? DCX_CLIPSIBLINGS : 0),
                                      Region);
}

/* The client pixels of a window that the windows above it in its top-level window leave visible */
BOOLEAN
W32kGetWindowFrameRegion(
    _In_ PW32K_WINDOW Window,
    _Out_ PW32K_RGN Region)
{
    ULONG Flags = DCX_LOCKWINDOWUPDATE;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (Window->Style & WS_CLIPCHILDREN)
        Flags |= DCX_CLIPCHILDREN;
    if (Window->Style & WS_CLIPSIBLINGS)
        Flags |= DCX_CLIPSIBLINGS;
    W32kRgnInitialize(Region);
    if (W32kComputeVisibleRegion(Window, Flags, W32kRedirectionTopLevel(Window), Region))
        return TRUE;
    W32kRgnFree(Region);
    return FALSE;
}

/* The pixels of a layered child that its parents and the windows above it in its top-level window leave visible */
BOOLEAN
W32kGetLayerRegion(
    _In_ PW32K_WINDOW Window,
    _Out_ PW32K_RGN Region)
{
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Window);

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());
    ASSERT(W32kHasLayer(Window));
    ASSERT(TopLevel != NULL);

    W32kRgnInitialize(Region);
    if (W32kComputeVisibleRegion(Window, DCX_WINDOW | DCX_LOCKWINDOWUPDATE | W32K_DCX_CLIPABOVE, TopLevel, Region) &&
        (TopLevel->WindowRegion == NULL || W32kClipWindowRegion(TopLevel, Region, RGN_AND)))
    {
        return TRUE;
    }
    W32kRgnFree(Region);
    return FALSE;
}

/* The part of the window that is on the screen: what the windows above it cover is left out */
BOOLEAN
W32kGetWindowScreenRegion(
    _In_ PW32K_WINDOW Window,
    _Out_ PW32K_RGN Region)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    W32kRgnInitialize(Region);
    if (W32kComputeVisibleRegion(Window, DCX_WINDOW | DCX_CLIPSIBLINGS, NULL, Region))
        return TRUE;
    W32kRgnFree(Region);
    return FALSE;
}

INT
NTAPI
NtUserReleaseDC(
    _In_ HDC Handle)
{
    BOOLEAN Result;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Result = W32kReleaseDc(Handle, FALSE);
    W32kLeaveUser();
    return Result;
}

/* The window of a DC; Whole: the DC covers the window with its frame */
PW32K_WINDOW
W32kWindowOfDc(
    _In_ HDC Handle,
    _Out_ PBOOLEAN Whole)
{
    PW32K_WINDOW Window = NULL;
    PW32K_DCE Dce;
    PW32K_DC Dc;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    *Whole = FALSE;
    Dc = W32kReferenceDc(Handle);
    if (Dc == NULL)
        return NULL;
    Dce = Dc->Dce;
    if (Dce != NULL && W32kIsDceActive(Dce))
    {
        Window = Dce->Window;
        *Whole = (Dce->Flags & DCX_WINDOW) != 0;
    }
    W32kDereferenceGdiObject(Dc);
    return Window;
}

HWND
NTAPI
NtUserWindowFromDC(
    _In_ HDC Handle)
{
    PW32K_WINDOW Window;
    HWND Result;
    BOOLEAN Whole;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kWindowOfDc(Handle, &Whole);
    Result = Window != NULL ? W32kWindowHandle(Window) : NULL;
    W32kLeaveUser();
    return Result;
}

/* FIXME: the last error of a second, different pixel format stands in until measured */
BOOL
APIENTRY
NtGdiSetPixelFormat(
    _In_ HDC Handle,
    _In_ INT Format)
{
    PW32K_DCE Dce;
    PW32K_DC Dc;
    LONG Previous;
    BOOL Result;

    PAGED_CODE();

    if (Format <= 0)
    {
        W32kSetLastError(ERROR_INVALID_PIXEL_FORMAT);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Dc = W32kReferenceDc(Handle);
    if (Dc == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    Dce = Dc->Dce;
    if (Dce != NULL && W32kIsDceActive(Dce))
    {
        ASSERT(Dce->Window != NULL);
        if (Dce->Window->PixelFormat == 0)
            Dce->Window->PixelFormat = Format;
        Result = (Dce->Window->PixelFormat == Format);
    }
    else
    {
        Previous = InterlockedCompareExchange(&Dc->PixelFormat, Format, 0);
        ASSERT(Previous >= 0);
        Result = (Previous == 0 || Previous == Format);
    }
    W32kDereferenceGdiObject(Dc);
    W32kLeaveUser();

    if (!Result)
        W32kSetLastError(ERROR_INVALID_PIXEL_FORMAT);
    return Result;
}
