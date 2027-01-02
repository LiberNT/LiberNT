/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window painting: update regions, WM_PAINT, BeginPaint and RedrawWindow
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdi/gdip.h"
#include "dpivirt.h"

#define W32K_PAINT_INTERNAL 0x0001UL
#define W32K_PAINT_ERASE 0x0002UL
#define W32K_PAINT_DELAYED_ERASE 0x0004UL
#define W32K_PAINT_NONCLIENT 0x0008UL
#define W32K_PAINT_PRINTING 0x0010UL
#define W32K_PAINT_BORDER_ONLY 0x0020UL

#define W32K_UPDATE_NONCLIENT 0x0001UL
#define W32K_UPDATE_ERASE 0x0002UL
#define W32K_UPDATE_PAINT 0x0004UL
#define W32K_UPDATE_INTERNALPAINT 0x0008UL
#define W32K_UPDATE_ALLCHILDREN 0x0010UL
#define W32K_UPDATE_NOCHILDREN 0x0020UL
#define W32K_UPDATE_NOREGION 0x0040UL
#define W32K_UPDATE_DELAYED_ERASE 0x0080UL
#define W32K_UPDATE_CLIPCHILDREN 0x0100UL
#define W32K_UPDATE_DISPATCHED 0x0200UL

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
    W32kRgnFree(&Window->ParentUpdate);
    if (Had)
        W32kAdjustPaintCount(Window, FALSE);
    /* The frame stays to be painted along with the next part of the window that is, until RDW_NOFRAME or a paint */
    Window->PaintFlags &= ~(W32K_PAINT_ERASE | W32K_PAINT_DELAYED_ERASE | W32K_PAINT_BORDER_ONLY);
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
VOID
W32kAddParentUpdate(
    _Inout_ PW32K_WINDOW Window,
    _In_ const W32K_RGN *Region)
{
    W32K_RGN Mapped;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Class == NULL || !(Window->Class->Style & CS_PARENTDC) ||
        (Window->Style & (WS_CHILD | WS_POPUP)) != WS_CHILD)
    {
        return;
    }
    W32kRgnInitialize(&Mapped);
    if (W32kRgnCopy(&Mapped, Region))
    {
        W32kRgnOffset(&Mapped, Window->ClientRect.left - Window->WindowRect.left,
                      Window->ClientRect.top - Window->WindowRect.top);
        W32kRgnCombine(&Window->ParentUpdate, &Window->ParentUpdate, &Mapped, RGN_OR);
    }
    W32kRgnFree(&Mapped);
}

/* Cuts a screen rectangle to what the windows above this one in the tree show of it */
static
BOOLEAN
W32kClipToParents(
    _In_ PW32K_WINDOW Window,
    _Inout_ PRECT Visible)
{
    PW32K_WINDOW Parent;

    ASSERT(W32kIsUserLocked());

    if (Window->PaintFlags & W32K_PAINT_PRINTING)
        return TRUE;
    if (!(Window->Style & WS_VISIBLE) || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        return FALSE;
    if (W32kIsDesktopWindow(Window))
        return TRUE;
    for (Parent = Window->Parent;; Parent = Parent->Parent)
    {
        if (Parent == NULL || (Parent->Flags & W32K_WINDOW_MESSAGE))
            return FALSE;
        if (W32kIsDesktopWindow(Parent))
            return TRUE;
        if (!(Parent->Style & WS_VISIBLE) || (Parent->Style & WS_MINIMIZE))
            return FALSE;
        if (!W32kIntersectPaintRect(Visible, Visible, &Parent->ClientRect))
            return FALSE;
        if (!W32kIntersectPaintRect(Visible, Visible, &Parent->WindowRect))
            return FALSE;
    }
}

static
BOOLEAN
W32kPaintVisibleRect(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Frame,
    _Out_ PRECT Rect)
{
    RECT Visible = Frame ? Window->WindowRect : Window->ClientRect;

    RtlZeroMemory(Rect, sizeof(*Rect));
    if (!W32kClipToParents(Window, &Visible))
        return FALSE;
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
BOOLEAN
W32kClipRegionToChildren(
    _In_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region)
{
    PLIST_ENTRY Entry;

    W32kRgnOffset(Region, Window->WindowRect.left, Window->WindowRect.top);
    for (Entry = Window->Children.Flink; Entry != &Window->Children; Entry = Entry->Flink)
    {
        if (!W32kClipSiblingWindow(CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink), Region))
            return FALSE;
    }
    W32kRgnOffset(Region, -Window->WindowRect.left, -Window->WindowRect.top);
    return TRUE;
}

static
BOOLEAN
W32kIsClientEmpty(
    _In_ PW32K_WINDOW Window)
{
    return Window->ClientRect.left >= Window->ClientRect.right || Window->ClientRect.top >= Window->ClientRect.bottom;
}

static
VOID
W32kValidateNonClient(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_RGN Client;
    RECT Whole;
    RECT Rect;

    if (!W32kHasUpdate(Window))
        return;
    Rect = Window->ClientRect;
    W32kOffsetRect(&Rect, -Window->WindowRect.left, -Window->WindowRect.top);
    Whole = Window->WindowRect;
    W32kOffsetRect(&Whole, -Window->WindowRect.left, -Window->WindowRect.top);
    Window->PaintFlags &= ~W32K_PAINT_NONCLIENT;
    /* A window without a client area still gets WM_PAINT when all of it is invalid */
    if (W32kIsClientEmpty(Window) && !(Window->PaintFlags & W32K_PAINT_BORDER_ONLY) &&
        W32kRgnComplexity(&Window->Update) == SIMPLEREGION &&
        RtlEqualMemory(&Window->Update.Extents, &Whole, sizeof(Whole)))
    {
        return;
    }
    W32kRgnInitialize(&Client);
    if (W32kRgnCombineRect(&Client, &Window->Update, &Rect, RGN_AND))
        W32kSetUpdateRegion(Window, &Client);
}

static
VOID
W32kValidateWholeWindow(
    _Inout_ PW32K_WINDOW Window)
{
    W32kSetUpdateRegion(Window, NULL);
    W32kSetInternalPaint(Window, FALSE);
    Window->PaintFlags &= ~W32K_PAINT_NONCLIENT;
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
    BOOLEAN TopLevel;
    BOOLEAN Divided;

    ASSERT(W32kIsUserLockedExclusive());

    Divided = Region != NULL && (Window->Style & WS_CLIPCHILDREN) && !(Window->Style & WS_MINIMIZE) &&
              (Flags & (RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_NOCHILDREN)) == (RDW_INVALIDATE | RDW_ALLCHILDREN);

    if (Flags & RDW_INVALIDATE)
    {
        /* A region may lie in the border of a top-level window, and of a child window only with RDW_FRAME */
        TopLevel = Window->Parent == NULL || W32kIsDesktopWindow(Window->Parent);
        if (!W32kCropRegionToWindow(Window, Region,
                                    (Flags & RDW_FRAME) || (TopLevel && (Region != NULL || W32kIsClientEmpty(Window))), &Crop))
        {
            return;
        }
        if (Divided && !W32kClipRegionToChildren(Window, &Crop))
        {
            W32kRgnFree(&Crop);
            return;
        }
        if (Divided && Crop.Count == 0)
        {
            W32kRgnFree(&Crop);
        }
        else
        {
            if (!W32kAddUpdateRegion(Window, &Crop))
                return;
            Window->PaintFlags &= ~W32K_PAINT_BORDER_ONLY;
            if (Nested && Region != NULL)
                W32kAddParentUpdate(Window, Region);
            if (Flags & RDW_FRAME)
                Window->PaintFlags |= W32K_PAINT_NONCLIENT;
            if (Flags & RDW_ERASE)
                Window->PaintFlags |= W32K_PAINT_ERASE;
        }
    }
    else if (Flags & RDW_VALIDATE)
    {
        if (Region == NULL && (Flags & RDW_NOFRAME))
        {
            W32kSetUpdateRegion(Window, NULL);
            Window->PaintFlags &= ~W32K_PAINT_NONCLIENT;
        }
        else if (W32kHasUpdate(Window))
        {
            if (Region == NULL && W32kIsClientEmpty(Window))
            {
                if (Window->PaintFlags & W32K_PAINT_NONCLIENT)
                    Window->PaintFlags |= W32K_PAINT_BORDER_ONLY;
                else
                    W32kSetUpdateRegion(Window, NULL);
            }
            else if (W32kCropRegionToWindow(Window, Region, Nested, &Crop))
            {
                if (!W32kRgnCombine(&Crop, &Window->Update, &Crop, RGN_DIFF))
                {
                    W32kRgnFree(&Crop);
                    return;
                }
                W32kSetUpdateRegion(Window, &Crop);
                W32kRgnFree(&Window->ParentUpdate);
            }
            if (Flags & RDW_NOFRAME)
                W32kValidateNonClient(Window);
            if (Flags & RDW_NOERASE)
                Window->PaintFlags &= ~(W32K_PAINT_ERASE | W32K_PAINT_DELAYED_ERASE);
        }
        if (Flags & RDW_NOFRAME)
            Window->PaintFlags &= ~W32K_PAINT_NONCLIENT;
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
        if (Divided)
        {
            W32kRgnOffset(&Crop, Window->ClientRect.left, Window->ClientRect.top);
            if (!W32kClipSiblingWindow(Child, &Crop))
                break;
            W32kRgnOffset(&Crop, -Window->ClientRect.left, -Window->ClientRect.top);
        }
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

    if (!W32kIsPaintVisible(Window) && !(Window->PaintFlags & W32K_PAINT_PRINTING))
        return 0;
    for (Current = FromChild; Current != NULL; Current = Current->Parent)
    {
        if (!(Current->Style & WS_VISIBLE) || (Current->Style & WS_MINIMIZE))
            FromSibling = Current;
        if (Current == Window)
            break;
    }

    if ((Flags & W32K_UPDATE_NONCLIENT) && !(Flags & (W32K_UPDATE_PAINT | W32K_UPDATE_INTERNALPAINT | W32K_UPDATE_DISPATCHED)))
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
        /* After an ignored WM_PAINT what is invalid outside the client area stays, unless the frame was to be painted */
        if ((*Flags & W32K_UPDATE_NONCLIENT) &&
            (!(Requested & W32K_UPDATE_DISPATCHED) || (Found->PaintFlags & W32K_PAINT_NONCLIENT)))
        {
            W32kValidateNonClient(Found);
        }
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
    RECT Visible;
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
        /* The region of a window that shrank can reach past the window, and the part outside the parents does not count */
        Visible = Window->WindowRect;
        if (Type == SIMPLEREGION && W32kClipToParents(Window, &Visible) && Box.left <= Visible.left &&
            Box.top <= Visible.top && Box.right >= Visible.right && Box.bottom >= Visible.bottom)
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
W32kIsWholeClientArea(
    _In_ PW32K_WINDOW Window,
    _In_ const W32K_RGN *Region)
{
    BOOLEAN Whole;
    W32K_RGN Area;
    RECT Rect;

    ASSERT(W32kIsUserLocked());

    W32kClientAreaRect(Window, &Rect);
    if (Rect.left >= Rect.right || Rect.top >= Rect.bottom)
        return FALSE;
    W32kRgnInitialize(&Area);
    W32kRgnSetRect(&Area, Rect.left, Rect.top, Rect.right, Rect.bottom);
    Whole = W32kRgnEqual(&Area, Region);
    W32kRgnFree(&Area);
    return Whole;
}

static
VOID
W32kLogicalClientSize(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Area)
{
    ULONG Dpi = W32kWindowVirtualDpi(Window);

    *Area = Window->ClientRect;
    if (Dpi != 0)
        W32kDpiRectToLogical(Area, Dpi);
    W32kOffsetRect(Area, -Area->left, -Area->top);
}

static
BOOLEAN
W32kSendErase(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Flags,
    _Inout_ PW32K_RGN Client,
    _In_opt_ const W32K_RGN *Outer,
    _Out_opt_ PRECT ClipRect,
    _Out_opt_ HDC *DcResult)
{
    BOOLEAN NeedErase = (Flags & W32K_UPDATE_DELAYED_ERASE) != 0;
    HRGN Handle = NULL;
    HDC Dc = NULL;
    BOOLEAN Whole = FALSE;
    BOOLEAN Reaches = FALSE;
    ULONG DcxFlags;
    RECT Dummy;
    RECT Area;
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
        /* The DC of a window that paints all of its client area has no clip: it follows the size of the window, and
         * the DC of a CS_PARENTDC window reaches the client area of the parent */
        /* FIXME: an update rectangle past the client area is cut off when it is added, so it cannot grow back */
        Whole = DcResult != NULL && !(DcxFlags & DCX_WINDOW) && W32kIsWholeClientArea(Window, Client);
        if (Whole)
        {
            Dc = W32kGetDcEx(Window, NULL, DcxFlags & ~DCX_INTERSECTRGN);
        }
        else
        {
            Reaches = Outer != NULL && Outer->Count != 0 && Client->Count != 0 && !(DcxFlags & DCX_WINDOW) &&
                      W32kRgnCombine(Client, Client, Outer, RGN_OR);
            Handle = W32kCreatePaintRegion(Client);
            if (Handle != NULL)
                Dc = W32kGetDcEx(Window, Handle, DcxFlags);
        }
        if (Dc != NULL)
        {
            Type = W32kGetAppClipBox(Dc, ClipRect, NULL);
            if ((Whole || Reaches) && Type != ERROR && (Window->Class->Style & CS_PARENTDC))
            {
                W32kLogicalClientSize(Window, &Area);
                ClipRect->left = max(ClipRect->left, Area.left);
                ClipRect->top = max(ClipRect->top, Area.top);
                ClipRect->right = min(ClipRect->right, Area.right);
                ClipRect->bottom = min(ClipRect->bottom, Area.bottom);
                if (ClipRect->left >= ClipRect->right || ClipRect->top >= ClipRect->bottom)
                {
                    RtlZeroMemory(ClipRect, sizeof(*ClipRect));
                    Type = NULLREGION;
                }
            }
            /* Outside of BeginPaint a window is told to erase also when only its frame changed or its children cover it,
             * except for a minimized one */
            if ((Flags & W32K_UPDATE_ERASE) && Type != ERROR &&
                (Type != NULLREGION || (DcResult == NULL && !(Window->Style & WS_MINIMIZE))))
            {
                NeedErase = W32kSendMessage(Window, WM_ERASEBKGND, (WPARAM)Dc, 0, FALSE) == 0;
            }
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
    BOOLEAN Gone;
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
        NeedErase = W32kSendErase(Child, Flags, &Client, NULL, NULL, NULL);
        Gone = !W32kWindowAlive(Child);
        W32kThreadUnlock(&ChildLock);
        if (Gone)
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
    BOOLEAN Gone;
    ULONG Flags;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32kIsDesktopWindow(Window))
        W32kEraseNow(Window, RdwFlags | RDW_NOCHILDREN);

    W32kThreadLock(Window, &WindowLock);
    while (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        Flags = W32K_UPDATE_PAINT | W32K_UPDATE_INTERNALPAINT | W32K_UPDATE_NOREGION;
        Flags |= (RdwFlags & RDW_NOCHILDREN) ? W32K_UPDATE_NOCHILDREN : W32K_UPDATE_ALLCHILDREN;
        if (!W32kGetUpdateRegion(Window, Child, &Flags, &Child, NULL) || Flags == 0)
            break;
        W32kThreadLock(Child, &ChildLock);
        W32kSendMessage(Child, WM_PAINT, 0, 0, FALSE);
        if (W32kIsPaintThread(Child))
            W32kPaintAfterDispatch(Child);
        Gone = !W32kWindowAlive(Child);
        W32kThreadUnlock(&ChildLock);
        if ((RdwFlags & RDW_NOCHILDREN) || Gone)
            break;
    }
    W32kThreadUnlock(&WindowLock);
}

static
VOID
W32kAnnounceDisplayChange(
    _In_ PW32K_DESKTOP Desktop,
    _In_ ULONG BitsPerPixel,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    PW32K_WINDOW Window;
    W32K_POOL_LOCK HandlesLock;
    HWND *Handles;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Desktop == W32kGetInputDesktop());
    ASSERT(Width <= MAXUSHORT);
    ASSERT(Height <= MAXUSHORT);

    Count = W32kSnapshotTopLevel(Desktop, &Handles, &HandlesLock);
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (Window == NULL || Window->Thread == NULL || (Window->BehaviorFlags & W32K_BEHAVIOR_DISPLAY_CHANGE_SUPPRESSED))
            continue;
        /* FIXME: the message is sent without waiting for each window to handle it */
        W32kQueueDpiFollow(Window);
        W32kSendNotifyMessage(Handles[Index], WM_DISPLAYCHANGE, BitsPerPixel, MAKELPARAM((WORD)Width, (WORD)Height));
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
}

/* SwitchDesktop shows the desktop: everything on it repaints, and the windows of the other desktops leave the screen */
VOID
NTAPI
W32kInputDesktopSwitched(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_FULL_DESKTOP FullDesktop;
    PW32K_WINDOW Window;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Desktop == W32kGetInputDesktop());

    W32kInvalidateDces();
    W32kDesktopSwitchRight();
    if (Desktop->FullState == NULL)
        return;
    Window = W32kGetDesktopWindow(Desktop);
    if (Window != NULL)
    {
        W32kUpdateLayersBelow(Window);
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
    W32kMoveForegroundToDesktop(Desktop);
    /* The calls above can drop the lock, and the input can have left again */
    FullDesktop = Desktop->FullState;
    if (Desktop != W32kGetInputDesktop() || FullDesktop == NULL || !FullDesktop->DisplayChangePending)
        return;
    FullDesktop->DisplayChangePending = FALSE;
    W32kAnnounceDisplayChange(Desktop, FullDesktop->ChangedBitsPerPixel, FullDesktop->ChangedWidth, FullDesktop->ChangedHeight);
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

/* The compositor keeps the pictures of the windows across a mode change of the same depth: only what has none is drawn again */
static
VOID
W32kRedrawChangedScreen(
    _In_ PW32K_DESKTOP Desktop,
    _In_ PW32K_WINDOW DesktopWindow,
    _In_ BOOLEAN DepthChanged)
{
    W32K_POOL_LOCK HandlesLock;
    PW32K_WINDOW Window;
    HWND *Handles;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(DesktopWindow->Flags & W32K_WINDOW_DESKTOP);

    if (DepthChanged || !W32kIsCompositorAttached())
    {
        W32kRedrawWindow(DesktopWindow, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
        return;
    }
    W32kCompositionDisplayChanged();
    W32kRedrawWindow(DesktopWindow, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
    Count = W32kSnapshotTopLevel(Desktop, &Handles, &HandlesLock);
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (Window != NULL && (Window->Style & WS_VISIBLE) && Window->Redirection == NULL && W32kIsRedirectedTopLevel(Window))
            W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
}

/* A display mode change: the desktop window takes the new screen and its top-level windows hear of it */
VOID
NTAPI
W32kDesktopDisplayChanged(
    _In_ PW32K_DESKTOP Desktop,
    _In_ ULONG BitsPerPixel,
    _In_ BOOLEAN DepthChanged,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_opt_ const W32K_OLD_MONITORS *Old)
{
    PW32K_FULL_DESKTOP FullDesktop;
    PW32K_WINDOW DesktopWindow;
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
    W32kFlipDisplayChanged();
    W32kGetScreenRect(&Screen);
    DesktopWindow->WindowRect = Screen;
    DesktopWindow->ClientRect = Screen;
    W32kUpdateWindowView(DesktopWindow);
    W32kInvalidateDces();
    W32kMoveWindowsWithDisplays(Desktop, Old);
    FullDesktop = Desktop->FullState;
    if (FullDesktop == NULL)
        return;
    if (Desktop != W32kGetInputDesktop())
    {
        FullDesktop->ChangedBitsPerPixel = BitsPerPixel;
        FullDesktop->ChangedWidth = Width;
        FullDesktop->ChangedHeight = Height;
        FullDesktop->DisplayChangePending = TRUE;
        return;
    }
    W32kAnnounceDisplayChange(Desktop, BitsPerPixel, Width, Height);
    DesktopWindow = W32kGetDesktopWindow(Desktop);
    if (DesktopWindow != NULL && Desktop == W32kGetInputDesktop())
        W32kRedrawChangedScreen(Desktop, DesktopWindow, DepthChanged);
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

/* The desktop thread owns the windows of every desktop, not only of the one it is on */
static
PW32K_WINDOW
W32kFindDesktopToRepaint(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_DESKTOP Desktop;
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    for (Desktop = W32kNextDesktop(W32Thread->Desktop); Desktop != W32Thread->Desktop; Desktop = W32kNextDesktop(Desktop))
    {
        if (Desktop->FullState == NULL)
            continue;
        Window = W32kGetDesktopWindow(Desktop);
        if (Window != NULL && Window->Thread == W32Thread && W32kNeedsRepaint(Window))
            return Window;
    }
    return NULL;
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
    if (Found == NULL && W32kThreadQueue(W32Thread)->PaintCount != 0)
        Found = W32kFindDesktopToRepaint(W32Thread);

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

/* A visible window of the tree has pixels its program has not painted yet */
BOOLEAN
W32kTreeAwaitsPaint(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Current = Window;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLocked());

    for (;;)
    {
        ASSERT(Current != NULL);
        if (Current->Style & WS_VISIBLE)
        {
            if (W32kHasUpdate(Current))
                return TRUE;
            if (!IsListEmpty(&Current->Children))
            {
                Current = CONTAINING_RECORD(Current->Children.Flink, W32K_WINDOW, SiblingLink);
                continue;
            }
        }
        while (Current != Window)
        {
            Next = Current->SiblingLink.Flink;
            if (Next != &Current->Parent->Children)
            {
                Current = CONTAINING_RECORD(Next, W32K_WINDOW, SiblingLink);
                break;
            }
            Current = Current->Parent;
        }
        if (Current == Window)
            return FALSE;
    }
}

HDC
W32kBeginPaint(
    _Inout_ PW32K_WINDOW Window,
    _Out_ PPAINTSTRUCT Paint)
{
    W32K_RGN Client;
    W32K_RGN Outer;
    W32K_RGN Added;
    ULONG Flags = W32K_UPDATE_NONCLIENT | W32K_UPDATE_ERASE | W32K_UPDATE_PAINT | W32K_UPDATE_INTERNALPAINT |
                  W32K_UPDATE_NOCHILDREN;
    HDC Dc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(Paint, sizeof(*Paint));
    /* The caret of the window stays hidden while it paints; EndPaint shows it again */
    if (!(Window->Flags & W32K_WINDOW_PAINT_HID_CARET) && W32kHideWindowCaret(Window))
        Window->Flags |= W32K_WINDOW_PAINT_HID_CARET;
    W32kRgnInitialize(&Outer);
    if (W32kRgnCopy(&Outer, &Window->ParentUpdate))
        W32kRgnOffset(&Outer, Window->WindowRect.left, Window->WindowRect.top);
    if (!W32kSendNcPaint(Window, NULL, &Flags, &Client))
    {
        W32kRgnFree(&Outer);
        W32kShowPaintCaret(Window);
        return NULL;
    }
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
    {
        W32kRgnFree(&Outer);
        W32kRgnFree(&Client);
        W32kShowPaintCaret(Window);
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    /* What the frame's own paint invalidates belongs to this paint, or a window that redraws there would never be done */
    if ((Flags & W32K_UPDATE_NONCLIENT) && W32kHasUpdate(Window))
    {
        W32kRgnInitialize(&Added);
        if (W32kRgnCopy(&Added, &Window->Update))
        {
            W32kRgnOffset(&Added, Window->WindowRect.left, Window->WindowRect.top);
            if (W32kRgnCombineRect(&Added, &Added, &Window->ClientRect, RGN_AND))
                W32kRgnCombine(&Client, &Client, &Added, RGN_OR);
        }
        W32kRgnFree(&Added);
        if (Window->PaintFlags & W32K_PAINT_ERASE)
            Flags |= W32K_UPDATE_ERASE;
        W32kValidateWholeWindow(Window);
    }
    Paint->fErase = W32kSendErase(Window, Flags, &Client, &Outer, &Paint->rcPaint, &Dc);
    W32kRgnFree(&Outer);
    Paint->hdc = Dc;
    if (Dc != NULL && !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        W32kCompositionPaintOpened(Window);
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
    W32kCompositionPaintClosed(Window);
    W32kShowPaintCaret(Window);
}

/* A window whose update region lies outside its client area still erases, with nothing to draw on */
static
VOID
W32kEraseOutside(
    _In_ PW32K_WINDOW Window)
{
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    Dc = W32kGetDcEx(Window, NULL, DCX_CACHE | W32K_DCX_USESTYLE);
    if (Dc == NULL)
        return;
    W32kSendMessage(Window, WM_ERASEBKGND, (WPARAM)Dc, 0, FALSE);
    W32kReleaseDc(Dc, TRUE);
}

VOID
W32kPaintAfterDispatch(
    _Inout_ PW32K_WINDOW Window)
{
    ULONG Flags = W32K_UPDATE_NOCHILDREN | W32K_UPDATE_NONCLIENT | W32K_UPDATE_ERASE | W32K_UPDATE_DISPATCHED;
    BOOLEAN Erase;
    W32K_RGN Client;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return;
    /* A frame that waits to be painted is forgotten once the window has validated all of itself */
    if (!W32kHasUpdate(Window))
    {
        Window->PaintFlags &= ~W32K_PAINT_NONCLIENT;
        return;
    }
    if (!W32kSendNcPaint(Window, NULL, &Flags, &Client))
        return;
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
    {
        W32kRgnFree(&Client);
        return;
    }
    Erase = (Flags & W32K_UPDATE_ERASE) != 0;
    if (Erase && Client.Count == 0 && Window->ClientRect.left < Window->ClientRect.right &&
        Window->ClientRect.top < Window->ClientRect.bottom)
    {
        W32kEraseOutside(Window);
        Flags &= ~W32K_UPDATE_ERASE;
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        {
            W32kRgnFree(&Client);
            return;
        }
    }
    if (W32kSendErase(Window, Flags, &Client, NULL, NULL, NULL) && !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        Flags = W32K_UPDATE_DELAYED_ERASE | W32K_UPDATE_NOREGION;
        W32kGetUpdateRegion(Window, NULL, &Flags, &Window, NULL);
    }
    /* Once the window was erased, the part of the update region outside its client area is gone */
    if (Erase && !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        W32kValidateNonClient(Window);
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

/* Moves the pixels of the window that stay valid to their new place, and returns where they are, in screen coordinates.
 * Valid[0] is the new place, Valid[1] the old one, of the same size */
static
VOID
W32kKeepWindowBits(
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *OldWindow,
    _In_ const W32K_RGN *OldVisible,
    _In_ const W32K_RGN *NewVisible,
    _In_reads_(2) const RECT *Valid,
    _Inout_ PW32K_RGN Kept)
{
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Window);
    PW32K_WINDOW Holder = Window->Parent;
    W32K_RGN Clip;
    RECT Source = Valid[1];
    LONG Dx = Valid[0].left - Valid[1].left;
    LONG Dy = Valid[0].top - Valid[1].top;
    LONG SurfaceDx = Dx;
    LONG SurfaceDy = Dy;
    BOOL Copied;
    HDC Dc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Kept->Count == 0);
    ASSERT(Valid[0].right - Valid[0].left == Valid[1].right - Valid[1].left);
    ASSERT(Valid[0].bottom - Valid[0].top == Valid[1].bottom - Valid[1].top);

    if (W32kHasLayer(Window) || (TopLevel == Window && W32kIsRedirectedTopLevel(Window)))
    {
        /* The new bitmap of a window starts with the top left part of the old one that fits into it */
        Holder = Window;
        SurfaceDx -= Window->WindowRect.left - OldWindow->left;
        SurfaceDy -= Window->WindowRect.top - OldWindow->top;
        Source.right = min(Source.right, OldWindow->left + (Window->WindowRect.right - Window->WindowRect.left));
        Source.bottom = min(Source.bottom, OldWindow->top + (Window->WindowRect.bottom - Window->WindowRect.top));
    }
    if (Holder == NULL || Source.left >= Source.right || Source.top >= Source.bottom)
        return;
    /* FIXME: a mirrored window repaints as a whole */
    if (W32kIsMirroredWindow(Window) || W32kIsMirroredWindow(Holder))
        return;
    /* The pixels of a transparent window are those of the windows below it */
    if ((Window->ExStyle & WS_EX_TRANSPARENT) && Holder != Window && (Dx != 0 || Dy != 0))
        return;

    if (!W32kRgnCombineRect(Kept, OldVisible, &Source, RGN_AND))
    {
        W32kRgnFree(Kept);
        return;
    }
    W32kRgnOffset(Kept, Dx, Dy);
    if (!W32kRgnCombineRect(Kept, Kept, &Valid[0], RGN_AND) || !W32kRgnCombine(Kept, Kept, NewVisible, RGN_AND))
    {
        W32kRgnFree(Kept);
        return;
    }
    if (Kept->Count == 0 || (SurfaceDx == 0 && SurfaceDy == 0))
        return;

    Copied = FALSE;
    Dc = W32kGetDcEx(Holder, NULL, DCX_WINDOW | DCX_CACHE);
    if (Dc != NULL)
    {
        W32kRgnInitialize(&Clip);
        if (W32kRgnCopy(&Clip, Kept))
        {
            W32kRgnOffset(&Clip, -Holder->WindowRect.left, -Holder->WindowRect.top);
            W32kSelectDcClipRegion(Dc, &Clip, RGN_COPY);
            Copied = NtGdiBitBlt(Dc, Clip.Extents.left, Clip.Extents.top, Clip.Extents.right - Clip.Extents.left,
                                 Clip.Extents.bottom - Clip.Extents.top, Dc, Clip.Extents.left - SurfaceDx,
                                 Clip.Extents.top - SurfaceDy, SRCCOPY, CLR_INVALID, 0);
            W32kSelectDcClipRegion(Dc, NULL, RGN_COPY);
        }
        W32kRgnFree(&Clip);
        W32kReleaseDc(Dc, FALSE);
    }
    if (!Copied)
        W32kRgnFree(Kept);
}

/* The pixels a window keeps take their share of the update region along when they move inside the window */
static
VOID
W32kMoveClientUpdate(
    _Inout_ PW32K_WINDOW Window,
    _In_ const RECT *OldWindow,
    _In_reads_(2) const RECT *Valid)
{
    LONG Dx = (Valid[0].left - Window->WindowRect.left) - (Valid[1].left - OldWindow->left);
    LONG Dy = (Valid[0].top - Window->WindowRect.top) - (Valid[1].top - OldWindow->top);
    RECT Source = Valid[1];
    W32K_RGN Moved, Rest;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kHasUpdate(Window));

    if (Dx == 0 && Dy == 0)
        return;
    W32kOffsetRect(&Source, -OldWindow->left, -OldWindow->top);
    W32kRgnInitialize(&Moved);
    W32kRgnInitialize(&Rest);
    if (W32kRgnCombineRect(&Moved, &Window->Update, &Source, RGN_AND) &&
        W32kRgnCombineRect(&Rest, &Window->Update, &Source, RGN_DIFF))
    {
        W32kRgnOffset(&Moved, Dx, Dy);
        if (W32kRgnCombine(&Rest, &Rest, &Moved, RGN_OR))
        {
            W32kSetUpdateRegion(Window, &Rest);
            W32kRgnInitialize(&Rest);
        }
    }
    W32kRgnFree(&Moved);
    W32kRgnFree(&Rest);
}

/* A window with WS_EX_COMPOSITED draws all of its children again when one of them moves or changes its place in the
 * Z order; a child window of a CS_PARENTDC class has no bitmap of its own and does not */
BOOLEAN
W32kIsInCompositedWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Parent;

    ASSERT(W32kIsUserLocked());

    for (Parent = Window->Parent; Parent != NULL && !(Parent->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE));
         Parent = Parent->Parent)
    {
        if ((Parent->ExStyle & WS_EX_COMPOSITED) &&
            ((Parent->Style & (WS_CHILD | WS_POPUP)) != WS_CHILD || !(Parent->Class->Style & CS_PARENTDC)))
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* What a layered child painted so far: its parents cut its update region, but not its bitmap */
static
VOID
W32kClipLayerToParents(
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *Place,
    _Inout_ PW32K_RGN Region)
{
    RECT Rect = *Place;

    ASSERT(W32kHasLayer(Window));

    if (!W32kClipToParents(Window, &Rect) || !W32kRgnCombineRect(Region, Region, &Rect, RGN_AND))
        W32kRgnFree(Region);
}

VOID
W32kExposeWindowPos(
    _Inout_ PW32K_WINDOW Window,
    _In_ const RECT *OldWindow,
    _In_ const RECT *OldClient,
    _In_ const W32K_RGN *OldVisible,
    _In_ UINT SwpFlags,
    _In_reads_opt_(2) const RECT *Valid)
{
    W32K_RGN NewVisible;
    W32K_RGN Exposed;
    W32K_RGN Uncovered;
    W32K_RGN Kept;
    W32K_RGN Pending;
    W32K_RGN OldPart;
    PW32K_WINDOW Parent = Window->Parent;
    BOOLEAN Layer = W32kHasLayer(Window);
    BOOLEAN InParent;
    BOOLEAN KeepsNothing = FALSE;
    BOOLEAN RectChanged;
    BOOLEAN Composed;
    BOOLEAN Moved;
    RECT Rect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RectChanged = (SwpFlags & SWP_FRAMECHANGED) || !RtlEqualMemory(OldWindow, &Window->WindowRect, sizeof(RECT)) ||
                  !RtlEqualMemory(OldClient, &Window->ClientRect, sizeof(RECT));
    InParent = !Layer && (Window->Style & WS_CHILD) && Parent != NULL && !W32kIsDesktopWindow(Parent) &&
               W32kIsPaintVisible(Parent);
    Composed = Layer || (Parent != NULL && W32kIsDesktopWindow(Parent) && W32kIsComposedTopLevel(Window));
    Moved = Composed && !(SwpFlags & (SWP_FRAMECHANGED | SWP_SHOWWINDOW)) &&
            OldWindow->right - OldWindow->left == Window->WindowRect.right - Window->WindowRect.left &&
            OldWindow->bottom - OldWindow->top == Window->WindowRect.bottom - Window->WindowRect.top &&
            OldClient->left - OldWindow->left == Window->ClientRect.left - Window->WindowRect.left &&
            OldClient->top - OldWindow->top == Window->ClientRect.top - Window->WindowRect.top &&
            OldClient->right - OldWindow->left == Window->ClientRect.right - Window->WindowRect.left &&
            OldClient->bottom - OldWindow->top == Window->ClientRect.bottom - Window->WindowRect.top;

    W32kRgnInitialize(&NewVisible);
    W32kRgnInitialize(&Exposed);
    W32kRgnInitialize(&Uncovered);
    W32kRgnInitialize(&OldPart);
    if (!(SwpFlags & SWP_NOREDRAW))
    {
        W32kGetWindowPlaceRegion(Window, &NewVisible);
        if (Layer)
        {
            if (W32kRgnCopy(&OldPart, OldVisible))
                W32kClipLayerToParents(Window, OldWindow, &OldPart);
            W32kClipLayerToParents(Window, &Window->WindowRect, &NewVisible);
            OldVisible = &OldPart;
        }
        if (Parent != NULL && !Composed && W32kRgnCombine(&Uncovered, OldVisible, &NewVisible, RGN_DIFF) &&
            Uncovered.Count != 0)
        {
            W32kRgnOffset(&Uncovered, -Parent->ClientRect.left, -Parent->ClientRect.top);
            if (W32kIsPaintVisible(Parent) && (!InParent || !(Window->Style & WS_VISIBLE)))
                W32kRedrawWindowLocked(Parent, &Uncovered, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN, FALSE);
        }
        if (!InParent || !(Window->Style & WS_VISIBLE))
            W32kRgnFree(&Uncovered);
    }

    if (!(Window->Style & WS_VISIBLE))
    {
        W32kValidateWindowTree(Window);
        W32kRgnFree(&NewVisible);
        W32kRgnFree(&OldPart);
        return;
    }

    if (Valid != NULL && W32kHasUpdate(Window))
        W32kMoveClientUpdate(Window, OldWindow, Valid);
    if (W32kHasUpdate(Window))
    {
        /* A window that shrinks keeps the part of its update region that is now outside of it, but not of its parents */
        W32kRgnInitialize(&Kept);
        if (W32kRgnCopy(&Kept, &Window->Update))
        {
            W32kRgnOffset(&Kept, Window->WindowRect.left, Window->WindowRect.top);
            Rect = Kept.Extents;
            if (!W32kIsPaintVisible(Window) || !W32kClipToParents(Window, &Rect))
            {
                W32kSetUpdateRegion(Window, NULL);
            }
            else if (!RtlEqualMemory(&Rect, &Kept.Extents, sizeof(Rect)) &&
                     W32kRgnCombineRect(&Kept, &Kept, &Rect, RGN_AND))
            {
                W32kRgnOffset(&Kept, -Window->WindowRect.left, -Window->WindowRect.top);
                W32kSetUpdateRegion(Window, &Kept);
                W32kRgnInitialize(&Kept);
            }
        }
        W32kRgnFree(&Kept);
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

    /* The compositor shows no minimized window: it paints when it is restored */
    if (!(SwpFlags & SWP_NOREDRAW) && !(Window->Flags & W32K_WINDOW_LAYERED_DRAWN) &&
        !(Composed && !Layer && (Window->Style & WS_MINIMIZE)))
    {
        W32kRgnInitialize(&Exposed);
        if (RectChanged && !Moved)
        {
            W32kRgnSetRect(&Exposed, Window->WindowRect.left, Window->WindowRect.top, Window->WindowRect.right,
                           Window->WindowRect.bottom);
            if (InParent && !W32kClipToPlace(Window, &Exposed))
            {
                W32kRgnSetRect(&Exposed, Window->WindowRect.left, Window->WindowRect.top, Window->WindowRect.right,
                               Window->WindowRect.bottom);
            }
            W32kRgnInitialize(&Kept);
            KeepsNothing = Valid == NULL ||
                           (InParent && (Window->ExStyle & WS_EX_TRANSPARENT) && (SwpFlags & SWP_FRAMECHANGED));
            if (!KeepsNothing)
                W32kKeepWindowBits(Window, OldWindow, OldVisible, &NewVisible, Valid, &Kept);
            /* What still waits to be painted is not worth keeping: it is erased again with the rest */
            if (Kept.Count != 0 && W32kHasUpdate(Window))
            {
                W32kRgnInitialize(&Pending);
                if (!W32kRgnCopy(&Pending, &Window->Update))
                {
                    W32kRgnFree(&Kept);
                }
                else
                {
                    W32kRgnOffset(&Pending, Window->WindowRect.left, Window->WindowRect.top);
                    if (!W32kRgnCombine(&Kept, &Kept, &Pending, RGN_DIFF))
                        W32kRgnFree(&Kept);
                }
                W32kRgnFree(&Pending);
            }
            if (Kept.Count != 0 && !W32kRgnCombine(&Exposed, &Exposed, &Kept, RGN_DIFF))
            {
                W32kRgnSetRect(&Exposed, Window->WindowRect.left, Window->WindowRect.top, Window->WindowRect.right,
                               Window->WindowRect.bottom);
            }
            W32kRgnFree(&Kept);
        }
        else if (Layer && Moved)
        {
            /* The bitmap moves with the window; only what its parents hid until now is missing in it */
            W32kRgnOffset(&OldPart, Window->WindowRect.left - OldWindow->left, Window->WindowRect.top - OldWindow->top);
            if (!W32kRgnCombine(&Exposed, &NewVisible, &OldPart, RGN_DIFF))
                W32kRgnFree(&Exposed);
        }
        else if (!RectChanged && !W32kRgnCombine(&Exposed, &NewVisible, OldVisible, RGN_DIFF))
        {
            W32kRgnFree(&Exposed);
        }
        if (InParent && (KeepsNothing || (SwpFlags & SWP_SHOWWINDOW)))
            W32kRedrawWindowLocked(Window, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN, FALSE);
        if (Exposed.Count != 0 && InParent)
        {
            W32kRgnOffset(&Exposed, -Parent->ClientRect.left, -Parent->ClientRect.top);
            if (!W32kRgnCombine(&Uncovered, &Uncovered, &Exposed, RGN_OR))
                W32kRgnFree(&Uncovered);
        }
        else if (Exposed.Count != 0)
        {
            W32kRgnOffset(&Exposed, -Window->ClientRect.left, -Window->ClientRect.top);
            W32kRedrawWindowLocked(Window, &Exposed, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN, FALSE);
        }
        W32kRgnFree(&Exposed);
    }
    /* The window and its siblings get their share of it from the parent */
    if (InParent && Uncovered.Count != 0)
        W32kRedrawWindowLocked(Parent, &Uncovered, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN, FALSE);
    W32kRgnFree(&Uncovered);
    W32kRgnFree(&NewVisible);
    W32kRgnFree(&OldPart);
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
    _In_ UINT Flags,
    _In_ BOOL RefusedResult)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    W32K_RGN Region;
    BOOLEAN HasRegion = FALSE;
    ULONG Dpi;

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
    if (Window != NULL && Handle != NULL && W32kValidateWindowToChange(Handle) == NULL)
    {
        W32kLeaveUser();
        W32kRgnFree(&Region);
        return RefusedResult;
    }
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kRgnFree(&Region);
        return FALSE;
    }
    if (Handle != NULL && W32kIsDesktopWindow(Window))
        Flags &= ~RDW_ALLCHILDREN;
    Dpi = W32kCallerVirtualDpi();
    if (HasRegion && Dpi != 0 && !W32kDpiConvertClientRegion(Window, &Region, Dpi, FALSE))
        HasRegion = FALSE;
    if (HasRegion)
        W32kMirrorClientRgn(Window, &Region);
    W32kThreadLock(Window, &WindowLock);
    W32kRedrawWindow(Window, HasRegion ? &Region : NULL, Flags);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    W32kRgnFree(&Region);
    return TRUE;
}

static
BOOL
W32kRedrawCapturedRect(
    _In_opt_ HWND Handle,
    _In_opt_ const RECT *UserRect,
    _In_opt_ HRGN RegionHandle,
    _In_ UINT Flags,
    _In_ BOOL RefusedResult)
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
                                   Flags, RefusedResult);
}

BOOL
NTAPI
NtUserRedrawWindow(
    _In_opt_ HWND Handle,
    _In_opt_ const RECT *UserRect,
    _In_opt_ HRGN RegionHandle,
    _In_ UINT Flags)
{
    return W32kRedrawCapturedRect(Handle, UserRect, RegionHandle, Flags, FALSE);
}

BOOL
NTAPI
NtUserInvalidateRect(
    _In_opt_ HWND Handle,
    _In_opt_ const RECT *UserRect,
    _In_ BOOL Erase)
{
    UINT Flags = RDW_INVALIDATE | (Erase ? RDW_ERASE : 0);
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Empty = FALSE;

    if (Handle == NULL && UserRect != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserRect, sizeof(*UserRect), sizeof(ULONG));
            Empty = UserRect->left >= UserRect->right || UserRect->top >= UserRect->bottom;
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
        if (Empty)
            return TRUE;
    }
    if (Handle == NULL)
        return NtUserRedrawWindow(NULL, NULL, NULL,
                                  RDW_ALLCHILDREN | RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ERASENOW);
    return W32kRedrawCapturedRect(Handle, UserRect, NULL, Flags, TRUE);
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
    return W32kRedrawWindowService(Handle, NULL, Region, RDW_INVALIDATE | (Erase ? RDW_ERASE : 0), FALSE);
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
    return W32kRedrawWindowService(Handle, NULL, Region, RDW_VALIDATE, FALSE);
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
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && W32kSendErase(Window, Flags, &Update, NULL, NULL, NULL) &&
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
    ULONG Dpi;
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
    Result = W32kGetUpdateRgnLocked(Window, &Region, Erase);
    if (Result != ERROR)
        W32kMirrorClientRgn(Window, &Region);
    Dpi = W32kCallerVirtualDpi();
    if (Result != ERROR && Dpi != 0 && !W32kDpiConvertClientRegion(Window, &Region, Dpi, TRUE))
        Result = ERROR;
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
    ASSERT(W32kGetWindowDce(Window, TRUE) != NULL);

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
    ULONG Dpi;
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
        Dpi = W32kCallerVirtualDpi();
        if (Dpi != 0)
            W32kDpiConvertClientRect(Window, &Rect, Dpi, TRUE);
        if (W32kGetWindowDce(Window, TRUE) != NULL)
            W32kUpdateRectToLogical(Window, &Rect);
    }
    else if (W32kHasUpdate(Window) && Window->Parent != NULL && W32kIsDesktopWindow(Window->Parent))
    {
        /* Only the frame is invalid: a top-level window gets an empty rectangle at the origin of the screen */
        W32kOffsetRect(&Rect, -Window->ClientRect.left, -Window->ClientRect.top);
    }
    else
        RtlZeroMemory(&Rect, sizeof(Rect));
    NeedErase = !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && W32kSendErase(Window, Flags, &Update, NULL, NULL, NULL);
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
    RECT Client;
    RECT Clip;
    ULONG Dpi;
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
        Client = Window->ClientRect;
        Dpi = W32kWindowVirtualDpi(Window);
        if (Dpi != 0)
        {
            W32kDpiConvertClientRegion(Window, &Region, Dpi, TRUE);
            W32kDpiRectToLogical(&Client, Dpi);
        }
        W32kRgnOffset(&Region, Client.left - Origin.x, Client.top - Origin.y);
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

/* The full content of a window that is shown ignores the coordinates and the clip region of the target */
/* PrintWindow has a hidden window paint its frame and client area too, into a DC that shows nothing */
static
VOID
W32kPaintHiddenWindow(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!W32kIsWindowShown(Window));

    if (Window->PaintFlags & W32K_PAINT_PRINTING)
        return;
    Window->PaintFlags |= W32K_PAINT_PRINTING;
    W32kRedrawWindowLocked(Window, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_NOCHILDREN, FALSE);
    W32kSendMessage(Window, WM_PAINT, 0, 0, FALSE);
    Window->PaintFlags &= ~W32K_PAINT_PRINTING;
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && !W32kIsWindowShown(Window))
        W32kValidateWholeWindow(Window);
}

static
BOOL
W32kPrintWindowContent(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Target,
    _In_ BOOLEAN ClientOnly,
    _In_ BOOLEAN Full,
    _In_ BOOLEAN Readable,
    _In_ BOOLEAN Bare)
{
    const RECT *Area = ClientOnly ? &Window->ClientRect : &Window->WindowRect;
    LONG Width = Area->right - Area->left;
    LONG Height = Area->bottom - Area->top;
    ULONG Dpi = W32kWindowVirtualDpi(Window);
    PW32K_WINDOW Root;
    RECT Logical;
    HDC WindowDc;
    BOOL Result;

    ASSERT(W32kIsUserLockedExclusive());
    if (Dpi != 0)
    {
        Logical = *Area;
        W32kDpiRectToLogical(&Logical, Dpi);
        Width = Logical.right - Logical.left;
        Height = Logical.bottom - Logical.top;
    }
    Width = max(Width, 0);
    Height = max(Height, 0);

    if (!NtGdiPatBlt(Target, 0, 0, Width, Height, BLACKNESS))
        return FALSE;
    if (!Readable || (Full && W32kPrintComposedWindow(Window, Target, ClientOnly)))
        return TRUE;
    /* The lock was released: the window can be protected or closed now */
    Root = W32kWindowAlive(Window) ? W32kRedirectionTopLevel(Window) : NULL;
    if (Bare || !W32kWindowAlive(Window) || (Full && Root != NULL && Root->DisplayAffinity != WDA_NONE))
        return TRUE;
    WindowDc = W32kGetDcEx(Window, NULL, ClientOnly ? DCX_CACHE : (DCX_CACHE | DCX_WINDOW));
    if (WindowDc == NULL)
        return FALSE;
    /* FIXME: without a compositor the parts of the window that other windows cover are copied from the screen */
    Result = NtGdiBitBlt(Target, 0, 0, Width, Height, WindowDc, 0, 0, SRCCOPY | NOMIRRORBITMAP, CLR_INVALID, 0);
    W32kReleaseDc(WindowDc, FALSE);
    return Result;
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
    PW32K_WINDOW Root;
    const RECT *Area;
    LONG Width, Height;
    BOOLEAN Full = (Flags & PW_RENDERFULLCONTENT) != 0;
    BOOLEAN Shown;
    BOOLEAN Protected;
    BOOLEAN Bare;
    BOOLEAN Separate = FALSE;
    BOOL Result = TRUE;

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
    if (Window->Flags & W32K_WINDOW_DESKTOP)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &WindowLock);
    Area = (Flags & PW_CLIENTONLY) ? &Window->ClientRect : &Window->WindowRect;
    /* The program answers WM_NCCALCSIZE, so its client area can be turned around */
    Width = max(Area->right - Area->left, 0);
    Height = max(Area->bottom - Area->top, 0);
    Root = W32kRedirectionTopLevel(Window);
    Shown = W32kIsWindowShown(Window);
    Protected = Root != NULL && Root->DisplayAffinity != WDA_NONE;
    Bare = Root != NULL && W32kIsComposedTopLevel(Root) && (Root->ExStyle & WS_EX_NOREDIRECTIONBITMAP);
    if (Protected && !Bare && !Full && Shown && Window->Thread->Process != W32kGetCurrentProcess())
    {
        /* Another process gets a target nobody touched */
        W32kThreadUnlock(&WindowLock);
        W32kLeaveUser();
        return TRUE;
    }
    if (Full && Shown && (Width == 0 || Height == 0))
    {
        W32kThreadUnlock(&WindowLock);
        W32kLeaveUser();
        return FALSE;
    }
    /* The window paints itself and its image is copied: it never gets WM_PRINT, and a hidden window prints black */
    if (!Shown)
        W32kPaintHiddenWindow(Window);
    if (Shown)
    {
        Separate = !Full && Root == Window && W32kBeginWindowPrint(Window);
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        if (Separate)
            W32kFinishWindowPaint(Window);
    }
    if (W32kWindowAlive(Window))
    {
        Root = W32kRedirectionTopLevel(Window);
        Shown = W32kIsWindowShown(Window);
        Protected = Root != NULL && Root->DisplayAffinity != WDA_NONE;
        Full = Full && Shown;
        if (Full && (NtGdiSaveDC(Dc) == 0 || !W32kResetDcSpace(Dc)))
        {
            Result = FALSE;
        }
        else
        {
            Result = W32kPrintWindowContent(Window, Dc, (Flags & PW_CLIENTONLY) != 0, Full,
                                            Shown && !(Protected && (Bare || Full)), Bare);
            if (Full)
                NtGdiRestoreDC(Dc, -1);
            else
                Result = TRUE;
        }
    }
    if (Separate)
        W32kEndWindowPrint(Window);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return Result;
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
    return W32kRedrawWindowService(Handle, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN, FALSE);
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
    Result = W32kPaintWallpaperLocked(Dc);
    W32kLeaveUser();
    return Result;
}
