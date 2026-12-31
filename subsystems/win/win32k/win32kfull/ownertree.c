/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Which windows of an owner tree move with a window, and in which order
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 *              Copyright 2026 cagerber
 *              Copyright 2026 LiberNT
 */

#include "userp.h"
#include "placement.h"

#define W32K_OWNER_DEPTH 64

typedef struct _W32K_PLAN
{
    PW32K_PLACEMENT List;
    ULONG Count;
    ULONG Capacity;
    BOOLEAN SkipTopmost;
} W32K_PLAN, *PW32K_PLAN;

static
PW32K_WINDOW
W32kNextSibling(
    _In_ PW32K_WINDOW Parent,
    _In_opt_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Entry = (Window != NULL) ? Window->SiblingLink.Flink : Parent->Children.Flink;

    return (Entry != &Parent->Children) ? CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink) : NULL;
}

static
PW32K_WINDOW
W32kPreviousSibling(
    _In_ PW32K_WINDOW Parent,
    _In_opt_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Entry = (Window != NULL) ? Window->SiblingLink.Blink : Parent->Children.Blink;

    return (Entry != &Parent->Children) ? CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink) : NULL;
}

static
BOOLEAN
W32kIsTopmost(
    _In_ PW32K_WINDOW Window)
{
    return (Window->ExStyle & WS_EX_TOPMOST) != 0;
}

/* The owner that moves with the window: a sibling, and topmost only when topmost windows move too */
static
PW32K_WINDOW
W32kMovingOwner(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN SkipTopmost)
{
    PW32K_WINDOW Owner = Window->Owner;

    if (Owner == NULL || Owner == Window || Owner->Parent != Window->Parent || (SkipTopmost && W32kIsTopmost(Owner)))
        return NULL;
    return Owner;
}

BOOLEAN
W32kIsActiveWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = (Window->Thread != NULL) ? W32kThreadInput(Window->Thread) : NULL;

    return Input != NULL && (PW32K_WINDOW)Input->Active == Window;
}

/* A window that is hidden without SWP_NOACTIVATE is activated too, unless it is the active window already */
BOOLEAN
W32kPlacementActivates(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Flags)
{
    if (Flags & SWP_NOACTIVATE)
        return FALSE;
    return !(Flags & SWP_HIDEWINDOW) ||
           ((Window->Style & (WS_CHILD | WS_POPUP)) != WS_CHILD && !W32kIsActiveWindow(Window));
}

static
BOOLEAN
W32kIsOwnedBy(
    _In_opt_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Owner)
{
    ULONG Depth;

    for (Depth = 0; Window != NULL && Depth < W32K_OWNER_DEPTH; Depth++, Window = Window->Owner)
    {
        if (Window == Owner)
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kOwnsWindows(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Sibling;

    for (Sibling = W32kNextSibling(Window->Parent, NULL); Sibling != NULL;
         Sibling = W32kNextSibling(Window->Parent, Sibling))
    {
        if (Sibling->Owner == Window)
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kOwnsTopmostWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Sibling;

    for (Sibling = W32kNextSibling(Window->Parent, NULL); Sibling != NULL;
         Sibling = W32kNextSibling(Window->Parent, Sibling))
    {
        if (Sibling != Window && W32kIsTopmost(Sibling) && W32kIsOwnedBy(Sibling, Window))
            return TRUE;
    }
    return FALSE;
}

static
PW32K_PLACEMENT
W32kPlanFind(
    _In_ PW32K_PLAN Plan,
    _In_ PW32K_WINDOW Window)
{
    ULONG Index;

    for (Index = 0; Index < Plan->Count; Index++)
    {
        if (Plan->List[Index].Window == Window)
            return &Plan->List[Index];
    }
    return NULL;
}

static
VOID
W32kPlanAdd(
    _Inout_ PW32K_PLAN Plan,
    _In_ PW32K_WINDOW Window)
{
    PW32K_PLACEMENT Item;

    if ((Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) || W32kPlanFind(Plan, Window) != NULL)
        return;
    ASSERT(Plan->Count < Plan->Capacity);
    if (Plan->Count >= Plan->Capacity)
        return;
    Item = &Plan->List[Plan->Count++];
    RtlZeroMemory(Item, sizeof(*Item));
    Item->Window = Window;
    Item->Pos.hwnd = W32kWindowHandle(Window);
}

BOOLEAN
W32kIsImeLikeWindow(
    _In_ PW32K_WINDOW Window)
{
    return Window->Class != NULL && ((Window->Class->Style & CS_IME) || Window->Class->ProcIndex == W32kProcIme);
}

/* The windows of the class "IME" and the IME user interface windows they own. An IME user interface window that
 * belongs to any other window is an ordinary owned window. */
static
BOOLEAN
W32kFollowsImeWindow(
    _In_ PW32K_WINDOW Window)
{
    ULONG Depth;

    for (Depth = 0; Window != NULL && Depth < W32K_OWNER_DEPTH; Depth++)
    {
        if (!W32kIsImeLikeWindow(Window))
            return FALSE;
        if (Window->Class->ProcIndex == W32kProcIme)
            return TRUE;
        Window = Window->Owner;
    }
    return FALSE;
}

/* The first owner of an IME window that is no IME window itself */
PW32K_WINDOW
W32kImeOwner(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Owner = Window->Owner;
    ULONG Depth;

    ASSERT(W32kIsUserLocked());

    if (!W32kFollowsImeWindow(Window))
        return NULL;
    for (Depth = 0; Owner != NULL && W32kIsImeLikeWindow(Owner) && Depth < W32K_OWNER_DEPTH; Depth++)
        Owner = Owner->Owner;
    if (Owner == NULL || W32kIsImeLikeWindow(Owner) || Owner->Parent != Window->Parent)
        return NULL;
    return Owner;
}

/* The first of the windows that lie directly above a window without a gap and belong to it */
static
PW32K_WINDOW
W32kTopOfOwnedGroup(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Top = Window;
    PW32K_WINDOW Previous, Owner;
    ULONG Depth;

    for (Previous = W32kPreviousSibling(Window->Parent, Window); Previous != NULL;
         Previous = W32kPreviousSibling(Window->Parent, Previous))
    {
        if (W32kFollowsImeWindow(Previous))
            continue;
        Owner = Previous->Owner;
        for (Depth = 0; Owner != NULL && Owner != Window && Depth < W32K_OWNER_DEPTH; Depth++)
            Owner = Owner->Owner;
        if (Owner != Window)
            break;
        Top = Previous;
    }
    return Top;
}

/* The IME windows of a window stay above it and the windows it owns, in the order they have, and get no message
 * about it */
VOID
W32kBringImeWindows(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Placed = NULL;
    PW32K_WINDOW Sibling;
    PW32K_WINDOW Next;
    PW32K_WINDOW Top;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Parent != NULL);

    if (W32kFollowsImeWindow(Window) || W32kDefaultImeWindow(Window->Thread) == NULL)
        return;
    Top = W32kTopOfOwnedGroup(Window);
    for (Sibling = W32kNextSibling(Window->Parent, NULL); Sibling != NULL; Sibling = Next)
    {
        /* The windows already placed fill the list from the first one down to the group */
        if (Sibling == Placed)
            Sibling = Top;
        Next = W32kNextSibling(Window->Parent, Sibling);
        if (Sibling != Window && !(Sibling->Flags & W32K_WINDOW_KERNEL_DESTROYED) && W32kImeOwner(Sibling) == Window)
        {
            W32kLinkWindowAbove(Sibling, Top);
            if (Placed == NULL)
                Placed = Sibling;
        }
    }
}

/* The windows a window owns go above it, each with its own owned windows above */
static
VOID
W32kPlanAddGroup(
    _Inout_ PW32K_PLAN Plan,
    _In_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW Skip,
    _In_ ULONG Depth)
{
    PW32K_WINDOW Owned;

    for (Owned = (Depth < W32K_OWNER_DEPTH) ? W32kNextSibling(Window->Parent, NULL) : NULL; Owned != NULL;
         Owned = W32kNextSibling(Window->Parent, Owned))
    {
        if (Owned->Owner == Window && Owned != Window && Owned != Skip && !W32kFollowsImeWindow(Owned) &&
            !(Plan->SkipTopmost && W32kIsTopmost(Owned)))
        {
            W32kPlanAddGroup(Plan, Owned, Skip, Depth + 1);
        }
    }
    W32kPlanAdd(Plan, Window);
}

static
VOID
W32kPlanAddOwnedGroups(
    _Inout_ PW32K_PLAN Plan,
    _In_ PW32K_WINDOW Owner,
    _In_ PW32K_WINDOW Skip,
    _In_opt_ PW32K_WINDOW Last)
{
    PW32K_WINDOW Owned;

    for (Owned = W32kNextSibling(Owner->Parent, NULL); Owned != NULL; Owned = W32kNextSibling(Owner->Parent, Owned))
    {
        if (Owned->Owner == Owner && Owned != Owner && Owned != Skip && !W32kFollowsImeWindow(Owned) &&
            !(Plan->SkipTopmost && W32kIsTopmost(Owned)))
        {
            W32kPlanAddGroup(Plan, Owned, NULL, 1);
        }
        if (Owned == Last)
            break;
    }
}

static
ULONG
W32kOwnerChain(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN SkipTopmost,
    _Out_writes_(W32K_OWNER_DEPTH) PW32K_WINDOW *Chain)
{
    ULONG Depth = 0;

    while (Window != NULL && Depth < W32K_OWNER_DEPTH)
    {
        Chain[Depth++] = Window;
        Window = W32kMovingOwner(Window, SkipTopmost);
    }
    return Depth;
}

/* The groups of the owners down to the window named as the place stay above the window, the others go below it */
static
VOID
W32kPlanAddPath(
    _Inout_ PW32K_PLAN Plan,
    _In_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW Pivot)
{
    PW32K_WINDOW Chain[W32K_OWNER_DEPTH];
    ULONG Depth = W32kOwnerChain(Window, Plan->SkipTopmost, Chain);
    ULONG Index;

    for (Index = Depth - 1; Index > 0; Index--)
        W32kPlanAddOwnedGroups(Plan, Chain[Index], Chain[Index - 1], Pivot);
    W32kPlanAddGroup(Plan, Window, NULL, 0);
    for (Index = 1; Index < Depth; Index++)
        W32kPlanAddGroup(Plan, Chain[Index], Chain[Index - 1], 0);
}

static
VOID
W32kPlanAddBottom(
    _Inout_ PW32K_PLAN Plan,
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Chain[W32K_OWNER_DEPTH];
    ULONG Depth = W32kOwnerChain(Window, FALSE, Chain);
    ULONG Index;

    for (Index = Depth - 1; Index > 0; Index--)
        W32kPlanAddOwnedGroups(Plan, Chain[Index], Chain[Index - 1], NULL);
    W32kPlanAddGroup(Plan, Window, NULL, 0);
    for (Index = 1; Index < Depth; Index++)
        W32kPlanAdd(Plan, Chain[Index]);
}

static
VOID
W32kPlanAddOwners(
    _Inout_ PW32K_PLAN Plan,
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Owner;
    ULONG Depth;

    for (Depth = 0; Depth < W32K_OWNER_DEPTH; Depth++)
    {
        Owner = W32kMovingOwner(Window, Plan->SkipTopmost);
        if (Owner == NULL)
            return;
        W32kPlanAddGroup(Plan, Owner, Window, 0);
        Window = Owner;
    }
}

static
BOOLEAN
W32kIsAtOrAbove(
    _In_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Other)
{
    for (; Window != NULL; Window = W32kNextSibling(Other->Parent, Window))
    {
        if (Window == Other)
            return TRUE;
    }
    return FALSE;
}

static
HWND
W32kNormalizeInsertAfter(
    _In_opt_ HWND After)
{
    if (After == (HWND)(ULONG_PTR)0xFFFF)
        return HWND_TOPMOST;
    if (After == (HWND)(ULONG_PTR)0xFFFE)
        return HWND_NOTOPMOST;
    return After;
}

static
BOOLEAN
W32kIsInsertAfterWindow(
    _In_opt_ HWND After)
{
    return After != HWND_TOP && After != HWND_BOTTOM && After != HWND_TOPMOST && After != HWND_NOTOPMOST;
}

/* WM_WINDOWPOSCHANGING and WM_WINDOWPOSCHANGED name the window above the new place, not HWND_NOTOPMOST or HWND_TOP */
HWND
W32kToldInsertAfter(
    _In_ PW32K_WINDOW Window,
    _In_opt_ HWND After,
    _In_ UINT Flags)
{
    PW32K_WINDOW Parent = Window->Parent;
    PW32K_WINDOW LastTopmost = NULL;
    PW32K_WINDOW Sibling;

    ASSERT(W32kIsUserLockedExclusive());

    After = W32kNormalizeInsertAfter(After);
    if ((Flags & SWP_NOZORDER) || Parent == NULL || !(Parent->Flags & W32K_WINDOW_DESKTOP) ||
        After == HWND_BOTTOM || W32kIsInsertAfterWindow(After))
    {
        return After;
    }
    if (After == HWND_TOPMOST || (After == HWND_TOP && W32kIsTopmost(Window)))
        return HWND_TOP;
    if (After == HWND_NOTOPMOST && !W32kIsTopmost(Window))
    {
        Sibling = W32kPreviousSibling(Parent, Window);
        return (Sibling != NULL) ? W32kWindowHandle(Sibling) : HWND_TOP;
    }
    for (Sibling = W32kNextSibling(Parent, NULL); Sibling != NULL && W32kIsTopmost(Sibling);
         Sibling = W32kNextSibling(Parent, Sibling))
    {
        if (Sibling != Window)
            LastTopmost = Sibling;
    }
    return (LastTopmost != NULL) ? W32kWindowHandle(LastTopmost) : HWND_TOP;
}

static
BOOLEAN
W32kMovesOwnerTree(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Flags)
{
    return !(Flags & (SWP_NOZORDER | SWP_NOOWNERZORDER)) && Window->Parent != NULL &&
           (Window->Parent->Flags & W32K_WINDOW_DESKTOP) && !(Window->Style & WS_CHILD);
}

ULONG
W32kPlacementLimit(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Flags)
{
    PW32K_WINDOW Sibling;
    ULONG Count = 0;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kMovesOwnerTree(Window, Flags) || (W32kMovingOwner(Window, FALSE) == NULL && !W32kOwnsWindows(Window)))
        return 1;
    for (Sibling = W32kNextSibling(Window->Parent, NULL); Sibling != NULL;
         Sibling = W32kNextSibling(Window->Parent, Sibling))
    {
        Count++;
    }
    ASSERT(Count != 0);
    return Count;
}

static
VOID
W32kPlanRequest(
    _Inout_ PW32K_PLACEMENT Item,
    _In_ const WINDOWPOS *Pos)
{
    ASSERT(Item->Pos.hwnd == Pos->hwnd);

    Item->Requested = TRUE;
    Item->AskedFlags = Pos->flags;
    Item->Pos = *Pos;
    Item->PlaceAfter = Pos->hwndInsertAfter;
}

static
ULONG
W32kPlanAlone(
    _Inout_ PW32K_PLAN Plan,
    _In_ PW32K_WINDOW Window,
    _In_ const WINDOWPOS *Pos)
{
    ASSERT(Plan->Count == 0);

    W32kPlanAdd(Plan, Window);
    if (Plan->Count != 0)
        W32kPlanRequest(&Plan->List[0], Pos);
    return Plan->Count;
}

static
PW32K_WINDOW
W32kMovingRoot(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Owner;
    ULONG Depth;

    for (Depth = 0; Depth < W32K_OWNER_DEPTH; Depth++)
    {
        Owner = W32kMovingOwner(Window, TRUE);
        if (Owner == NULL)
            break;
        Window = Owner;
    }
    return Window;
}

/* The place of a tree that goes behind a window: behind the window above the tree when the window is part of the tree */
static
HWND
W32kPlaceOfTree(
    _In_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW After)
{
    PW32K_WINDOW Parent = Window->Parent;
    PW32K_WINDOW Root = W32kMovingRoot(Window);
    PW32K_WINDOW Sibling;

    if (After != NULL && W32kIsOwnedBy(After, Root))
    {
        Sibling = W32kNextSibling(Parent, NULL);
        while (Sibling != NULL && !W32kIsOwnedBy(Sibling, Root))
            Sibling = W32kNextSibling(Parent, Sibling);
        After = (Sibling != NULL) ? W32kPreviousSibling(Parent, Sibling) : NULL;
    }
    return (After == NULL || W32kIsTopmost(After)) ? HWND_TOP : W32kWindowHandle(After);
}

static
VOID
W32kPlanOrder(
    _Inout_ PW32K_PLAN Plan,
    _In_ PW32K_WINDOW Window,
    _In_ const WINDOWPOS *Pos,
    _In_opt_ HWND Place,
    _In_opt_ HWND Band,
    _In_ BOOLEAN AfterTopmost,
    _In_ ULONG GroupEnd)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_PLACEMENT Item;
    ULONG Index;

    ASSERT(GroupEnd <= Plan->Count);

    for (Index = 0; Index < Plan->Count; Index++)
    {
        Item = &Plan->List[Index];
        if (Item->Window == Window)
        {
            W32kPlanRequest(Item, Pos);
        }
        else
        {
            Item->AskedFlags = (Pos->flags & (SWP_NOREDRAW | SWP_NOCOPYBITS | SWP_NOSENDCHANGING | SWP_DEFERERASE)) |
                               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
            if (Item->Window->Thread != W32Thread)
                Item->AskedFlags |= SWP_NOSENDCHANGING;
            Item->Pos.flags = Item->AskedFlags;
        }
        Item->Band = (Band == HWND_TOPMOST && Index >= GroupEnd) ? NULL : Band;
        /* The active window is told that it goes to the top */
        if (Index == 0)
        {
            Item->PlaceAfter = Place;
            Item->TellTop = Item->Window != Window && Place != HWND_BOTTOM && W32kIsActiveWindow(Item->Window);
            continue;
        }
        Item->Chained = TRUE;
        if (Band == HWND_TOPMOST && Index == GroupEnd && !AfterTopmost && !W32kIsTopmost(Item->Window))
        {
            Item->PlaceAfter = HWND_TOP;
            continue;
        }
        Item->PlaceAfter = Item[-1].Pos.hwnd;
        Item->TellTop = W32kIsActiveWindow(Item->Window);
    }
}

ULONG
W32kPlanPlacement(
    _Out_writes_(Capacity) PW32K_PLACEMENT List,
    _In_ ULONG Capacity,
    _In_ PW32K_WINDOW Window,
    _In_ const WINDOWPOS *Pos,
    _In_ BOOLEAN Passive)
{
    W32K_PLAN Plan = { List, 0, Capacity, FALSE };
    HWND Place = W32kNormalizeInsertAfter(Pos->hwndInsertAfter);
    PW32K_WINDOW Parent = Window->Parent;
    PW32K_WINDOW After = NULL;
    PW32K_WINDOW Anchor = NULL;
    PW32K_WINDOW Sibling;
    HWND TreePlace;
    HWND Band = NULL;
    BOOLEAN AfterTopmost = FALSE;
    BOOLEAN KeepPlace = FALSE;
    BOOLEAN OnPath = FALSE;
    WINDOWPOS Alone;
    ULONG GroupEnd;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Capacity != 0);

    if (!W32kMovesOwnerTree(Window, Pos->flags))
        return W32kPlanAlone(&Plan, Window, Pos);

    /* A window that gets activated goes to the top of its band; one that is active already goes where the caller says */
    if (!Passive && W32kPlacementActivates(Window, Pos->flags) && !W32kIsActiveWindow(Window) && Place != HWND_TOPMOST && Place != HWND_NOTOPMOST)
        Place = HWND_TOP;

    if (W32kIsInsertAfterWindow(Place))
    {
        After = W32kValidateWindow(Place);
        if (After == Window)
            return W32kPlanAlone(&Plan, Window, Pos);
    }

    if (Place == HWND_NOTOPMOST && !W32kIsTopmost(Window) && !W32kOwnsTopmostWindow(Window))
    {
        KeepPlace = TRUE;
        OnPath = TRUE;
        After = W32kPreviousSibling(Parent, Window);
        while (After != NULL && W32kImeOwner(After) == Window)
            After = W32kPreviousSibling(Parent, After);
    }
    else if (Place == HWND_TOPMOST || Place == HWND_NOTOPMOST)
    {
        Band = Place;
    }
    else if (Place == HWND_TOP && W32kIsTopmost(Window))
    {
        Place = HWND_TOPMOST;
        Band = HWND_TOPMOST;
    }
    else if (After != NULL && !W32kIsTopmost(Window) && W32kIsTopmost(After))
    {
        Band = HWND_TOPMOST;
        AfterTopmost = TRUE;
    }
    else if (Place != HWND_BOTTOM && !W32kIsTopmost(Window))
    {
        Plan.SkipTopmost = TRUE;
        OnPath = After != NULL;
    }

    if (OnPath)
    {
        ASSERT(Band == NULL);
        /* A window that is not active and owns none moves alone behind a window of its tree at or above their owner */
        if (After != NULL && W32kMovingOwner(Window, TRUE) != NULL && !W32kOwnsWindows(Window) &&
            !W32kIsActiveWindow(Window) &&
            W32kIsOwnedBy(After, W32kMovingRoot(Window)) && W32kIsAtOrAbove(After, Window->Owner))
        {
            Alone = *Pos;
            Alone.hwndInsertAfter = W32kWindowHandle(After);
            return W32kPlanAlone(&Plan, Window, &Alone);
        }
        TreePlace = W32kPlaceOfTree(Window, After);
        Plan.SkipTopmost = TRUE;
        W32kPlanAddPath(&Plan, Window, KeepPlace ? Window : After);
        if (KeepPlace || W32kIsActiveWindow(Window) || (Plan.Count != 0 && List[0].Window != Window))
            Place = TreePlace;
        GroupEnd = Plan.Count;
    }
    else if (Place == HWND_BOTTOM)
    {
        W32kPlanAddBottom(&Plan, Window);
        GroupEnd = Plan.Count;
    }
    else
    {
        W32kPlanAddGroup(&Plan, Window, NULL, 0);
        GroupEnd = Plan.Count;
        if (After == NULL || !W32kIsTopmost(Window))
            W32kPlanAddOwners(&Plan, Window);
    }
    if (Plan.Count == 0)
        return 0;

    if (Place == HWND_BOTTOM && List[0].Window != Window)
    {
        Anchor = W32kPreviousSibling(Parent, NULL);
        while (Anchor != NULL && (W32kPlanFind(&Plan, Anchor) != NULL || W32kIsShellWindow(Anchor)))
            Anchor = W32kPreviousSibling(Parent, Anchor);
        if (Anchor != NULL && W32kIsTopmost(Anchor))
            Anchor = NULL;
    }
    else if (Band == HWND_NOTOPMOST)
    {
        for (Sibling = W32kNextSibling(Parent, NULL); Sibling != NULL && W32kIsTopmost(Sibling);
             Sibling = W32kNextSibling(Parent, Sibling))
        {
            if (W32kPlanFind(&Plan, Sibling) == NULL)
                Anchor = Sibling;
        }
    }
    if (Anchor != NULL)
        Place = W32kWindowHandle(Anchor);

    W32kPlanOrder(&Plan, Window, Pos, Place, Band, AfterTopmost, GroupEnd);
    return Plan.Count;
}
