/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window painting: update regions, WM_PAINT, BeginPaint and RedrawWindow
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdi/gdip.h"

#define W32K_PAINT_INTERNAL 0x0001UL
#define W32K_PAINT_ERASE 0x0002UL
#define W32K_PAINT_DELAYED_ERASE 0x0004UL
#define W32K_PAINT_NONCLIENT 0x0008UL

#define W32K_UPDATE_NONCLIENT 0x0001UL
#define W32K_UPDATE_ERASE 0x0002UL
#define W32K_UPDATE_PAINT 0x0004UL
#define W32K_UPDATE_INTERNALPAINT 0x0008UL
#define W32K_UPDATE_ALLCHILDREN 0x0010UL
#define W32K_UPDATE_NOCHILDREN 0x0020UL
#define W32K_UPDATE_NOREGION 0x0040UL
#define W32K_UPDATE_DELAYED_ERASE 0x0080UL
#define W32K_UPDATE_CLIPCHILDREN 0x0100UL

static
BOOLEAN
W32kIsDesktopWindow(
    _In_ PW32K_WINDOW Window)
{
    return (Window->Flags & W32K_WINDOW_DESKTOP) != 0;
}

static
BOOLEAN
W32kHasUpdate(
    _In_ PW32K_WINDOW Window)
{
    return Window->Update.Count != 0;
}

static
BOOLEAN
W32kNeedsRepaint(
    _In_ PW32K_WINDOW Window)
{
    return W32kHasUpdate(Window) || (Window->PaintFlags & W32K_PAINT_INTERNAL);
}

static
BOOLEAN
W32kIntersectPaintRect(
    _Out_ PRECT Result,
    _In_ const RECT *A,
    _In_ const RECT *B)
{
    Result->left = max(A->left, B->left);
    Result->top = max(A->top, B->top);
    Result->right = min(A->right, B->right);
    Result->bottom = min(A->bottom, B->bottom);
    if (Result->left < Result->right && Result->top < Result->bottom)
        return TRUE;
    RtlZeroMemory(Result, sizeof(*Result));
    return FALSE;
}

static
BOOLEAN
W32kIsPaintVisible(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Current;

    for (Current = Window; Current != NULL; Current = Current->Parent)
    {
        if (!(Current->Style & WS_VISIBLE) || (Current->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            return FALSE;
        if (W32kIsDesktopWindow(Current))
            return TRUE;
        if (Current->Parent != NULL && (Current->Parent->Style & WS_MINIMIZE))
            return FALSE;
    }
    return FALSE;
}

static
VOID
W32kAdjustPaintCount(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Increment)
{
    PW32K_QUEUE Queue;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Thread == NULL)
        return;
    Queue = W32kThreadQueue(Window->Thread);
    if (Queue == NULL)
        return;
    if (Increment)
    {
        Queue->PaintCount++;
        ASSERT(Queue->PaintCount != 0);
    }
    else
    {
        ASSERT(Queue->PaintCount != 0);
        Queue->PaintCount--;
    }
    if (Queue->PaintCount != 0)
        W32kWakeQueue(Queue, QS_PAINT);
    else
        W32kClearQueueBits(Queue, QS_PAINT);
}

static
VOID
W32kSetInternalPaint(
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Set)
{
    if (Set == ((Window->PaintFlags & W32K_PAINT_INTERNAL) != 0))
        return;
    if (Set)
        Window->PaintFlags |= W32K_PAINT_INTERNAL;
    else
        Window->PaintFlags &= ~W32K_PAINT_INTERNAL;
    W32kAdjustPaintCount(Window, Set);
}

static
VOID
W32kSetUpdateRegion(
    _Inout_ PW32K_WINDOW Window,
    _Inout_opt_ PW32K_RGN Region)
{
    BOOLEAN Had = W32kHasUpdate(Window);

    ASSERT(W32kIsUserLockedExclusive());

    if (Region != NULL && Region->Count != 0)
    {
        W32kRgnFree(&Window->Update);
        Window->Update = *Region;
        W32kRgnInitialize(Region);
        if (!Had)
            W32kAdjustPaintCount(Window, TRUE);
        ASSERT(W32kHasUpdate(Window));
        return;
    }

    W32kRgnFree(&Window->Update);
    if (Had)
        W32kAdjustPaintCount(Window, FALSE);
    Window->PaintFlags &= ~(W32K_PAINT_ERASE | W32K_PAINT_DELAYED_ERASE | W32K_PAINT_NONCLIENT);
    if (Region != NULL)
        W32kRgnFree(Region);
    ASSERT(!W32kHasUpdate(Window));
}

static
BOOLEAN
W32kAddUpdateRegion(
    _Inout_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region)
{
    if (W32kHasUpdate(Window) && !W32kRgnCombine(Region, Region, &Window->Update, RGN_OR))
    {
        W32kRgnFree(Region);
        return FALSE;
    }
    W32kSetUpdateRegion(Window, Region);
    return TRUE;
}

static
BOOLEAN
W32kPaintVisibleRect(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Frame,
    _Out_ PRECT Rect)
{
    PW32K_WINDOW Parent;
    RECT Visible = Frame ? Window->WindowRect : Window->ClientRect;

    RtlZeroMemory(Rect, sizeof(*Rect));
    if (!(Window->Style & WS_VISIBLE) || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        return FALSE;
    if (!W32kIsDesktopWindow(Window))
    {
        for (Parent = Window->Parent;; Parent = Parent->Parent)
        {
            if (Parent == NULL || (Parent->Flags & W32K_WINDOW_MESSAGE))
                return FALSE;
            if (W32kIsDesktopWindow(Parent))
                break;
            if (!(Parent->Style & WS_VISIBLE) || (Parent->Style & WS_MINIMIZE))
                return FALSE;
            if (!W32kIntersectPaintRect(&Visible, &Visible, &Parent->ClientRect))
                return FALSE;
            if (!W32kIntersectPaintRect(&Visible, &Visible, &Parent->WindowRect))
                return FALSE;
        }
    }
    W32kOffsetRect(&Visible, -Window->WindowRect.left, -Window->WindowRect.top);
    *Rect = Visible;
    return TRUE;
}

static
BOOLEAN
W32kCropRegionToWindow(
    _In_ PW32K_WINDOW Window,
    _In_opt_ const W32K_RGN *Region,
    _In_ BOOLEAN Frame,
    _Out_ PW32K_RGN Result)
{
    W32K_RGN Mapped;
    RECT Rect;
    BOOLEAN Combined;

    W32kRgnInitialize(Result);
    if (!W32kPaintVisibleRect(Window, Frame, &Rect))
        return FALSE;
    W32kRgnSetRect(Result, Rect.left, Rect.top, Rect.right, Rect.bottom);
    if (Region == NULL)
        return TRUE;

    W32kRgnInitialize(&Mapped);
    if (!W32kRgnCopy(&Mapped, Region))
    {
        W32kRgnFree(Result);
        return FALSE;
    }
    W32kRgnOffset(&Mapped, Window->ClientRect.left - Window->WindowRect.left,
                  Window->ClientRect.top - Window->WindowRect.top);
    Combined = W32kRgnCombine(Result, Result, &Mapped, RGN_AND);
    W32kRgnFree(&Mapped);
    if (!Combined || Result->Count == 0)
    {
        W32kRgnFree(Result);
        return FALSE;
    }
    return TRUE;
}

static
VOID
W32kValidateNonClient(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_RGN Client;
    RECT Rect;

    if (!W32kHasUpdate(Window))
        return;
    Rect = Window->ClientRect;
    W32kOffsetRect(&Rect, -Window->WindowRect.left, -Window->WindowRect.top);
    W32kRgnInitialize(&Client);
    if (W32kRgnCombineRect(&Client, &Window->Update, &Rect, RGN_AND))
        W32kSetUpdateRegion(Window, &Client);
    Window->PaintFlags &= ~W32K_PAINT_NONCLIENT;
}

static
VOID
W32kValidateWholeWindow(
    _Inout_ PW32K_WINDOW Window)
{
    W32kSetUpdateRegion(Window, NULL);
    W32kSetInternalPaint(Window, FALSE);
}

static
VOID
W32kValidateChildren(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Child;
    PLIST_ENTRY Entry;

    for (Entry = Window->Children.Flink; Entry != &Window->Children; Entry = Entry->Flink)
    {
        Child = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (!(Child->Style & WS_VISIBLE))
            continue;
        W32kValidateChildren(Child);
        W32kValidateWholeWindow(Child);
    }
}

static
VOID
W32kValidateParents(
    _In_ PW32K_WINDOW Child)
{
    PW32K_WINDOW Parent;
    W32K_RGN Mapped;
    W32K_RGN Result;

    if (!W32kHasUpdate(Child))
        return;
    for (Parent = Child->Parent; Parent != NULL; Parent = Parent->Parent)
    {
        if (!W32kHasUpdate(Parent) || (Parent->Style & WS_CLIPCHILDREN))
            continue;
        W32kRgnInitialize(&Mapped);
        W32kRgnInitialize(&Result);
        if (!W32kRgnCopy(&Mapped, &Child->Update))
            return;
        W32kRgnOffset(&Mapped, Child->WindowRect.left - Parent->WindowRect.left,
                      Child->WindowRect.top - Parent->WindowRect.top);
        if (W32kRgnCombine(&Result, &Parent->Update, &Mapped, RGN_DIFF))
            W32kSetUpdateRegion(Parent, &Result);
        W32kRgnFree(&Mapped);
    }
}

static
VOID
W32kCropChildrenUpdate(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ const RECT *Screen)
{
    PW32K_WINDOW Child;
    PLIST_ENTRY Entry;
    W32K_RGN Crop;
    RECT Rect;

    for (Entry = Window->Children.Flink; Entry != &Window->Children; Entry = Entry->Flink)
    {
        Child = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (!(Child->Style & WS_VISIBLE))
            continue;
        if (Screen == NULL)
        {
            W32kCropChildrenUpdate(Child, NULL);
            W32kSetUpdateRegion(Child, NULL);
            continue;
        }
        if (Child->WindowRect.left >= Screen->left && Child->WindowRect.top >= Screen->top &&
            Child->WindowRect.right <= Screen->right && Child->WindowRect.bottom <= Screen->bottom)
            continue;
        W32kCropChildrenUpdate(Child, Screen);
        if (!W32kHasUpdate(Child))
            continue;
        Rect = *Screen;
        W32kOffsetRect(&Rect, -Child->WindowRect.left, -Child->WindowRect.top);
        W32kRgnInitialize(&Crop);
        if (W32kRgnCombineRect(&Crop, &Child->Update, &Rect, RGN_AND))
            W32kSetUpdateRegion(Child, &Crop);
    }
}

static
VOID
W32kRedrawWindowLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ const W32K_RGN *Region,
    _In_ ULONG Flags,
    _In_ BOOLEAN Nested)
{
    PW32K_WINDOW Child;
    PLIST_ENTRY Entry;
    W32K_RGN Crop;
    W32K_RGN ChildRegion;
    RECT ChildRect;

    ASSERT(W32kIsUserLockedExclusive());

    if (Flags & RDW_INVALIDATE)
    {
        if (!W32kCropRegionToWindow(Window, Region, (Flags & RDW_FRAME) != 0, &Crop))
            return;
        if (!W32kAddUpdateRegion(Window, &Crop))
            return;
        if (Flags & RDW_FRAME)
            Window->PaintFlags |= W32K_PAINT_NONCLIENT;
        if (Flags & RDW_ERASE)
            Window->PaintFlags |= W32K_PAINT_ERASE;
    }
    else if (Flags & RDW_VALIDATE)
    {
        if (Region == NULL && (Flags & RDW_NOFRAME))
        {
            W32kSetUpdateRegion(Window, NULL);
        }
        else if (W32kHasUpdate(Window))
        {
            if (W32kCropRegionToWindow(Window, Region, Nested, &Crop))
            {
                if (!W32kRgnCombine(&Crop, &Window->Update, &Crop, RGN_DIFF))
                {
                    W32kRgnFree(&Crop);
                    return;
                }
                W32kSetUpdateRegion(Window, &Crop);
            }
            if (Flags & RDW_NOFRAME)
                W32kValidateNonClient(Window);
            if (Flags & RDW_NOERASE)
                Window->PaintFlags &= ~(W32K_PAINT_ERASE | W32K_PAINT_DELAYED_ERASE);
        }
    }

    if (Flags & RDW_INTERNALPAINT)
        W32kSetInternalPaint(Window, TRUE);
    else if (Flags & RDW_NOINTERNALPAINT)
        W32kSetInternalPaint(Window, FALSE);

    if (Flags & RDW_NOCHILDREN)
        return;
    if (Window->Style & WS_MINIMIZE)
        return;
    if ((Window->Style & WS_CLIPCHILDREN) && !(Flags & RDW_ALLCHILDREN))
        return;
    if (!W32kCropRegionToWindow(Window, Region, FALSE, &Crop))
        return;
    W32kRgnOffset(&Crop, Window->WindowRect.left - Window->ClientRect.left,
                  Window->WindowRect.top - Window->ClientRect.top);
    if (Flags & RDW_INVALIDATE)
        Flags |= RDW_FRAME | RDW_ERASE;

    for (Entry = Window->Children.Flink; Entry != &Window->Children; Entry = Entry->Flink)
    {
        Child = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (!(Child->Style & WS_VISIBLE))
            continue;
        ChildRect = Child->WindowRect;
        W32kOffsetRect(&ChildRect, -Window->ClientRect.left, -Window->ClientRect.top);
        if (!W32kRgnRectIn(&Crop, &ChildRect))
            continue;
        W32kRgnInitialize(&ChildRegion);
        if (!W32kRgnCopy(&ChildRegion, &Crop))
            continue;
        W32kRgnOffset(&ChildRegion, Window->ClientRect.left - Child->ClientRect.left,
                      Window->ClientRect.top - Child->ClientRect.top);
        W32kRedrawWindowLocked(Child, &ChildRegion, Flags, TRUE);
        W32kRgnFree(&ChildRegion);
    }
    W32kRgnFree(&Crop);
}

static
ULONG
W32kGetUpdateFlags(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Flags)
{
    ULONG Result = 0;

    if ((Flags & W32K_UPDATE_NONCLIENT) && (Window->PaintFlags & W32K_PAINT_NONCLIENT) && W32kHasUpdate(Window))
        Result |= W32K_UPDATE_NONCLIENT;
    if ((Flags & W32K_UPDATE_ERASE) && (Window->PaintFlags & W32K_PAINT_ERASE) && W32kHasUpdate(Window))
        Result |= W32K_UPDATE_ERASE;
    if ((Flags & W32K_UPDATE_PAINT) && W32kHasUpdate(Window))
    {
        if (Window->PaintFlags & W32K_PAINT_DELAYED_ERASE)
            Result |= W32K_UPDATE_DELAYED_ERASE;
        Result |= W32K_UPDATE_PAINT;
    }
    if ((Flags & W32K_UPDATE_INTERNALPAINT) && (Window->PaintFlags & W32K_PAINT_INTERNAL))
    {
        Result |= W32K_UPDATE_INTERNALPAINT;
        if (Window->PaintFlags & W32K_PAINT_DELAYED_ERASE)
            Result |= W32K_UPDATE_DELAYED_ERASE;
    }
    return Result;
}

static
ULONG
W32kGetChildUpdateFlags(
    _In_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW FromChild,
    _In_ ULONG Flags,
    _Inout_ PW32K_WINDOW *Child)
{
    PW32K_WINDOW Current;
    PLIST_ENTRY Entry;
    ULONG Result = 0;

    if (Window->Style & WS_MINIMIZE)
        return 0;
    if (!(Flags & W32K_UPDATE_ALLCHILDREN) && !(Window->Style & WS_CLIPCHILDREN))
        return 0;

    for (Entry = Window->Children.Flink; Entry != &Window->Children; Entry = Entry->Flink)
    {
        Current = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (FromChild != NULL)
        {
            if (Current == FromChild)
                FromChild = NULL;
            continue;
        }
        if (!(Current->Style & WS_VISIBLE))
            continue;
        Result = W32kGetUpdateFlags(Current, Flags);
        if (Result != 0)
        {
            *Child = Current;
            break;
        }
        Result = W32kGetChildUpdateFlags(Current, NULL, Flags, Child);
        if (Result != 0)
            break;
    }
    return Result;
}

static
ULONG
W32kGetWindowUpdateFlags(
    _In_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW FromChild,
    _In_ ULONG Flags,
    _Inout_ PW32K_WINDOW *Child)
{
    PW32K_WINDOW Current;
    PW32K_WINDOW FromSibling = NULL;
    ULONG Result;

    if (!W32kIsPaintVisible(Window))
        return 0;
    for (Current = FromChild; Current != NULL; Current = Current->Parent)
    {
        if (!(Current->Style & WS_VISIBLE) || (Current->Style & WS_MINIMIZE))
            FromSibling = Current;
        if (Current == Window)
            break;
    }

    if ((Flags & W32K_UPDATE_NONCLIENT) && !(Flags & (W32K_UPDATE_PAINT | W32K_UPDATE_INTERNALPAINT)))
    {
        for (Current = Window->Parent; Current != NULL; Current = Current->Parent)
        {
            if (!(Current->Style & WS_CLIPCHILDREN) && W32kNeedsRepaint(Current))
                return 0;
        }
        if (FromChild != NULL && !(Flags & W32K_UPDATE_ALLCHILDREN))
        {
            for (Current = FromSibling != NULL ? FromSibling : FromChild; Current != NULL; Current = Current->Parent)
            {
                if (!(Current->Style & WS_CLIPCHILDREN) && W32kNeedsRepaint(Current))
                    FromSibling = Current;
                if (Current == Window)
                    break;
            }
        }
    }

    if (FromChild == NULL)
    {
        Result = W32kGetUpdateFlags(Window, Flags);
        if (Result != 0)
        {
            *Child = Window;
            return Result;
        }
        FromChild = Window;
    }

    if (Flags & W32K_UPDATE_NOCHILDREN)
        return 0;
    if (FromSibling == NULL)
    {
        Result = W32kGetChildUpdateFlags(FromChild, NULL, Flags, Child);
        if (Result != 0)
            return Result;
        FromSibling = FromChild;
    }

    while (FromSibling->Parent != NULL && FromSibling != Window)
    {
        Result = W32kGetChildUpdateFlags(FromSibling->Parent, FromSibling, Flags, Child);
        if (Result != 0)
            return Result;
        FromSibling = FromSibling->Parent;
    }
    return 0;
}

static
BOOLEAN
W32kGetUpdateRegion(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW FromChild,
    _Inout_ PULONG Flags,
    _Out_ PW32K_WINDOW *Target,
    _Out_opt_ PW32K_RGN Screen)
{
    PW32K_WINDOW Current;
    PW32K_WINDOW Found = Window;
    PLIST_ENTRY Entry;
    ULONG Requested = *Flags;
    RECT Rect;

    ASSERT(W32kIsUserLockedExclusive());

    if (Screen != NULL)
        W32kRgnInitialize(Screen);
    *Target = Window;
    *Flags = 0;
    if (FromChild != NULL)
    {
        for (Current = FromChild; Current != NULL && Current != Window; Current = Current->Parent)
            NOTHING;
        if (Current == NULL)
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }

    if (Requested & W32K_UPDATE_DELAYED_ERASE)
        (FromChild != NULL ? FromChild : Window)->PaintFlags |= W32K_PAINT_DELAYED_ERASE;

    *Flags = W32kGetWindowUpdateFlags(Window, FromChild, Requested, &Found);
    *Target = Found;
    if (Requested & W32K_UPDATE_NOREGION)
        return TRUE;

    if (Screen != NULL && W32kHasUpdate(Found))
    {
        if (!W32kRgnCopy(Screen, &Found->Update))
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        if ((Requested & W32K_UPDATE_CLIPCHILDREN) && (Found->Style & WS_CLIPCHILDREN))
        {
            for (Entry = Found->Children.Flink; Entry != &Found->Children; Entry = Entry->Flink)
            {
                Current = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
                if (!(Current->Style & WS_VISIBLE))
                    continue;
                Rect = Current->WindowRect;
                W32kOffsetRect(&Rect, -Found->WindowRect.left, -Found->WindowRect.top);
                W32kRgnCombineRect(Screen, Screen, &Rect, RGN_DIFF);
            }
        }
        W32kRgnOffset(Screen, Found->WindowRect.left, Found->WindowRect.top);
    }

    if (*Flags & (W32K_UPDATE_PAINT | W32K_UPDATE_INTERNALPAINT))
    {
        W32kValidateParents(Found);
        W32kValidateWholeWindow(Found);
    }
    else
    {
        if (*Flags & W32K_UPDATE_NONCLIENT)
            W32kValidateNonClient(Found);
        if (*Flags & W32K_UPDATE_ERASE)
        {
            Found->PaintFlags &= ~(W32K_PAINT_ERASE | W32K_PAINT_DELAYED_ERASE);
            if (W32kIsDesktopWindow(Found))
                W32kValidateWholeWindow(Found);
        }
    }
    return TRUE;
}

static
HRGN
W32kCreatePaintRegion(
    _In_ const W32K_RGN *Source)
{
    PW32K_REGION Region;
    HRGN Handle;
    BOOLEAN Copied;

    Region = W32kCreateGdiObject(W32kGdiTypeRegion, sizeof(W32K_REGION), W32K_GDI_CREATE_PUBLIC, (PHANDLE)&Handle);
    if (Region == NULL)
        return NULL;
    W32kLockRegions();
    W32kRgnInitialize(&Region->Rgn);
    Copied = W32kRgnCopy(&Region->Rgn, Source);
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Region);
    if (!Copied)
    {
        W32kDeleteGdiHandle(Handle, W32kGdiTypeRegion);
        return NULL;
    }
    return Handle;
}

static
BOOLEAN
W32kIsPaintThread(
    _In_ PW32K_WINDOW Window)
{
    return Window->Thread == NULL || Window->Thread == W32kGetCurrentThread();
}

static
BOOLEAN
W32kSendNcPaint(
    _In_ PW32K_WINDOW Window,
    _Inout_opt_ PW32K_WINDOW *Child,
    _Inout_ PULONG Flags,
    _Out_ PW32K_RGN Client)
{
    PW32K_WINDOW Target;
    W32K_RGN Whole;
    RECT Box;
    HRGN Handle = NULL;
    WPARAM Wparam = 0;
    BOOLEAN NonClient = FALSE;
    INT Type;

    W32kRgnInitialize(Client);
    if (!W32kGetUpdateRegion(Window, Child != NULL ? *Child : NULL, Flags, &Target, &Whole))
        return FALSE;
    if (Child != NULL)
    {
        *Child = Target;
        Window = Target;
    }
    if (W32kIsDesktopWindow(Window))
    {
        *Client = Whole;
        return TRUE;
    }

    Type = W32kRgnComplexity(&Whole);
    Box = Whole.Extents;
    if ((*Flags & W32K_UPDATE_NONCLIENT) || Box.left < Window->ClientRect.left || Box.top < Window->ClientRect.top ||
        Box.right > Window->ClientRect.right || Box.bottom > Window->ClientRect.bottom)
    {
        if (!W32kRgnCombineRect(Client, &Whole, &Window->ClientRect, RGN_AND))
        {
            W32kRgnFree(&Whole);
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        NonClient = TRUE;
        if (Type == SIMPLEREGION && RtlEqualMemory(&Box, &Window->WindowRect, sizeof(Box)))
            Wparam = 1;
    }
    else
    {
        *Client = Whole;
        W32kRgnInitialize(&Whole);
    }

    if (NonClient && (*Flags & W32K_UPDATE_NONCLIENT))
    {
        W32kResetScrollPainted(Window);
        if (Wparam != 1)
        {
            Handle = W32kCreatePaintRegion(&Whole);
            Wparam = (WPARAM)Handle;
        }
        if (Wparam != 0)
            W32kSendMessage(Window, WM_NCPAINT, Wparam, 0, FALSE);
        if (Handle != NULL)
            W32kDeleteGdiHandle(Handle, W32kGdiTypeRegion);
    }
    W32kRgnFree(&Whole);
    return TRUE;
}

static
BOOLEAN
W32kSendErase(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Flags,
    _Inout_ PW32K_RGN Client,
    _Out_opt_ PRECT ClipRect,
    _Out_opt_ HDC *DcResult)
{
    BOOLEAN NeedErase = (Flags & W32K_UPDATE_DELAYED_ERASE) != 0;
    HRGN Handle = NULL;
    HDC Dc = NULL;
    ULONG DcxFlags;
    RECT Dummy;
    INT Type;

    if (ClipRect == NULL)
        ClipRect = &Dummy;
    RtlZeroMemory(ClipRect, sizeof(*ClipRect));
    if (DcResult != NULL)
        *DcResult = NULL;

    if (DcResult != NULL || (Flags & W32K_UPDATE_ERASE))
    {
        DcxFlags = DCX_INTERSECTRGN | W32K_DCX_USESTYLE;
        if (Window->Style & WS_MINIMIZE)
            DcxFlags |= DCX_WINDOW;
        Handle = W32kCreatePaintRegion(Client);
        if (Handle != NULL)
            Dc = W32kGetDcEx(Window, Handle, DcxFlags);
        if (Dc != NULL)
        {
            Type = W32kGetAppClipBox(Dc, ClipRect, NULL);
            if ((Flags & W32K_UPDATE_ERASE) && Type != NULLREGION && Type != ERROR)
                NeedErase = W32kSendMessage(Window, WM_ERASEBKGND, (WPARAM)Dc, 0, FALSE) == 0;
            if (DcResult == NULL)
                W32kReleaseDc(Dc, TRUE);
        }
        if (DcResult != NULL)
            *DcResult = Dc;
    }
    if (Dc == NULL && Handle != NULL)
        W32kDeleteGdiHandle(Handle, W32kGdiTypeRegion);
    W32kRgnFree(Client);
    return NeedErase;
}

static
VOID
W32kEraseNow(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG RdwFlags)
{
    W32K_THREAD_LOCK WindowLock;
    W32K_THREAD_LOCK ChildLock;
    PW32K_WINDOW Child = NULL;
    PW32K_WINDOW Probe;
    BOOLEAN NeedErase = FALSE;
    W32K_RGN Client;
    ULONG Flags;
    ULONG ProbeFlags;

    ASSERT(W32kIsUserLockedExclusive());

    W32kThreadLock(Window, &WindowLock);
    while (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        Flags = W32K_UPDATE_NONCLIENT | W32K_UPDATE_ERASE;
        if (RdwFlags & RDW_NOCHILDREN)
            Flags |= W32K_UPDATE_NOCHILDREN;
        else if (RdwFlags & RDW_ALLCHILDREN)
            Flags |= W32K_UPDATE_ALLCHILDREN;

        ProbeFlags = Flags | W32K_UPDATE_NOREGION;
        if (!W32kGetUpdateRegion(Window, Child, &ProbeFlags, &Probe, NULL) || ProbeFlags == 0)
            break;
        if (!W32kIsPaintThread(Probe))
        {
            /* FIXME: Windows erases the windows of other threads before RedrawWindow returns */
            if (RdwFlags & RDW_NOCHILDREN)
                break;
            Child = Probe;
            continue;
        }

        if (NeedErase)
            Flags |= W32K_UPDATE_DELAYED_ERASE;
        if (!W32kSendNcPaint(Window, &Child, &Flags, &Client))
            break;
        W32kThreadLock(Child, &ChildLock);
        NeedErase = W32kSendErase(Child, Flags, &Client, NULL, NULL);
        W32kThreadUnlock(&ChildLock);
        if (Child->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            break;
        if (Flags == 0)
            break;
        if ((RdwFlags & RDW_NOCHILDREN) && !NeedErase)
            break;
    }
    W32kThreadUnlock(&WindowLock);
}

static
VOID
W32kUpdateNow(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG RdwFlags)
{
    W32K_THREAD_LOCK WindowLock;
    W32K_THREAD_LOCK ChildLock;
    PW32K_WINDOW Child = NULL;
    ULONG Flags;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32kIsDesktopWindow(Window))
        W32kEraseNow(Window, RdwFlags | RDW_NOCHILDREN);

    W32kThreadLock(Window, &WindowLock);
    while (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        Flags = W32K_UPDATE_PAINT | W32K_UPDATE_INTERNALPAINT | W32K_UPDATE_NOREGION;
        if (RdwFlags & RDW_NOCHILDREN)
            Flags |= W32K_UPDATE_NOCHILDREN;
        else if (RdwFlags & RDW_ALLCHILDREN)
            Flags |= W32K_UPDATE_ALLCHILDREN;
        if (!W32kGetUpdateRegion(Window, Child, &Flags, &Child, NULL) || Flags == 0)
            break;
        W32kThreadLock(Child, &ChildLock);
        W32kSendMessage(Child, WM_PAINT, 0, 0, FALSE);
        W32kThreadUnlock(&ChildLock);
        if ((RdwFlags & RDW_NOCHILDREN) || (Child->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            break;
    }
    W32kThreadUnlock(&WindowLock);
}

/* SwitchDesktop shows the desktop: everything on it repaints, and the windows of the other desktops leave the screen */
VOID
NTAPI
W32kInputDesktopSwitched(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_WINDOW Window;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Desktop == W32kGetInputDesktop());

    W32kInvalidateDces();
    if (Desktop->FullState == NULL)
        return;
    Window = W32kGetDesktopWindow(Desktop);
    if (Window != NULL)
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

/* SetSysColors sends WM_SYSCOLORCHANGE to the top-level windows of each desktop; the shown one repaints, the others when switched to */
VOID
NTAPI
W32kSysColorsSet(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_WINDOW DesktopWindow;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Desktop->FullState == NULL)
        return;
    /* FIXME: the message is sent without waiting for each window to handle it */
    W32kSendNotifyDesktop(Desktop, WM_SYSCOLORCHANGE, 0, 0);
    DesktopWindow = W32kGetDesktopWindow(Desktop);
    if (DesktopWindow != NULL && Desktop == W32kGetInputDesktop())
        W32kRedrawWindow(DesktopWindow, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

/* A display mode change: the desktop window takes the new screen and its top-level windows hear of it */
VOID
NTAPI
W32kDesktopDisplayChanged(
    _In_ PW32K_DESKTOP Desktop,
    _In_ ULONG BitsPerPixel,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    PW32K_WINDOW DesktopWindow;
    PW32K_WINDOW Window;
    W32K_POOL_LOCK HandlesLock;
    HWND *Handles;
    ULONG Count;
    ULONG Index;
    RECT Screen;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Width <= MAXUSHORT);
    ASSERT(Height <= MAXUSHORT);

    if (Desktop->FullState == NULL)
        return;
    DesktopWindow = W32kGetDesktopWindow(Desktop);
    if (DesktopWindow == NULL)
        return;
    W32kGetScreenRect(&Screen);
    DesktopWindow->WindowRect = Screen;
    DesktopWindow->ClientRect = Screen;
    W32kUpdateWindowView(DesktopWindow);
    W32kInvalidateDces();
    W32kRefitMaximizedWindows(Desktop);
    Count = W32kSnapshotTopLevel(Desktop, &Handles, &HandlesLock);
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (Window == NULL || Window->Thread == NULL || (Window->BehaviorFlags & W32K_BEHAVIOR_DISPLAY_CHANGE_SUPPRESSED))
            continue;
        /* FIXME: the message is sent without waiting for each window to handle it */
        W32kSendNotifyMessage(Handles[Index], WM_DISPLAYCHANGE, BitsPerPixel, MAKELPARAM((WORD)Width, (WORD)Height));
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
    DesktopWindow = W32kGetDesktopWindow(Desktop);
    if (DesktopWindow != NULL && Desktop == W32kGetInputDesktop())
        W32kRedrawWindow(DesktopWindow, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

VOID
W32kRedrawWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ const W32K_RGN *Region,
    _In_ ULONG Flags)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if ((Flags & (RDW_INVALIDATE | RDW_VALIDATE | RDW_INTERNALPAINT | RDW_NOINTERNALPAINT)) &&
        W32kIsPaintVisible(Window))
        W32kRedrawWindowLocked(Window, Region, Flags, FALSE);
    if (Flags & RDW_UPDATENOW)
        W32kUpdateNow(Window, Flags);
    else if (Flags & RDW_ERASENOW)
        W32kEraseNow(Window, Flags);
}

PW32K_WINDOW
W32kFindWindowToRepaint(
    _In_ PW32K_THREAD W32Thread,
    _In_opt_ HWND Parent)
{
    PW32K_WINDOW Desktop;
    PW32K_WINDOW Found;
    PW32K_WINDOW Current;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread->Desktop == NULL)
        return NULL;
    Desktop = W32kGetDesktopWindow(W32Thread->Desktop);
    if (Desktop == NULL)
        return NULL;
    if (Desktop->Thread == W32Thread && W32kNeedsRepaint(Desktop))
        Found = Desktop;
    else
        Found = W32kFindChildToRepaint(Desktop, W32Thread);

    if (Found != NULL && Parent != NULL)
    {
        for (Current = Found; Current != NULL; Current = Current->Parent)
        {
            if (W32kWindowHandle(Current) == Parent)
                break;
        }
        if (Current == NULL)
            return NULL;
    }
    if (Found != NULL)
        W32kSetInternalPaint(Found, FALSE);
    return Found;
}

PW32K_WINDOW
W32kFindChildToRepaint(
    _In_ PW32K_WINDOW Parent,
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_WINDOW Current;
    PW32K_WINDOW Found = NULL;
    PLIST_ENTRY Entry;

    for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
    {
        Current = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (!(Current->Style & WS_VISIBLE))
            continue;
        if (Current->Thread == W32Thread && W32kNeedsRepaint(Current))
            Found = Current;
        else if (!(Current->Style & WS_MINIMIZE))
            Found = W32kFindChildToRepaint(Current, W32Thread);
        if (Found != NULL)
            break;
    }

    if (Found != NULL && (Found->ExStyle & WS_EX_TRANSPARENT))
    {
        for (Entry = Found->SiblingLink.Flink; Entry != &Found->Parent->Children; Entry = Entry->Flink)
        {
            Current = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
            if (!(Current->Style & WS_VISIBLE) || (Current->ExStyle & WS_EX_TRANSPARENT) ||
                Current->Thread != W32Thread)
                continue;
            if (W32kNeedsRepaint(Current))
                return Current;
        }
    }
    return Found;
}

static
VOID
W32kShowPaintCaret(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (!(Window->Flags & W32K_WINDOW_PAINT_HID_CARET))
        return;
    Window->Flags &= ~W32K_WINDOW_PAINT_HID_CARET;
    W32kShowWindowCaret(Window);
}

HDC
W32kBeginPaint(
    _Inout_ PW32K_WINDOW Window,
    _Out_ PPAINTSTRUCT Paint)
{
    W32K_RGN Client;
    ULONG Flags = W32K_UPDATE_NONCLIENT | W32K_UPDATE_ERASE | W32K_UPDATE_PAINT | W32K_UPDATE_INTERNALPAINT |
                  W32K_UPDATE_NOCHILDREN;
    HDC Dc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(Paint, sizeof(*Paint));
    /* The caret of the window stays hidden while it paints; EndPaint shows it again */
    if (!(Window->Flags & W32K_WINDOW_PAINT_HID_CARET) && W32kHideWindowCaret(Window))
        Window->Flags |= W32K_WINDOW_PAINT_HID_CARET;
    if (!W32kSendNcPaint(Window, NULL, &Flags, &Client))
    {
        W32kShowPaintCaret(Window);
        return NULL;
    }
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
    {
        W32kRgnFree(&Client);
        W32kShowPaintCaret(Window);
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    Paint->fErase = W32kSendErase(Window, Flags, &Client, &Paint->rcPaint, &Dc);
    Paint->hdc = Dc;
    return Dc;
}

VOID
W32kEndPaint(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ HDC Dc)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window != NULL);

    if (Dc != NULL)
        W32kReleaseDc(Dc, TRUE);
    W32kShowPaintCaret(Window);
}

VOID
W32kPaintAfterDispatch(
    _Inout_ PW32K_WINDOW Window)
{
    ULONG Flags = W32K_UPDATE_NOCHILDREN | W32K_UPDATE_NONCLIENT | W32K_UPDATE_ERASE;
    W32K_RGN Client;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return;
    if (!W32kSendNcPaint(Window, NULL, &Flags, &Client))
        return;
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
    {
        W32kRgnFree(&Client);
        return;
    }
    if (W32kSendErase(Window, Flags, &Client, NULL, NULL) && !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        Flags = W32K_UPDATE_DELAYED_ERASE | W32K_UPDATE_NOREGION;
        W32kGetUpdateRegion(Window, NULL, &Flags, &Window, NULL);
    }
}

VOID
W32kFreeWindowPaint(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kValidateWholeWindow(Window);
    Window->PaintFlags = 0;
    ASSERT(!W32kHasUpdate(Window));
}

VOID
W32kValidateWindowTree(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kValidateWholeWindow(Window);
    W32kValidateChildren(Window);
}

VOID
W32kExposeWindowPos(
    _Inout_ PW32K_WINDOW Window,
    _In_ const RECT *OldWindow,
    _In_ const RECT *OldClient,
    _In_ const W32K_RGN *OldVisible,
    _In_ UINT SwpFlags)
{
    W32K_RGN NewVisible;
    W32K_RGN Exposed;
    W32K_RGN Uncovered;
    PW32K_WINDOW Parent = Window->Parent;
    BOOLEAN RectChanged;
    BOOLEAN Composed;
    BOOLEAN Moved;
    RECT Rect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RectChanged = (SwpFlags & SWP_FRAMECHANGED) || !RtlEqualMemory(OldWindow, &Window->WindowRect, sizeof(RECT)) ||
                  !RtlEqualMemory(OldClient, &Window->ClientRect, sizeof(RECT));
    Composed = Parent != NULL && W32kIsDesktopWindow(Parent) && W32kIsComposedTopLevel(Window);
    Moved = Composed && !(SwpFlags & SWP_FRAMECHANGED) &&
            OldWindow->right - OldWindow->left == Window->WindowRect.right - Window->WindowRect.left &&
            OldWindow->bottom - OldWindow->top == Window->WindowRect.bottom - Window->WindowRect.top &&
            OldClient->left - OldWindow->left == Window->ClientRect.left - Window->WindowRect.left &&
            OldClient->top - OldWindow->top == Window->ClientRect.top - Window->WindowRect.top &&
            OldClient->right - OldWindow->left == Window->ClientRect.right - Window->WindowRect.left &&
            OldClient->bottom - OldWindow->top == Window->ClientRect.bottom - Window->WindowRect.top;

    W32kRgnInitialize(&NewVisible);
    W32kRgnInitialize(&Exposed);
    W32kRgnInitialize(&Uncovered);
    if (!(SwpFlags & SWP_NOREDRAW))
    {
        W32kGetWindowVisibleRegion(Window, DCX_WINDOW, &NewVisible);
        if (Parent != NULL && !Composed && W32kRgnCombine(&Uncovered, OldVisible, &NewVisible, RGN_DIFF) &&
            Uncovered.Count != 0)
        {
            W32kRgnOffset(&Uncovered, -Parent->ClientRect.left, -Parent->ClientRect.top);
            if (W32kIsPaintVisible(Parent))
                W32kRedrawWindowLocked(Parent, &Uncovered, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN, FALSE);
        }
        W32kRgnFree(&Uncovered);
    }

    if (!(Window->Style & WS_VISIBLE))
    {
        W32kValidateWindowTree(Window);
        W32kRgnFree(&NewVisible);
        return;
    }

    if (W32kHasUpdate(Window))
    {
        if (W32kPaintVisibleRect(Window, TRUE, &Rect))
        {
            W32kRgnInitialize(&Exposed);
            if (W32kRgnCombineRect(&Exposed, &Window->Update, &Rect, RGN_AND))
                W32kSetUpdateRegion(Window, &Exposed);
        }
        else
        {
            W32kSetUpdateRegion(Window, NULL);
        }
    }
    if (W32kPaintVisibleRect(Window, FALSE, &Rect))
    {
        W32kOffsetRect(&Rect, Window->WindowRect.left, Window->WindowRect.top);
        W32kCropChildrenUpdate(Window, &Rect);
    }
    else
    {
        W32kCropChildrenUpdate(Window, NULL);
    }

    if (!(SwpFlags & SWP_NOREDRAW) && !(Window->Flags & W32K_WINDOW_LAYERED_DRAWN))
    {
        W32kRgnInitialize(&Exposed);
        if (RectChanged && !Moved)
        {
            /* FIXME: no window bits move with the window, so all of it repaints, as with SWP_NOCOPYBITS */
            W32kRgnSetRect(&Exposed, Window->WindowRect.left, Window->WindowRect.top, Window->WindowRect.right,
                           Window->WindowRect.bottom);
        }
        else if (!RectChanged && !W32kRgnCombine(&Exposed, &NewVisible, OldVisible, RGN_DIFF))
        {
            W32kRgnFree(&Exposed);
        }
        if (Exposed.Count != 0)
        {
            W32kRgnOffset(&Exposed, -Window->ClientRect.left, -Window->ClientRect.top);
            W32kRedrawWindowLocked(Window, &Exposed, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN, FALSE);
        }
        W32kRgnFree(&Exposed);
    }
    W32kRgnFree(&NewVisible);
}

BOOLEAN
W32kCaptureRegion(
    _In_ HRGN Handle,
    _Out_ PW32K_RGN Region)
{
    PW32K_REGION Object;
    BOOLEAN Copied;

    W32kRgnInitialize(Region);
    Object = W32kReferenceRegion(Handle);
    if (Object == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    W32kLockRegions();
    Copied = W32kRgnCopy(Region, &Object->Rgn);
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Object);
    if (!Copied)
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return Copied;
}

BOOLEAN
W32kStoreRegion(
    _In_ HRGN Handle,
    _In_ const W32K_RGN *Source)
{
    PW32K_REGION Object;
    BOOLEAN Copied;

    Object = W32kReferenceRegion(Handle);
    if (Object == NULL)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    W32kLockRegions();
    Copied = W32kRgnCopy(&Object->Rgn, Source);
    W32kUnlockRegions();
    W32kDereferenceGdiObject(Object);
    return Copied;
}

static
BOOLEAN
W32kPaintCopyOut(
    _Out_ PVOID Target,
    _In_ const VOID *Source,
    _In_ SIZE_T Size)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(Target, Size, sizeof(ULONG));
        RtlCopyMemory(Target, Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

static
PW32K_WINDOW
W32kPaintWindowOrDesktop(
    _In_opt_ HWND Handle)
{
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window;

    if (Handle != NULL)
    {
        Window = W32kValidateWindow(Handle);
        if (Window == NULL)
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return Window;
    }
    W32Thread = W32kGetCurrentThread();
    Window = (W32Thread != NULL && W32Thread->Desktop != NULL) ? W32kGetDesktopWindow(W32Thread->Desktop) : NULL;
    if (Window == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return Window;
}

static
BOOL
W32kRedrawWindowService(
    _In_opt_ HWND Handle,
    _In_opt_ const RECT *Rect,
    _In_opt_ HRGN RegionHandle,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    W32K_RGN Region;
    BOOLEAN HasRegion = FALSE;

    PAGED_CODE();

    W32kRgnInitialize(&Region);
    if (RegionHandle != NULL)
    {
        if (!W32kCaptureRegion(RegionHandle, &Region))
            return FALSE;
        HasRegion = TRUE;
    }
    else if (Rect != NULL)
    {
        W32kRgnSetRect(&Region, Rect->left, Rect->top, Rect->right, Rect->bottom);
        HasRegion = TRUE;
    }

    W32kEnterUserExclusive();
    Window = W32kPaintWindowOrDesktop(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kRgnFree(&Region);
        return FALSE;
    }
    if (Handle != NULL && W32kIsDesktopWindow(Window))
        Flags &= ~RDW_ALLCHILDREN;
    if (HasRegion)
        W32kMirrorClientRgn(Window, &Region);
    W32kThreadLock(Window, &WindowLock);
    W32kRedrawWindow(Window, HasRegion ? &Region : NULL, Flags);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    W32kRgnFree(&Region);
    return TRUE;
}

BOOL
NTAPI
NtUserRedrawWindow(
    _In_opt_ HWND Handle,
    _In_opt_ const RECT *UserRect,
    _In_opt_ HRGN RegionHandle,
    _In_ UINT Flags)
{
    NTSTATUS Status = STATUS_SUCCESS;
    RECT Rect;

    PAGED_CODE();

    if (UserRect != NULL && RegionHandle == NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserRect, sizeof(*UserRect), sizeof(ULONG));
            Rect = *UserRect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
    }
    return W32kRedrawWindowService(Handle, (UserRect != NULL && RegionHandle == NULL) ? &Rect : NULL, RegionHandle,
                                   Flags);
}

BOOL
NTAPI
NtUserInvalidateRect(
    _In_opt_ HWND Handle,
    _In_opt_ const RECT *UserRect,
    _In_ BOOL Erase)
{
    UINT Flags = RDW_INVALIDATE | (Erase ? RDW_ERASE : 0);

    if (Handle == NULL)
        return NtUserRedrawWindow(NULL, NULL, NULL,
                                  RDW_ALLCHILDREN | RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ERASENOW);
    return NtUserRedrawWindow(Handle, UserRect, NULL, Flags);
}

BOOL
NTAPI
NtUserInvalidateRgn(
    _In_opt_ HWND Handle,
    _In_opt_ HRGN Region,
    _In_ BOOL Erase)
{
    if (Handle == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return W32kRedrawWindowService(Handle, NULL, Region, RDW_INVALIDATE | (Erase ? RDW_ERASE : 0));
}

BOOL
NTAPI
NtUserValidateRect(
    _In_opt_ HWND Handle,
    _In_opt_ const RECT *UserRect)
{
    if (Handle == NULL)
        return NtUserRedrawWindow(NULL, NULL, NULL,
                                  RDW_ALLCHILDREN | RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ERASENOW);
    return NtUserRedrawWindow(Handle, UserRect, NULL, RDW_VALIDATE);
}

BOOL
NTAPI
NtUserValidateRgn(
    _In_opt_ HWND Handle,
    _In_opt_ HRGN Region)
{
    if (Handle == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return W32kRedrawWindowService(Handle, NULL, Region, RDW_VALIDATE);
}

INT
W32kGetUpdateRgnLocked(
    _Inout_ PW32K_WINDOW Window,
    _Out_ PW32K_RGN Result,
    _In_ BOOL Erase)
{
    ULONG Flags = W32K_UPDATE_NOCHILDREN;
    W32K_RGN Update;
    INT Complexity;

    W32kRgnInitialize(Result);
    if (Erase)
        Flags |= W32K_UPDATE_NONCLIENT | W32K_UPDATE_ERASE;
    if (!W32kSendNcPaint(Window, NULL, &Flags, &Update))
        return ERROR;
    if (!W32kRgnCopy(Result, &Update))
    {
        W32kRgnFree(&Update);
        return ERROR;
    }
    Complexity = W32kRgnComplexity(Result);
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && W32kSendErase(Window, Flags, &Update, NULL, NULL) &&
        !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        Flags = W32K_UPDATE_DELAYED_ERASE | W32K_UPDATE_NOREGION;
        W32kGetUpdateRegion(Window, NULL, &Flags, &Window, NULL);
    }
    W32kRgnFree(&Update);
    W32kRgnOffset(Result, -Window->ClientRect.left, -Window->ClientRect.top);
    return Complexity;
}

INT
NTAPI
NtUserGetUpdateRgn(
    _In_ HWND Handle,
    _In_ HRGN RegionHandle,
    _In_ BOOL Erase)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    W32K_RGN Region;
    INT Result;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return ERROR;
    }
    /* TODO: map the region to the DPI awareness of the calling thread */
    W32kThreadLock(Window, &WindowLock);
    Result = W32kGetUpdateRgnLocked(Window, &Region, Erase);
    if (Result != ERROR)
        W32kMirrorClientRgn(Window, &Region);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    if (Result != ERROR && !W32kStoreRegion(RegionHandle, &Region))
        Result = ERROR;
    W32kRgnFree(&Region);
    return Result;
}

static
VOID
W32kUpdateRectToLogical(
    _In_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    W32K_DC_ATTR Attr;
    POINT Points[2];
    XFORM World;
    BOOLEAN Read;
    PW32K_DC Dc;
    HDC Handle;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Dce != NULL);

    Handle = W32kGetDcEx(Window, NULL, W32K_DCX_USESTYLE);
    if (Handle == NULL)
        return;
    Dc = W32kLockDcQuiet(Handle);
    if (Dc != NULL)
    {
        Read = W32kDcReadAttr(Dc, &Attr);
        World = Dc->World;
        W32kUnlockDc(Dc);
        /* Mirroring the rectangle is the window's, so the transform leaves the DC layout out */
        Attr.Layout &= ~LAYOUT_RTL;
        Points[0].x = Rect->left;
        Points[0].y = Rect->top;
        Points[1].x = Rect->right;
        Points[1].y = Rect->bottom;
        if (Read && W32kDcDeviceToLogical(&Attr, &World, Points, 2))
        {
            Rect->left = Points[0].x;
            Rect->top = Points[0].y;
            Rect->right = Points[1].x;
            Rect->bottom = Points[1].y;
        }
    }
    W32kReleaseDc(Handle, FALSE);
}

BOOL
NTAPI
NtUserGetUpdateRect(
    _In_ HWND Handle,
    _Out_opt_ LPRECT UserRect,
    _In_ BOOL Erase)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    W32K_RGN Update;
    ULONG Flags = W32K_UPDATE_NOCHILDREN;
    BOOLEAN NeedErase;
    BOOL Result;
    RECT Rect;

    PAGED_CODE();

    if (Erase)
        Flags |= W32K_UPDATE_NONCLIENT | W32K_UPDATE_ERASE;
    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    W32kThreadLock(Window, &WindowLock);
    if (!W32kSendNcPaint(Window, NULL, &Flags, &Update))
    {
        W32kThreadUnlock(&WindowLock);
        W32kLeaveUser();
        return FALSE;
    }
    Rect = Update.Extents;
    if (W32kRgnComplexity(&Update) != NULLREGION)
    {
        W32kOffsetRect(&Rect, -Window->ClientRect.left, -Window->ClientRect.top);
        W32kMirrorClientRect(Window, &Rect);
        if (Window->Dce != NULL)
            W32kUpdateRectToLogical(Window, &Rect);
    }
    else
        RtlZeroMemory(&Rect, sizeof(Rect));
    NeedErase = !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && W32kSendErase(Window, Flags, &Update, NULL, NULL);
    W32kRgnFree(&Update);
    Flags = W32K_UPDATE_PAINT | W32K_UPDATE_NOCHILDREN | W32K_UPDATE_NOREGION;
    if (NeedErase)
        Flags |= W32K_UPDATE_DELAYED_ERASE;
    Result = !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) &&
             W32kGetUpdateRegion(Window, NULL, &Flags, &Window, NULL) && (Flags & W32K_UPDATE_PAINT);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    if (UserRect != NULL && !W32kPaintCopyOut(UserRect, &Rect, sizeof(Rect)))
        return FALSE;
    return Result;
}

INT
NTAPI
NtUserExcludeUpdateRgn(
    _In_ HDC Dc,
    _In_ HWND Handle)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    W32K_RGN Region;
    POINT Origin;
    RECT Clip;
    INT Result;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return ERROR;
    }
    W32kThreadLock(Window, &WindowLock);
    Result = W32kGetUpdateRgnLocked(Window, &Region, FALSE);
    if (Result != ERROR && W32kGetDcEnumClip(Dc, &Origin, &Clip))
    {
        W32kRgnOffset(&Region, Window->ClientRect.left - Origin.x, Window->ClientRect.top - Origin.y);
        Result = W32kSelectDcClipRegion(Dc, &Region, RGN_DIFF);
    }
    else
    {
        Result = ERROR;
    }
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    W32kRgnFree(&Region);
    return Result;
}

HDC
NTAPI
NtUserBeginPaint(
    _In_ HWND Handle,
    _Out_ PAINTSTRUCT *UserPaint)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    PAINTSTRUCT Paint;
    HDC Dc;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    W32kThreadLock(Window, &WindowLock);
    Dc = W32kBeginPaint(Window, &Paint);
    if (Dc != NULL && (UserPaint == NULL || !W32kPaintCopyOut(UserPaint, &Paint, sizeof(Paint))))
    {
        W32kEndPaint(Window, Dc);
        Dc = NULL;
    }
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return Dc;
}

BOOL
NTAPI
NtUserEndPaint(
    _In_ HWND Handle,
    _In_ const PAINTSTRUCT *UserPaint)
{
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;
    HDC Dc = NULL;

    PAGED_CODE();

    if (UserPaint != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserPaint, sizeof(*UserPaint), sizeof(ULONG));
            Dc = UserPaint->hdc;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (UserPaint == NULL || !NT_SUCCESS(Status))
        Dc = NULL;
    if (Window != NULL)
        W32kEndPaint(Window, Dc);
    else if (Dc != NULL)
        W32kReleaseDc(Dc, TRUE);
    W32kLeaveUser();

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return UserPaint != NULL;
}

BOOL
NTAPI
NtUserPrintWindow(
    _In_ HWND Handle,
    _In_ HDC Dc,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    const RECT *Area;
    LONG Width, Height;
    HDC WindowDc;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Flags & ~(PW_CLIENTONLY | PW_RENDERFULLCONTENT))
    {
        W32kLeaveUser();
        /* FIXME: the last error of an unknown flag stands in until measured */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kThreadLock(Window, &WindowLock);
    if ((Flags & PW_RENDERFULLCONTENT) && W32kPrintComposedWindow(Window, Dc, (Flags & PW_CLIENTONLY) != 0))
    {
        W32kThreadUnlock(&WindowLock);
        W32kLeaveUser();
        return TRUE;
    }
    Area = (Flags & PW_CLIENTONLY) ? &Window->ClientRect : &Window->WindowRect;
    Width = Area->right - Area->left;
    Height = Area->bottom - Area->top;
    ASSERT(Width >= 0);
    ASSERT(Height >= 0);
    /* The window paints itself and its image is copied: it never gets WM_PRINT, and a hidden window prints black */
    if (W32kIsWindowShown(Window))
    {
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        WindowDc = W32kWindowAlive(Window) ?
            W32kGetDcEx(Window, NULL, (Flags & PW_CLIENTONLY) ? W32K_DCX_USESTYLE : (W32K_DCX_USESTYLE | DCX_WINDOW)) : NULL;
        if (WindowDc != NULL)
        {
            /* FIXME: without a compositor the parts of the window that other windows cover are copied from the screen */
            NtGdiBitBlt(Dc, 0, 0, Width, Height, WindowDc, 0, 0, SRCCOPY, 0, 0);
            W32kReleaseDc(WindowDc, FALSE);
        }
    }
    else
    {
        NtGdiPatBlt(Dc, 0, 0, Width, Height, BLACKNESS);
    }
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserUpdateWindow(
    _In_ HWND Handle)
{
    PAGED_CODE();

    if (Handle == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return W32kRedrawWindowService(Handle, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
}

BOOL
NTAPI
NtUserPaintDesktop(
    _In_ HDC Dc)
{
    BOOL Result;

    PAGED_CODE();

    W32kEnterUserShared();
    /* TODO: the desktop pattern */
    Result = W32kFillDcBackground(Dc, NULL, COLOR_BACKGROUND + 1);
    if (Result)
        Result = W32kPaintWallpaperLocked(Dc);
    W32kLeaveUser();
    return Result;
}
