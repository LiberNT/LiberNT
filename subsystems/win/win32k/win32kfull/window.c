/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows: creation, the window tree, destruction and the window data services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "dpivirt.h"
#include "composep.h"
#include "arrange.h"
#include "placement.h"
#include <libernt/dwmframe.h>

#define ZBID_DESKTOP 1

#define W32K_HWND_MESSAGE ((HWND)(LONG_PTR)-3)
#define W32K_DEFAULT_COORD ((INT)0x80000000)
#define W32K_DEFAULT_COORD16 0x8000

static PRTL_ATOM_TABLE W32kPropertyAtomTable(_In_ PW32K_WINDOW Window);

static
VOID
NTAPI
W32kWindowCleanup(
    _Inout_ PW32K_USER_OBJECT Object)
{
    PW32K_WINDOW Window = (PW32K_WINDOW)Object;
    PW32K_PROPERTY Property;
    PRTL_ATOM_TABLE Table;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED);
    ASSERT(IsListEmpty(&Window->Children));

    W32kFreeWindowScroll(Window);
    ASSERT(Window->Scroll == NULL);
    W32kFreeMagContexts(Window);
    ASSERT(Window->MagContexts == NULL);
    W32kForgetVisualIdentifier(Window);
    ASSERT(!Window->HasVisualId);
    W32kDestroyWindowPalmZones(Window);
    if (Window->View != NULL)
    {
        W32kSetUserObjectView(Window, NULL, NULL);
        W32kFreeDesktopHeap(Window->Desktop, Window->View);
        Window->View = NULL;
    }
    if (Window->Text.Buffer != NULL)
    {
        ExFreePoolWithTag(Window->Text.Buffer, W32K_TAG_TEXT);
        Window->Text.Buffer = NULL;
    }
    while (!IsListEmpty(&Window->Properties))
    {
        Property = CONTAINING_RECORD(RemoveHeadList(&Window->Properties), W32K_PROPERTY, Link);
        Table = Property->AtomOwned ? W32kPropertyAtomTable(Window) : NULL;
        if (Table != NULL)
            RtlDeleteAtomFromAtomTable(Table, Property->Atom);
        ExFreePoolWithTag(Property, W32K_TAG_TEXT);
    }
    if (Window->Class != NULL)
    {
        W32kReleaseWindowClass(Window->Class);
        Window->Class = NULL;
    }
    if (Window->Flags & W32K_WINDOW_DESKTOP_REFERENCED)
    {
        Window->Flags &= ~W32K_WINDOW_DESKTOP_REFERENCED;
        ObDereferenceObjectDeferDelete(Window->Desktop);
    }
}

NTSTATUS
W32kInitializeWindows(VOID)
{
    PAGED_CODE();

    W32kRegisterUserCleanup(W32kUserWindow, W32kWindowCleanup);
    return STATUS_SUCCESS;
}

PW32K_WINDOW
W32kValidateWindow(
    _In_opt_ HWND Handle)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateUserHandle(Handle, W32kUserWindow);
    if (Window == NULL || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        return NULL;
    return Window;
}

PW32K_WINDOW
W32kGetDesktopWindow(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_FULL_DESKTOP FullDesktop = W32kFullDesktop(Desktop);

    return FullDesktop != NULL ? FullDesktop->DesktopWindow : NULL;
}

HWND
NTAPI
W32kTopLevelWindow(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    PW32K_WINDOW Desktop;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
        return NULL;
    Desktop = W32kGetDesktopWindow(Window->Desktop);
    while (Window->Parent != NULL && Window->Parent != Desktop)
        Window = Window->Parent;
    return W32kWindowHandle(Window);
}

BOOLEAN
NTAPI
W32kWindowScreenRect(
    _In_ HWND Handle,
    _Out_ PRECT Rect)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        RtlZeroMemory(Rect, sizeof(*Rect));
        return FALSE;
    }
    *Rect = Window->WindowRect;
    W32kParentToScreenRect(Window, Rect);
    return TRUE;
}

NTSTATUS
NTAPI
W32kWindowPresentState(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
        return STATUS_INVALID_HANDLE;
    if (Window->ClientRect.left >= Window->ClientRect.right || Window->ClientRect.top >= Window->ClientRect.bottom)
        return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    for (; Window != NULL; Window = Window->Parent)
    {
        if (!(Window->Style & WS_VISIBLE) || (Window->Style & WS_MINIMIZE))
            return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    }
    return STATUS_SUCCESS;
}

static
HWND
W32kViewHandle(
    _In_ PLIST_ENTRY Entry,
    _In_ PLIST_ENTRY Head)
{
    if (Entry == Head)
        return NULL;
    return W32kWindowHandle(CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink));
}

VOID
W32kUpdateWindowView(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW_VIEW View = Window->View;

    ASSERT(W32kIsUserLockedExclusive());

    if (View == NULL)
        return;
    W32kFlipWindowChanged(Window);

    if (Window->Parent != NULL && !IsListEmpty(&Window->SiblingLink))
    {
        View->Next = HandleToULong(W32kViewHandle(Window->SiblingLink.Flink, &Window->Parent->Children));
        View->Previous = HandleToULong(W32kViewHandle(Window->SiblingLink.Blink, &Window->Parent->Children));
    }
    else
    {
        View->Next = 0;
        View->Previous = 0;
    }

    View->Style = Window->Style;
    View->ExStyle = Window->ExStyle;
    View->Flags = Window->Flags & (W32K_WINDOW_UNICODE | W32K_WINDOW_DESTROYING | W32K_WINDOW_SERVER_PROC |
                                   W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE);
    if (Window->Flags & W32K_WINDOW_NCACTIVATED)
        View->Flags |= W32K_WINDOW_VIEW_NCACTIVE;
    if (W32kIsWindowArranged(Window))
        View->Flags |= W32K_WINDOW_VIEW_ARRANGED;
    View->Instance = Window->Instance;
    View->WindowProc = Window->WindowProc;
    View->ProcIndex = Window->ProcIndex;
    View->Fnid = Window->Fnid;
    View->UserData = Window->UserData;
    View->Id = Window->Id;
    View->DialogInfo = Window->DialogInfo;
    View->SystemSubMenu = HandleToULong(W32kWindowSystemSubMenu(Window));
    View->Parent = HandleToULong(Window->Parent != NULL ? W32kWindowHandle(Window->Parent) : Window->GoneParent);
    View->Owner = HandleToULong(Window->Owner != NULL ? W32kWindowHandle(Window->Owner) : Window->GoneOwner);
    View->InputContext = HandleToULong(Window->InputContext);
    View->LastActivePopup = HandleToULong(Window->LastActivePopup);
    View->FirstChild = HandleToULong(W32kViewHandle(Window->Children.Flink, &Window->Children));
    View->LastChild = HandleToULong(W32kViewHandle(Window->Children.Blink, &Window->Children));
    View->ScreenWindowRect = Window->WindowRect;
    View->ScreenClientRect = Window->ClientRect;
    View->ScreenNormalRect = Window->NormalRect;
    W32kParentToScreenRect(Window, &View->ScreenNormalRect);
    View->WindowRect = Window->WindowRect;
    View->ClientRect = Window->ClientRect;
    W32kScreenToParentRect(Window, &View->WindowRect);
    W32kScreenToParentRect(Window, &View->ClientRect);
    View->TextLength = Window->Text.Length / sizeof(WCHAR);
    View->Dpi = W32kWindowDpiLocked(Window);
    View->DpiContext = W32kWindowDpiContext(Window);
    View->WindowExtra = Window->WindowExtra;
    View->DialogControlDpiBehavior = Window->DialogControlDpiBehavior;
    View->DpiHosting = Window->DpiHosting;
}

static
VOID
W32kUpdateNeighbourViews(
    _In_ PW32K_WINDOW Parent,
    _In_ PLIST_ENTRY Previous,
    _In_ PLIST_ENTRY Next)
{
    W32kUpdateWindowView(Parent);
    if (Previous != &Parent->Children)
        W32kUpdateWindowView(CONTAINING_RECORD(Previous, W32K_WINDOW, SiblingLink));
    if (Next != &Parent->Children)
        W32kUpdateWindowView(CONTAINING_RECORD(Next, W32K_WINDOW, SiblingLink));
}

static
VOID
W32kUnlinkWindow(
    _Inout_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Previous;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Parent == NULL || IsListEmpty(&Window->SiblingLink))
        return;

    Previous = Window->SiblingLink.Blink;
    Next = Window->SiblingLink.Flink;
    RemoveEntryList(&Window->SiblingLink);
    InitializeListHead(&Window->SiblingLink);
    W32kUpdateNeighbourViews(Window->Parent, Previous, Next);
}

/*
 * The entry HWND_TOP places a window above that is not topmost; Entry is the first one below the topmost windows. The windows
 * of the foreground queue go above all, and so do those of a thread that may still take the foreground. Those of another thread
 * go above the highest visible window of that thread, or below the last visible window of the foreground queue when the thread has
 * none. No window goes below its owner.
 */
PLIST_ENTRY
W32kTopPlace(
    _In_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Parent,
    _In_ PLIST_ENTRY Entry)
{
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();
    PLIST_ENTRY Place = Entry;
    PW32K_WINDOW Sibling;

    ASSERT(W32kIsUserLocked());
    ASSERT(Window->Parent == Parent);

    if (!(Parent->Flags & W32K_WINDOW_DESKTOP) || Window->Thread == NULL || W32kThreadQueue(Window->Thread) == NULL ||
        W32kThreadInput(Window->Thread) == Foreground || W32kHoldsForegroundRight(Window->Thread))
        return Entry;
    for (; Entry != &Parent->Children; Entry = Entry->Flink)
    {
        Sibling = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        ASSERT(!(Sibling->ExStyle & WS_EX_TOPMOST));
        /* FIXME: whether the shell window counts as a window of its thread is not measured */
        if (W32kIsShellWindow(Sibling))
            break;
        if (Sibling == Window || Sibling == Window->Owner)
            return Entry;
        if (!(Sibling->Style & WS_VISIBLE) || Sibling->Thread == NULL)
            continue;
        if (Sibling->Thread == Window->Thread)
            return Entry;
        if (Foreground != NULL && W32kThreadQueue(Sibling->Thread) != NULL && W32kThreadInput(Sibling->Thread) == Foreground)
            Place = Entry->Flink;
    }
    return Place;
}

/* The topmost windows come first among the siblings; HWND_TOP places a window at the top of its band */
VOID
W32kLinkWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Parent,
    _In_opt_ HWND InsertAfter)
{
    PW32K_WINDOW After = NULL;
    PW32K_WINDOW Next;
    PLIST_ENTRY Entry;
    BOOLEAN Topmost = (Window->ExStyle & WS_EX_TOPMOST) != 0;
    BOOLEAN Top = InsertAfter == HWND_TOP;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Parent == Parent);

    if (InsertAfter == HWND_NOTOPMOST)
    {
        /* HWND_NOTOPMOST has no effect on a window that is not topmost */
        if (!Topmost && !IsListEmpty(&Window->SiblingLink))
            return;
        Topmost = FALSE;
        InsertAfter = HWND_TOP;
    }
    if (InsertAfter != HWND_BOTTOM && InsertAfter != HWND_TOP && InsertAfter != HWND_TOPMOST)
    {
        After = W32kValidateWindow(InsertAfter);
        /* A window that is still being created has its parent already, but no place among the others */
        if (After == NULL || After->Parent != Parent || After == Window || IsListEmpty(&After->SiblingLink))
        {
            After = NULL;
            InsertAfter = HWND_TOP;
        }
    }

    W32kUnlinkWindow(Window);
    if (InsertAfter == HWND_BOTTOM && !IsListEmpty(&Parent->Children))
    {
        Next = CONTAINING_RECORD(Parent->Children.Blink, W32K_WINDOW, SiblingLink);
        if (W32kIsShellWindow(Next))
            After = Next;
    }
    /* No window goes below the shell window */
    if (After != NULL && W32kIsShellWindow(After))
    {
        InsertTailList(&After->SiblingLink, &Window->SiblingLink);
        Topmost = FALSE;
    }
    else if (InsertAfter == HWND_BOTTOM)
    {
        InsertTailList(&Parent->Children, &Window->SiblingLink);
        Topmost = FALSE;
    }
    else if (InsertAfter == HWND_TOPMOST)
    {
        InsertHeadList(&Parent->Children, &Window->SiblingLink);
        Topmost = TRUE;
    }
    else if (After == NULL)
    {
        Entry = Parent->Children.Flink;
        while (!Topmost && Entry != &Parent->Children)
        {
            Next = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
            if (!(Next->ExStyle & WS_EX_TOPMOST))
                break;
            /* A window owned by a topmost window is topmost, above its owner */
            if (Next == Window->Owner)
            {
                Topmost = TRUE;
                break;
            }
            Entry = Entry->Flink;
        }
        if (Top && !Topmost)
            Entry = W32kTopPlace(Window, Parent, Entry);
        InsertTailList(Entry, &Window->SiblingLink);
    }
    else
    {
        InsertHeadList(&After->SiblingLink, &Window->SiblingLink);
        /* Placed among the topmost windows, a window becomes topmost; placed below them, it is no longer */
        if (!(After->ExStyle & WS_EX_TOPMOST))
        {
            Topmost = FALSE;
        }
        else if (Window->SiblingLink.Flink != &Parent->Children &&
                 (CONTAINING_RECORD(Window->SiblingLink.Flink, W32K_WINDOW, SiblingLink)->ExStyle & WS_EX_TOPMOST))
        {
            Topmost = TRUE;
        }
    }
    if (Topmost)
        Window->ExStyle |= WS_EX_TOPMOST;
    else
        Window->ExStyle &= ~WS_EX_TOPMOST;

    W32kUpdateNeighbourViews(Parent, Window->SiblingLink.Blink, Window->SiblingLink.Flink);
    W32kUpdateWindowView(Window);
}

/* Directly above a sibling, in the band of that sibling */
VOID
W32kLinkWindowAbove(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Sibling)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window != Sibling);
    ASSERT(Window->Parent != NULL);
    ASSERT(Window->Parent == Sibling->Parent);

    if (Window->SiblingLink.Flink != &Sibling->SiblingLink)
    {
        W32kUnlinkWindow(Window);
        InsertTailList(&Sibling->SiblingLink, &Window->SiblingLink);
    }
    Window->ExStyle = (Window->ExStyle & ~WS_EX_TOPMOST) | (Sibling->ExStyle & WS_EX_TOPMOST);
    W32kUpdateNeighbourViews(Window->Parent, Window->SiblingLink.Blink, Window->SiblingLink.Flink);
    W32kUpdateWindowView(Window);
}

/* An IME window starts directly below its owner, or between the default IME window and the owner once that is above.
 * The user interface windows of the default IME window start above it. */
static
VOID
W32kLinkCreatedWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Parent)
{
    PW32K_WINDOW Owner = W32kImeOwner(Window);
    PW32K_WINDOW Default = (Owner != NULL) ? W32kValidateWindow(W32kDefaultImeWindow(Window->Thread)) : NULL;

    if (Default != NULL && Window->Owner == Default)
        W32kLinkWindowAbove(Window, Default);
    else if (Default != NULL && Default != Window && Default->Owner == Owner)
        W32kLinkWindowAbove(Window, Owner);
    else
        W32kLinkWindow(Window, Parent, (Owner != NULL) ? W32kWindowHandle(Owner) : HWND_TOP);
}

BOOLEAN
W32kIsChildOf(
    _In_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Parent)
{
    PW32K_WINDOW Current;

    for (Current = Window->Parent; Current != NULL; Current = Current->Parent)
    {
        if (Current == Parent)
            return TRUE;
        if (!(Current->Style & WS_CHILD))
            break;
    }
    return FALSE;
}

BOOLEAN
W32kSetWindowText(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ PCUNICODE_STRING Text)
{
    PWCHAR Buffer = NULL;

    ASSERT(W32kIsUserLockedExclusive());

    if (Text != NULL && Text->Length != 0)
    {
        ASSERT((Text->Length & 1) == 0);
        Buffer = ExAllocatePoolWithTag(PagedPool, Text->Length + sizeof(WCHAR), W32K_TAG_TEXT);
        if (Buffer == NULL)
            return FALSE;
        RtlCopyMemory(Buffer, Text->Buffer, Text->Length);
        Buffer[Text->Length / sizeof(WCHAR)] = UNICODE_NULL;
    }

    if (Window->Text.Buffer != NULL)
        ExFreePoolWithTag(Window->Text.Buffer, W32K_TAG_TEXT);
    Window->Text.Buffer = Buffer;
    Window->Text.Length = (Buffer != NULL) ? Text->Length : 0;
    Window->Text.MaximumLength = (Buffer != NULL) ? Text->Length + sizeof(WCHAR) : 0;
    W32kUpdateWindowView(Window);
    return TRUE;
}

static
PW32K_WINDOW
W32kAllocateWindow(
    _In_opt_ PW32K_THREAD W32Thread,
    _In_ PW32K_DESKTOP Desktop,
    _Inout_ PW32K_CLASS Class,
    _In_ BOOLEAN Ansi)
{
    PW32K_CLASS_VIEW ClassView;
    PW32K_WINDOW Window;
    HANDLE Handle;

    ASSERT(W32kIsUserLockedExclusive());

    ClassView = W32kGetClassView(Class, Desktop);
    if (ClassView == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    Window = W32kCreateUserObject(W32kUserWindow, sizeof(W32K_WINDOW), W32Thread, &Handle);
    if (Window == NULL)
        return NULL;

    InitializeListHead(&Window->OwnedWindows);
    InitializeListHead(&Window->OwnerLink);
    InitializeListHead(&Window->Children);
    InitializeListHead(&Window->SiblingLink);
    InitializeListHead(&Window->ThreadLink);
    InitializeListHead(&Window->Properties);
    Window->Thread = W32Thread;
    Window->Desktop = Desktop;
    Window->Band = ZBID_DESKTOP;
    Window->WindowExtra = max(Class->WindowExtra, 0);
    if ((ULONG)Window->WindowExtra <= MAXLONG - sizeof(W32K_WINDOW_VIEW))
        Window->View = W32kAllocateDesktopHeap(Desktop, sizeof(W32K_WINDOW_VIEW) + (ULONG)Window->WindowExtra);
    if (Window->View == NULL)
    {
        Window->Flags |= W32K_WINDOW_KERNEL_DESTROYED;
        W32kDestroyUserObject(Window);
        return NULL;
    }

    Class->Windows++;
    Window->Class = Class;
    if (W32Thread != NULL)
    {
        ObReferenceObject(Desktop);
        Window->Flags |= W32K_WINDOW_DESKTOP_REFERENCED;
        InsertTailList(&W32kThreadQueue(W32Thread)->Windows, &Window->ThreadLink);
    }

    Window->WindowProc = Class->WindowProc;
    Window->ProcIndex = Class->ProcIndex;
    if (W32kIsKernelWindowProc(Class->ProcIndex) ||
        (Class->ProcIndex != W32K_NO_CLIENT_PROC ? !Ansi : !(Class->Flags & W32K_CLASS_ANSI)))
    {
        Window->Flags |= W32K_WINDOW_UNICODE;
    }
    if (Class->Flags & W32K_CLASS_SERVER_PROC)
        Window->Flags |= W32K_WINDOW_SERVER_PROC;

    if (W32kIsPopupMenuWindow(Window))
        Window->Fnid = W32K_FNID_BUILTIN | W32kProcMenu;
    Window->View->ClassOffset = W32kDesktopHeapOffset(Desktop, ClassView);
    W32kSetUserObjectView(Window, Desktop, Window->View);
    W32kUpdateWindowView(Window);
    return Window;
}

VOID
W32kSetWindowOwner(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW Owner)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Owner != Window);
    ASSERT(Owner == NULL || W32kWindowAlive(Owner));
    ASSERT((Window->Owner == NULL) == IsListEmpty(&Window->OwnerLink));

    if (Window->Owner != NULL)
    {
        RemoveEntryList(&Window->OwnerLink);
        InitializeListHead(&Window->OwnerLink);
    }
    Window->Owner = Owner;
    if (Owner != NULL)
        InsertTailList(&Owner->OwnedWindows, &Window->OwnerLink);
}

/*
 * No window keeps a pointer to an owner that goes. A window that is not under the desktop, or whose owner has the child
 * style, outlives its owner and still names it.
 */
static
VOID
W32kForgetOwner(
    _In_ PW32K_WINDOW Owner)
{
    PW32K_WINDOW Other;
    BOOLEAN Named;

    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&Owner->OwnedWindows))
    {
        Other = CONTAINING_RECORD(Owner->OwnedWindows.Flink, W32K_WINDOW, OwnerLink);
        ASSERT(Other->Owner == Owner);
        W32kLeaveChildInput(Other, Owner);
        W32kSetWindowOwner(Other, NULL);
        Named = (Owner->Style & WS_CHILD) || Other->Parent == NULL || !(Other->Parent->Flags & W32K_WINDOW_DESKTOP);
        Other->GoneOwner = Named ? W32kWindowHandle(Owner) : NULL;
        W32kUpdateWindowView(Other);
    }
}

static
VOID
W32kFreeWindowObject(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Parent = Window->Parent;
    PW32K_WINDOW Other;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(IsListEmpty(&Window->Children));
    ASSERT(!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED));
    Window->Flags |= W32K_WINDOW_DESTROYING;

    for (Other = Window->Owner; Other != NULL; Other = Other->Owner)
    {
        if (Other->LastActivePopup != W32kWindowHandle(Window))
            continue;
        Other->LastActivePopup = NULL;
        W32kUpdateWindowView(Other);
    }
    W32kFreeWindowHotKeys(Window);
    W32kClipboardWindowGone(Window);
    W32kFreeWindowMenus(Window);
    W32kFreeWindowIcons(Window);
    W32kShellWindowGone(Window);
    W32kForgetDepartedWindow(Window);
    W32kImeWindowGone(Window);

    W32kForgetOwner(Window);

    W32kUnlinkWindow(Window);
    W32kLeaveChildInput(Window, Parent);
    W32kLeaveChildInput(Window, Window->Owner);
    W32kSetWindowOwner(Window, NULL);
    Window->Parent = NULL;
    W32kUpdateLockWindowGone(Window);
    W32kFreeWindowRegion(Window);
    W32kFreeWindowDces(Window);
    W32kCleanupWindowRedirection(Window);
    if (!IsListEmpty(&Window->ThreadLink))
    {
        RemoveEntryList(&Window->ThreadLink);
        InitializeListHead(&Window->ThreadLink);
    }
    W32kDelegateWindowDestroyed(W32kWindowHandle(Window));
    W32kReleaseWindowInput(Window);
    W32kRemoveWindowMessages(Window);
    W32kFreeWindowPaint(Window);
    W32kForegroundBoostWindowGone(Window);
    W32kFreeUipiFilter(&Window->MessageFilter);
    W32kShutdownBlockWindowGone(Window);
    W32kTooltipDismissWindowGone(Window);
    W32kGhostWindowGone(Window);
    W32kPointerTargetWindowGone(Window);
    W32kDCompositionWindowDestroyed(W32kWindowHandle(Window));
    W32kCompletionWindowDestroyed(Window);
    Window->Flags |= W32K_WINDOW_KERNEL_DESTROYED;
    W32kDestroyUserObject(Window);
}

static
VOID
W32kFreeWindowTreeSilently(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&Window->Children))
        W32kFreeWindowTreeSilently(CONTAINING_RECORD(Window->Children.Flink, W32K_WINDOW, SiblingLink));
    W32kFreeWindowObject(Window);
}

/* A window that goes gives the focus to its parent, before it is told and again before its children go */
static
VOID
W32kPassFocusOfDestroyed(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32kGetCurrentThread());
    PW32K_WINDOW Parent = Window->Parent;

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL || Window->Thread != W32kGetCurrentThread() || (PW32K_WINDOW)Input->Focus != Window)
        return;
    if ((Window->Style & (WS_CHILD | WS_POPUP)) != WS_CHILD || !W32kWindowAlive(Parent) ||
        (Parent->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
        Parent = NULL;
    W32kSetFocus(Parent);
}

static
VOID
W32kSendDestroyMessages(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK ChildLock;
    W32K_POOL_LOCK ChildrenLock;
    HWND *Children;
    PW32K_WINDOW Child;
    ULONG Count;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    W32kPassFocusOfDestroyed(Window);
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return;
    W32kSendMessage(Window, WM_DESTROY, 0, 0, FALSE);
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return;

    Count = W32kSnapshotChildren(Window, &Children, &ChildrenLock);
    for (Index = 0; Index < Count; Index++)
    {
        Child = W32kValidateWindow(Children[Index]);
        if (Child != NULL && Child->Parent == Window)
        {
            W32kThreadLock(Child, &ChildLock);
            W32kSendDestroyMessages(Child);
            W32kThreadUnlock(&ChildLock);
        }
    }
    if (Children != NULL)
        W32kFreeSnapshot(Children, &ChildrenLock);
}

static
VOID
W32kOrphanChild(
    _Inout_ PW32K_WINDOW Child,
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Child->Parent == Window);
    ASSERT(Child->Thread != Window->Thread);

    Child->Style &= ~WS_VISIBLE;
    W32kUnlinkWindow(Child);
    W32kLeaveChildInput(Child, Window);
    Child->Parent = NULL;
    Child->GoneParent = W32kWindowHandle(Window);
    W32kInvalidateDces();
    W32kUpdateWindowView(Child);
}

static
VOID
W32kFreeWindowTree(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32kGetCurrentThread());
    W32K_THREAD_LOCK ChildLock;
    PW32K_WINDOW Child;

    ASSERT(W32kIsUserLockedExclusive());

    Window->Flags |= W32K_WINDOW_DESTROYING;
    W32kPassFocusOfDestroyed(Window);
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && Input != NULL && (PW32K_WINDOW)Input->Capture == Window)
        W32kSetCaptureLocked(Input, NULL);
    while (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && !IsListEmpty(&Window->Children))
    {
        Child = CONTAINING_RECORD(Window->Children.Flink, W32K_WINDOW, SiblingLink);
        W32kThreadLock(Child, &ChildLock);
        Child->Flags |= W32K_WINDOW_DESTROYING;
        W32kUnregisterImeWindow(Child);
        /* The thread of the child sends its WM_NCDESTROY, after the parent had its own */
        if (Child->Thread != NULL && Child->Thread != Window->Thread && W32kPostWindowDestroy(Child))
        {
            Child->DestroyFollowsParent = TRUE;
            W32kOrphanChild(Child, Window);
            W32kThreadUnlock(&ChildLock);
            continue;
        }
        W32kFreeWindowTree(Child);
        if (!(Child->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            W32kFreeWindowObject(Child);
        W32kThreadUnlock(&ChildLock);
    }
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return;

    Window->NcDestroySent = TRUE;
    W32kSendMessage(Window, WM_NCDESTROY, 0, 0, FALSE);
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        while (!IsListEmpty(&Window->Children))
            W32kFreeWindowTreeSilently(CONTAINING_RECORD(Window->Children.Flink, W32K_WINDOW, SiblingLink));
        W32kFreeWindowObject(Window);
    }
}

VOID
W32kFinishWindowDestroy(
    _Inout_ PW32K_WINDOW Window)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->DestroyFollowsParent);
    ASSERT(Window->GoneParent != NULL);
    ASSERT(Window->Thread == W32kGetCurrentThread());

    W32kFreeWindowTree(Window);
}

BOOLEAN
W32kDestroyWindow(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Desktop;
    PW32K_WINDOW Other;
    W32K_POOL_LOCK OwnedLock;
    HWND *Owned;
    ULONG Count;
    ULONG Index;
    BOOLEAN Nested;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (Window->DestroySent || !W32kWindowAlive(Window))
        return TRUE;

    /* A window destroyed again from its own hide or deactivation is destroyed there, and the outer call finds it gone */
    Nested = (Window->Flags & W32K_WINDOW_DESTROYING) != 0;
    W32kThreadLock(Window, &WindowLock);
    Window->Flags |= W32K_WINDOW_DESTROYING;
    W32kUpdateWindowView(Window);
    W32kUnregisterImeWindow(Window);

    if (Nested)
        NOTHING;
    else if ((Window->Style & WS_CHILD) && !(Window->ExStyle & WS_EX_NOPARENTNOTIFY) && Window->Parent != NULL &&
             Window->Parent != W32kGetDesktopWindow(Window->Desktop))
    {
        W32kSendMessage(Window->Parent, WM_PARENTNOTIFY, MAKEWPARAM(WM_DESTROY, (WORD)Window->Id),
                        (LPARAM)W32kWindowHandle(Window), FALSE);
    }
    else if ((!(Window->Style & WS_VISIBLE) || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)) && W32kIsTaskWindow(Window))
    {
        /* Hiding a visible window reports it, to the shell hooks as well */
        W32kPostShellHookWindows(Window->Desktop, HSHELL_WINDOWDESTROYED, (LPARAM)W32kWindowHandle(Window), FALSE);
    }

    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && (Window->Style & WS_VISIBLE))
    {
        if (Window->Style & WS_CHILD)
            W32kShowWindow(Window, SW_HIDE);
        else
            W32kSetWindowPos(Window, NULL, 0, 0, 0, 0,
                             SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && !(Window->Style & WS_CHILD))
    {
        Desktop = W32kGetDesktopWindow(Window->Desktop);
        Count = (Desktop != NULL) ? W32kSnapshotChildren(Desktop, &Owned, &OwnedLock) : 0;
        for (Index = 0; Index < Count; Index++)
        {
            Other = W32kValidateWindow(Owned[Index]);
            if (Other == NULL || Other->Owner != Window)
                continue;
            /* The default IME window outlives the window that owns it for now */
            if (Other->Thread == Window->Thread && W32kWindowHandle(Other) != W32kDefaultImeWindow(Other->Thread))
            {
                W32kDestroyWindowUnlessHooked(Other);
            }
            else
            {
                W32kLeaveChildInput(Other, Window);
                W32kSetWindowOwner(Other, NULL);
                W32kUpdateWindowView(Other);
            }
        }
        if (Count != 0)
            W32kFreeSnapshot(Owned, &OwnedLock);
    }

    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        W32kDeactivateDestroyedWindow(Window);
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        W32kReleaseClipboardOwner(Window);
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        Window->DestroySent = TRUE;
        W32kNotifyWinEvent(EVENT_OBJECT_DESTROY, Window, OBJID_WINDOW, 0);
    }
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        W32kSendDestroyMessages(Window);
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        W32kFreeWindowTree(Window);

    W32kThreadUnlock(&WindowLock);
    return TRUE;
}

/* The children other threads created below a window that goes with its thread are hidden and wait, without a parent, until
 * their own threads look for a message */
static
VOID
W32kOrphanOtherChildren(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Child;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = Window->Children.Flink; Entry != &Window->Children; Entry = Next)
    {
        Next = Entry->Flink;
        Child = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Child->Thread == NULL || Child->Thread == Window->Thread)
        {
            W32kOrphanOtherChildren(Child);
            continue;
        }
        if (W32kPostWindowDestroy(Child))
        {
            Child->DestroyFollowsParent = TRUE;
            W32kOrphanChild(Child, Window);
        }
    }
}

/* The place of a visible child in the client area of a parent that stays */
static
BOOLEAN
W32kGetPlaceInParent(
    _In_ PW32K_WINDOW Window,
    _Out_ PW32K_RGN Place)
{
    PW32K_WINDOW Parent = Window->Parent;

    ASSERT(W32kIsUserLockedExclusive());

    W32kRgnInitialize(Place);
    if (!(Window->Style & WS_VISIBLE) || Parent == NULL || Parent->Thread == NULL || Parent->Thread == Window->Thread ||
        (Parent->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
        return FALSE;
    if (!W32kGetWindowVisibleRegion(Window, DCX_WINDOW, Place) || Place->Count == 0)
        return FALSE;
    W32kRgnOffset(Place, -Parent->ClientRect.left, -Parent->ClientRect.top);
    return TRUE;
}

VOID
W32kDestroyThreadWindows(
    _Inout_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    PW32K_WINDOW Foreground = W32kGetForegroundWindow();
    BOOLEAN HadForeground = Foreground != NULL && Foreground->Thread == W32Thread;
    HWND Next = W32kForegroundAfterThread(W32Thread);
    PW32K_WINDOW NextWindow;
    W32K_THREAD_LOCK ParentLock;
    PW32K_WINDOW Parent;
    PW32K_WINDOW Window;
    BOOLEAN Uncovers;
    W32K_RGN Place;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    /* The threads of its children keep the input queue, unless a window of another queue comes to the foreground */
    NextWindow = W32kValidateWindow(Next);
    if (!HadForeground || NextWindow == NULL || W32kWindowInput(NextWindow) == W32kThreadInput(W32Thread))
        W32kPassInputToChildThread(W32Thread);
    while (!IsListEmpty(&Queue->Windows))
    {
        Window = CONTAINING_RECORD(Queue->Windows.Flink, W32K_WINDOW, ThreadLink);
        ASSERT(Window->Thread == W32Thread);
        W32kShellThreadWindowGone(Window);
        Parent = Window->Parent;
        Uncovers = W32kGetPlaceInParent(Window, &Place);
        W32kOrphanOtherChildren(Window);
        if (Uncovers)
            W32kThreadLock(Parent, &ParentLock);
        W32kFreeWindowTreeSilently(Window);
        if (Uncovers)
        {
            if (W32kWindowAlive(Parent))
                W32kRedrawWindow(Parent, &Place, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            W32kThreadUnlock(&ParentLock);
        }
        W32kRgnFree(&Place);
    }
    if (HadForeground && W32Thread->Desktop != NULL)
        W32kPassForegroundOn(W32Thread->Desktop, Next);
}

/* A thread that owns windows or hooks keeps its desktop */
BOOLEAN
NTAPI
W32kThreadHoldsDesktop(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    return (Queue != NULL && !IsListEmpty(&Queue->Windows)) || W32kThreadOwnsHooks(W32Thread);
}

VOID
NTAPI
W32kThreadDesktopChanged(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Queue == NULL)
        return;
    Queue->WindowsPublished = FALSE;
    W32kPublishThreadWindows(W32Thread);
}

static
PW32K_WINDOW
W32kCreateServerWindow(
    _In_ PW32K_DESKTOP Desktop,
    _In_ PCWSTR ClassName,
    _In_ ULONG Flags,
    _In_ PW32K_SERVER_PROC ServerProc,
    _In_ PRECT Rect)
{
    UNICODE_STRING Name;
    PW32K_WINDOW Window;
    PW32K_CLASS Class;
    RTL_ATOM Atom;

    ASSERT(W32kIsUserLockedExclusive());

    RtlInitUnicodeString(&Name, ClassName);
    if (!NT_SUCCESS(W32kLookupClassAtom(&Name, &Atom)))
        return NULL;
    Class = W32kFindSystemClass(Atom);
    if (Class == NULL)
        return NULL;

    Window = W32kAllocateWindow(NULL, Desktop, Class, FALSE);
    if (Window == NULL)
        return NULL;

    Window->Flags |= Flags | W32K_WINDOW_UNICODE | W32K_WINDOW_NCCREATED;
    Window->ServerProc = ServerProc;
    Window->DpiContext = W32K_DPI_CONTEXT_PER_MONITOR_AWARE;
    Window->Style = WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    Window->WindowRect = *Rect;
    Window->ClientRect = *Rect;
    W32kUpdateWindowView(Window);
    return Window;
}

NTSTATUS
W32kCreateDesktopWindows(
    _Inout_ PW32K_DESKTOP Desktop)
{
    PW32K_FULL_DESKTOP FullDesktop = W32kFullDesktop(Desktop);
    RECT Screen;
    RECT MessageRect = { 0, 0, 100, 100 };

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(FullDesktop->DesktopWindow == NULL);

    W32kGetScreenRect(&Screen);
    FullDesktop->DesktopWindow = W32kCreateServerWindow(Desktop, L"#32769", W32K_WINDOW_DESKTOP,
                                                        W32kDesktopServerProc, &Screen);
    if (FullDesktop->DesktopWindow == NULL)
        return STATUS_NO_MEMORY;
    FullDesktop->DesktopWindow->Style |= WS_VISIBLE;
    W32kUpdateWindowView(FullDesktop->DesktopWindow);

    FullDesktop->MessageWindow = W32kCreateServerWindow(Desktop, L"Message", W32K_WINDOW_MESSAGE,
                                                        W32kMessageServerProc, &MessageRect);
    if (FullDesktop->MessageWindow == NULL)
        return STATUS_NO_MEMORY;

    Desktop->Info->DesktopWindow = HandleToULong(W32kWindowHandle(FullDesktop->DesktopWindow));
    Desktop->Info->MessageWindow = HandleToULong(W32kWindowHandle(FullDesktop->MessageWindow));
    return STATUS_SUCCESS;
}

VOID
W32kDestroyDesktopWindows(
    _Inout_ PW32K_DESKTOP Desktop)
{
    PW32K_FULL_DESKTOP FullDesktop = W32kFullDesktop(Desktop);

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Desktop->Info != NULL)
    {
        Desktop->Info->DesktopWindow = 0;
        Desktop->Info->MessageWindow = 0;
    }
    if (FullDesktop->MessageWindow != NULL)
    {
        W32kFreeWindowTreeSilently(FullDesktop->MessageWindow);
        FullDesktop->MessageWindow = NULL;
    }
    if (FullDesktop->DesktopWindow != NULL)
    {
        W32kFreeWindowTreeSilently(FullDesktop->DesktopWindow);
        FullDesktop->DesktopWindow = NULL;
    }
}

LRESULT
NTAPI
W32kDesktopServerProc(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN KernelLParam)
{
    switch (Message)
    {
        case WM_NCCREATE:
            return TRUE;
        case WM_ERASEBKGND:
            W32kPaintWallpaperLocked((HDC)WParam);
            return TRUE;
        case WM_CLOSE:
            return 0;
        default:
            return W32kDefWindowProc(Window, Message, WParam, LParam, FALSE, KernelLParam);
    }
}

LRESULT
NTAPI
W32kMessageServerProc(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN KernelLParam)
{
    if (Message == WM_NCCREATE)
        return TRUE;
    return W32kDefWindowProc(Window, Message, WParam, LParam, FALSE, KernelLParam);
}

static
DWORD
W32kFixExStyle(
    _In_ DWORD Style,
    _In_ DWORD ExStyle)
{
    if ((ExStyle & WS_EX_DLGMODALFRAME) || (!(ExStyle & WS_EX_STATICEDGE) && (Style & (WS_DLGFRAME | WS_THICKFRAME))))
        return ExStyle | WS_EX_WINDOWEDGE;
    return ExStyle & ~WS_EX_WINDOWEDGE;
}

/* FIXME: the rule behind these heights, measured per system DPI, is not known */
static
LONG
W32kDefaultHeightMargin(
    _In_ ULONG Dpi)
{
    static const struct { ULONG Dpi; LONG Margin; } Measured[] =
    {
        { 96, 21 }, { 144, 29 }, { 168, 34 }, { 192, 37 }, { 216, 42 }, { 240, 46 }, { 288, 54 },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Measured); Index++)
    {
        if (Measured[Index].Dpi == Dpi)
            return Measured[Index].Margin;
    }
    return W32kGetSystemMetric(SM_CYSMICON) + 5;
}

/* A control of common controls version 6 has a class of its own under the same name */
static
BOOLEAN
W32kIsClassNamed(
    _In_ PW32K_CLASS Class,
    _In_ PCWSTR ClassName)
{
    UNICODE_STRING Name;
    RTL_ATOM Atom;

    ASSERT(W32kIsUserLocked());
    ASSERT(Class->NameAtom != 0);
    RtlInitUnicodeString(&Name, ClassName);
    return NT_SUCCESS(W32kLookupClassAtom(&Name, &Atom)) && Class->NameAtom == Atom;
}

/* Another process neither reads a password nor makes its field show it */
BOOLEAN
W32kGuardsPassword(
    _In_ PW32K_WINDOW Window,
    _In_opt_ PW32K_PROCESS Caller)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    return (Window->Style & ES_PASSWORD) && Caller != NULL && Window->Thread != NULL &&
           Window->Thread->Process != Caller && Window->Class != NULL && W32kIsClassNamed(Window->Class, L"Edit");
}

/* The default place and size are chosen in the view of the calling thread */
static
VOID
W32kChooseCreateCoordinates(
    _In_ PW32K_THREAD W32Thread,
    _In_opt_ PW32K_WINDOW Owner,
    _Inout_ CREATESTRUCTW *Create,
    _Inout_ PINT ShowCommand,
    _In_ ULONG VirtualDpi)
{
    static const RECT Origin = { 0, 0, 1, 1 };
    PW32K_FULL_PROCESS FullProcess;
    RECT Monitor;
    RECT Work;
    ULONG Startup;
    LONG Step;
    BOOLEAN DefaultPlace;
    LONG Offset;

    if (Create->x == W32K_DEFAULT_COORD16)
        Create->x = W32K_DEFAULT_COORD;
    if (Create->cx == W32K_DEFAULT_COORD16)
        Create->cx = W32K_DEFAULT_COORD;

    if (Create->style & (WS_CHILD | WS_POPUP))
    {
        if (Create->x == W32K_DEFAULT_COORD)
            Create->x = Create->y = 0;
        if (Create->cx == W32K_DEFAULT_COORD)
            Create->cx = Create->cy = 0;
        return;
    }

    if (Create->x != W32K_DEFAULT_COORD && Create->cx != W32K_DEFAULT_COORD && Create->cy != W32K_DEFAULT_COORD)
        return;

    W32kGetMonitorRectsLocked(Owner != NULL ? &Owner->WindowRect : &Origin, MONITOR_DEFAULTTOPRIMARY, &Monitor, &Work);
    Step = W32kGetSystemMetric(SM_CYSIZE) + W32kGetSystemMetric(SM_CYFRAME);
    if (VirtualDpi != 0)
    {
        W32kDpiRectToLogical(&Monitor, VirtualDpi);
        W32kDpiRectToLogical(&Work, VirtualDpi);
        Step = W32kGetSystemMetricForDpi(SM_CYSIZE, W32K_DEFAULT_DPI) +
               W32kGetSystemMetricForDpi(SM_CYFRAME, W32K_DEFAULT_DPI);
    }
    FullProcess = W32kFullProcess(W32Thread->Process);
    Startup = 0;
    /* The startup position and size serve the first overlapped window that asks for the default */
    DefaultPlace = Create->x == W32K_DEFAULT_COORD;
    if (DefaultPlace)
    {
        if (Create->y != W32K_DEFAULT_COORD && Create->y != W32K_DEFAULT_COORD16)
            *ShowCommand = Create->y;
        Startup = W32kModifyStartupFlags(FullProcess, STARTF_USEPOSITION, 0);
        if (Startup & STARTF_USEPOSITION)
        {
            Create->x = FullProcess->StartupPosition.x;
            Create->y = FullProcess->StartupPosition.y;
        }
        else
        {
            Offset = W32kNextCascadeOffset(Owner != NULL ? &Owner->WindowRect : &Origin, MONITOR_DEFAULTTOPRIMARY,
                                           Step, VirtualDpi);
            Create->x = Monitor.left + Offset;
            Create->y = Monitor.top + Offset;
        }
    }
    if (Create->cx == W32K_DEFAULT_COORD)
    {
        Startup = W32kModifyStartupFlags(FullProcess, STARTF_USESIZE, 0);
        if (Startup & STARTF_USESIZE)
        {
            Create->cx = FullProcess->StartupSize.cx;
            Create->cy = FullProcess->StartupSize.cy;
        }
        else
        {
            Create->cx = (Monitor.right - Monitor.left) - (Monitor.right - Monitor.left) / 4;
            Create->cy = (Work.bottom - Work.top) - (Work.bottom - Work.top) / 4 -
                         W32kDefaultHeightMargin(W32kGetMonitorDpiLocked(NULL));
        }
    }
    else if (Create->cy == W32K_DEFAULT_COORD || Create->cy == W32K_DEFAULT_COORD16)
    {
        Create->cy = (Work.bottom - Work.top) * 3 / 4;
    }
    if (DefaultPlace)
    {
        /* The place gives way before the size does */
        if (Create->cx > Monitor.right - Create->x)
            Create->x = max(Monitor.right - Create->cx, Monitor.left);
        if (Create->cy > Monitor.bottom - Create->y)
            Create->y = max(Monitor.bottom - Create->cy, Monitor.top);
    }
}

static
VOID
W32kFixCreateCoordinates(
    _In_ PW32K_THREAD W32Thread,
    _In_ PW32K_WINDOW Parent,
    _In_opt_ PW32K_WINDOW Owner,
    _Inout_ CREATESTRUCTW *Create,
    _Inout_ PINT ShowCommand)
{
    ULONG Dpi = W32kCallerVirtualDpi();

    W32kChooseCreateCoordinates(W32Thread, Owner, Create, ShowCommand, Dpi);
    if (Dpi != 0)
        W32kDpiCreateToPhysical(Parent, Create, Dpi);
}

static
NTSTATUS
W32kClassNameForCreate(
    _In_ PW32K_CLASS Class,
    _Out_writes_(256) PWCHAR Buffer)
{
    ULONG Length = 256 * sizeof(WCHAR);
    NTSTATUS Status;

    Status = RtlQueryAtomInAtomTable(W32kUserAtomTable, Class->NameAtom, NULL, NULL, Buffer, &Length);
    if (!NT_SUCCESS(Status))
        Buffer[0] = UNICODE_NULL;
    return Status;
}

typedef struct _W32K_CREATE_CONTEXT
{
    CREATESTRUCTW Create;
    WCHAR ClassName[256];
    INT ShowCommand;
} W32K_CREATE_CONTEXT, *PW32K_CREATE_CONTEXT;

static
BOOLEAN
W32kCbtCreateAllowed(
    _Inout_ PW32K_WINDOW Window,
    _Inout_ CREATESTRUCTW *Create)
{
    ULONG Dpi = W32kWindowVirtualDpi(Window);
    W32K_POOL_LOCK BufferLock;
    CREATESTRUCTW Given;
    CREATESTRUCTW Reply;
    SIZE_T ReplySize;
    SIZE_T Packed;
    PUCHAR Buffer;
    LRESULT Result;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kIsHooked(WH_CBT))
        return TRUE;
    Given = *Create;
    if (Dpi != 0)
        W32kDpiCreateToLogical(Window->Parent, &Given, Dpi);
    Packed = W32kPackedSize(WM_CREATE, 0, (LPARAM)&Given, &ReplySize);
    ASSERT(Packed >= sizeof(*Create));
    Buffer = ExAllocatePoolZero(PagedPool, Packed, W32K_TAG_HOOK);
    if (Buffer == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    W32kPack(Buffer, Packed, WM_CREATE, 0, (LPARAM)&Given);
    W32kPushPoolLock(Buffer, W32K_TAG_HOOK, &BufferLock);
    Reply = Given;
    Result = W32kCallHooks(WH_CBT, HCBT_CREATEWND, (WPARAM)W32kWindowHandle(Window), 0, Buffer, (ULONG)Packed, &Reply,
                           sizeof(Reply));
    W32kPopAndFreePoolLock(&BufferLock);
    if (Result != 0 || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        return FALSE;
    /* A place the hook left alone keeps its exact pixels */
    if (Reply.x == Given.x && Reply.y == Given.y && Reply.cx == Given.cx && Reply.cy == Given.cy)
        return TRUE;
    if (Dpi != 0)
        W32kDpiCreateToPhysical(Window->Parent, &Reply, Dpi);
    Create->x = Reply.x;
    Create->y = Reply.y;
    Create->cx = Reply.cx;
    Create->cy = Reply.cy;
    return TRUE;
}

/* The levels from the top-level window down to this one */
static
ULONG
W32kWindowLevel(
    _In_ PW32K_WINDOW Window)
{
    ULONG Level = 0;

    ASSERT(W32kIsUserLocked());

    for (; Window != NULL && !(Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)); Window = Window->Parent)
        Level++;
    return Level;
}

static
ULONG
W32kWindowTreeHeight(
    _In_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Entry;
    ULONG Height = 0;
    ULONG Branch;

    ASSERT(W32kIsUserLocked());

    for (Entry = Window->Children.Flink; Entry != &Window->Children; Entry = Entry->Flink)
    {
        Branch = W32kWindowTreeHeight(CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink));
        Height = max(Height, Branch);
    }
    ASSERT(Height < W32K_MAX_WINDOW_LEVELS);
    return Height + 1;
}

/* A hook or a window procedure may have destroyed the parent of a window that has no place below it yet */
static
BOOLEAN
W32kCreateParentLives(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Parent)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Parent != Parent || W32kWindowAlive(Parent))
        return TRUE;
    ASSERT(IsListEmpty(&Window->SiblingLink));
    Window->Parent = W32kGetDesktopWindow(Window->Desktop);
    W32kSetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

static
BOOLEAN
W32kCreateSequence(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Parent,
    _Inout_ PW32K_CREATE_CONTEXT Context)
{
    CREATESTRUCTW *Create = &Context->Create;
    HWND Handle = W32kWindowHandle(Window);
    MINMAXINFO MinMax;
    LRESULT Result;
    ULONG StateStyle;
    UINT Flags;
    RECT Rect;
    INT Width;
    INT Height;

    ASSERT(W32kIsUserLockedExclusive());

    /* The creation hook still sees the styles as they were asked for, and a window that is not layered yet */
    Window->ExStyle &= ~WS_EX_LAYERED;
    W32kUpdateWindowView(Window);
    if (!W32kCbtCreateAllowed(Window, Create) || !W32kCreateParentLives(Window, Parent))
        return FALSE;
    Window->ExStyle |= Create->dwExStyle & WS_EX_LAYERED;
    W32kUpdateWindowView(Window);
    if ((Window->Style & (WS_CHILD | WS_POPUP)) != WS_CHILD)
    {
        Window->Style |= WS_CLIPSIBLINGS;
        if (!(Window->Style & WS_POPUP))
        {
            Window->Style |= WS_CAPTION;
            Window->ExStyle |= WS_EX_WINDOWEDGE;
        }
        W32kUpdateWindowView(Window);
    }
    Width = Create->cx;
    Height = Create->cy;

    if ((Create->style & WS_THICKFRAME) || !(Create->style & (WS_POPUP | WS_CHILD)))
    {
        MinMax = W32kGetMinMaxInfo(Window);
        if (!W32kCreateParentLives(Window, Parent) || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            return FALSE;
        Width = max(min(Width, MinMax.ptMaxTrackSize.x), MinMax.ptMinTrackSize.x);
        Height = max(min(Height, MinMax.ptMaxTrackSize.y), MinMax.ptMinTrackSize.y);
    }
    /* A new window starts at a 16-bit position on the screen and is at most 65535 pixels wide and high */
    RtlZeroMemory(&Rect, sizeof(Rect));
    Rect.right = max(min(Width, MAXUSHORT), 0);
    Rect.bottom = max(min(Height, MAXUSHORT), 0);
    W32kOffsetRect(&Rect, Create->x, Create->y);
    Parent = Window->Parent;
    W32kClientToScreenRect(Parent, &Rect);
    W32kOffsetRect(&Rect, (LONG)((ULONG)max(min(Rect.left, 32767), -32768) - (ULONG)Rect.left),
                   (LONG)((ULONG)max(min(Rect.top, 32767), -32768) - (ULONG)Rect.top));
    Window->WindowRect = Rect;
    Window->ClientRect = Rect;
    W32kInheritWindowDpi(Window);
    if (!W32kJoinChildInput(Window, Parent))
        return FALSE;
    if (Window->Owner != NULL && Window->Class->ProcIndex != W32kProcIme && !W32kJoinChildInput(Window, Window->Owner))
        return FALSE;
    W32kLinkCreatedWindow(Window, Parent);
    if (!W32kCreateWindowDce(Window))
        return FALSE;

    Result = W32kSendMessage(Window, WM_NCCREATE, 0, (LPARAM)Create, TRUE);
    if ((Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) || !Result)
        return FALSE;
    Window->Flags |= W32K_WINDOW_NCCREATED;

    if (!(Window->Parent->Flags & W32K_WINDOW_MESSAGE))
        W32kRegisterImeWindow(Window);
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return FALSE;

    Rect = Window->WindowRect;
    W32kSendMessage(Window, WM_NCCALCSIZE, FALSE, (LPARAM)&Rect, TRUE);
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return FALSE;
    Window->ClientRect = Rect;
    if ((Window->Style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
        W32kLinkWindow(Window, Window->Parent, HWND_BOTTOM);
    else
        W32kLinkCreatedWindow(Window, Window->Parent);

    Result = W32kSendMessage(Window, WM_CREATE, 0, (LPARAM)Create, TRUE);
    if ((Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) || Result == -1)
        return FALSE;
    Window->FrameParts |= W32K_FRAME_REPORTED;
    W32kNotifyWinEvent(EVENT_OBJECT_CREATE, Window, OBJID_WINDOW, 0);
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return FALSE;

    if (!(Window->Flags & W32K_WINDOW_NEED_SIZE))
    {
        Rect = Window->ClientRect;
        W32kOffsetFromParent(Window, &Rect);
        W32kSendMessage(Window, WM_SIZE, SIZE_RESTORED, MAKELONG(Rect.right - Rect.left, Rect.bottom - Rect.top), FALSE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return FALSE;
        W32kSendMessage(Window, WM_MOVE, 0, MAKELONG(Rect.left, Rect.top), FALSE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return FALSE;
    }

    StateStyle = Window->Style & (WS_MINIMIZE | WS_MAXIMIZE);
    if (StateStyle != 0)
    {
        Window->Style &= ~(WS_MINIMIZE | WS_MAXIMIZE);
        W32kUpdateWindowView(Window);
        Flags = W32kMinMaximize(Window, (StateStyle & WS_MINIMIZE) ? SW_MINIMIZE : SW_MAXIMIZE, &Rect);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return FALSE;
        Flags |= SWP_FRAMECHANGED | SWP_NOACTIVATE;
        W32kSetWindowPos(Window, NULL, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, Flags);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return FALSE;
    }

    if ((Window->Style & WS_CHILD) && !(Window->ExStyle & WS_EX_NOPARENTNOTIFY))
    {
        W32kSendMessage(Window->Parent, WM_PARENTNOTIFY, MAKEWPARAM(WM_CREATE, (WORD)Window->Id), (LPARAM)Handle, FALSE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return TRUE;
    }

    if (Create->style & WS_VISIBLE)
    {
        if (Create->style & WS_MAXIMIZE)
            Context->ShowCommand = SW_SHOW;
        else if (Create->style & WS_MINIMIZE)
            Context->ShowCommand = SW_SHOWMINIMIZED;
        W32kShowWindow(Window, Context->ShowCommand);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return TRUE;
        if ((Window->ExStyle & WS_EX_NOACTIVATE) && (Window->Parent->Flags & W32K_WINDOW_DESKTOP))
            W32kSpendForegroundRight(Window->Thread);
        /* ShowWindow does not activate a child, a new MDI child is the active one of its client */
        if (Window->ExStyle & WS_EX_MDICHILD)
        {
            W32kSendMessage(Window->Parent, WM_MDIREFRESHMENU, 0, 0, FALSE);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return TRUE;
            W32kSetWindowPos(Window, HWND_TOP, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE);
        }
    }
    return TRUE;
}

static
PW32K_WINDOW
W32kResolveCreateParent(
    _In_ PW32K_THREAD W32Thread,
    _In_ BOOLEAN Dialog,
    _Inout_ CREATESTRUCTW *Create,
    _Out_ PW32K_WINDOW *Owner)
{
    PW32K_WINDOW Parent;
    HWND ParentHandle = Create->hwndParent;

    *Owner = NULL;
    if (ParentHandle == W32K_HWND_MESSAGE)
    {
        Parent = W32kFullDesktop(W32Thread->Desktop)->MessageWindow;
        Create->hwndParent = W32kWindowHandle(Parent);
        return Parent;
    }

    if (ParentHandle == NULL)
    {
        if ((Create->style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
        {
            W32kSetLastError(ERROR_TLW_WITH_WSCHILD);
            return NULL;
        }
        /* A process laid out right to left mirrors its top-level windows, but not its dialogs */
        if (W32kFullProcess(W32Thread->Process) != NULL &&
            (W32kFullProcess(W32Thread->Process)->DefaultLayout & LAYOUT_RTL) && !Dialog)
            Create->dwExStyle |= WS_EX_LAYOUTRTL;
        return W32kGetDesktopWindow(W32Thread->Desktop);
    }

    Parent = W32kValidateWindow(ParentHandle);
    if (Parent == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if ((Create->style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
    {
        if (Parent->NcDestroySent || Parent->GoneParent != NULL || W32kWindowLevel(Parent) >= W32K_MAX_WINDOW_LEVELS)
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
        }
        if ((Parent->ExStyle & WS_EX_LAYOUTRTL) && !(Parent->ExStyle & WS_EX_NOINHERITLAYOUT))
            Create->dwExStyle |= WS_EX_LAYOUTRTL;
        return Parent;
    }

    *Owner = Parent;
    while (((*Owner)->Style & (WS_CHILD | WS_POPUP)) == WS_CHILD && (*Owner)->Parent != NULL)
        *Owner = (*Owner)->Parent;
    if ((*Owner)->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
        *Owner = NULL;
    return W32kGetDesktopWindow(W32Thread->Desktop);
}

static
HWND
W32kCreateWindowLocked(
    _In_ PW32K_THREAD W32Thread,
    _In_ PUNICODE_STRING ClassName,
    _In_opt_ HINSTANCE ClassInstance,
    _In_opt_ LPCWSTR ClientClass,
    _In_ BOOLEAN Ansi,
    _Inout_ PW32K_CREATE_CONTEXT Context)
{
    W32K_THREAD_LOCK ParentLock;
    W32K_THREAD_LOCK WindowLock;
    CREATESTRUCTW *Create = &Context->Create;
    PW32K_WINDOW Parent;
    PW32K_WINDOW Owner;
    PW32K_WINDOW Window;
    PW32K_CLASS Class = NULL;
    HWND Handle;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    Status = W32kEnsureThreadState(W32Thread);
    if (NT_SUCCESS(Status))
        Status = W32kEnsureBuiltinClasses(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    W32kPrepareFirstWindow(W32Thread);
    if (W32Thread->Desktop == NULL || W32kFullDesktop(W32Thread->Desktop) == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    Class = W32kFindClassByName(W32Thread->Process, ClassName, (ULONG_PTR)ClassInstance);
    if (Class == NULL || (Class->Flags & W32K_CLASS_SERVER_PROC))
    {
        W32kSetLastError(ERROR_CANNOT_FIND_WND_CLASS);
        return NULL;
    }

    Parent = W32kResolveCreateParent(W32Thread, Class->ProcIndex == W32kProcDialog, Create, &Owner);
    if (Parent == NULL)
        return NULL;
    if ((Create->style & (WS_CHILD | WS_POPUP)) != WS_CHILD && Create->hMenu != NULL &&
        !W32kIsValidMenu(Create->hMenu))
    {
        W32kSetLastError(ERROR_INVALID_MENU_HANDLE);
        return NULL;
    }

    W32kFixCreateCoordinates(W32Thread, Parent, Owner, Create, &Context->ShowCommand);
    Create->dwExStyle = W32kFixExStyle(Create->style, Create->dwExStyle);

    Window = W32kAllocateWindow(W32Thread, W32Thread->Desktop, Class, Ansi);
    if (Window == NULL)
        return NULL;
    Handle = W32kWindowHandle(Window);
    W32kThreadLock(Parent, &ParentLock);
    W32kThreadLock(Window, &WindowLock);

    Window->Parent = Parent;
    W32kSetWindowOwner(Window, Owner);
    W32kInheritCloak(Window);
    if ((Parent->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) || Parent->DpiHosting == DPI_HOSTING_BEHAVIOR_MIXED)
        Window->DpiContext = W32kThreadDpiContext(W32Thread);
    else
        Window->DpiContext = W32kWindowDpiContext(Parent);
    Window->DpiHosting = W32kThreadDpiHosting();
    Window->UiState = (Create->style & (WS_CHILD | WS_POPUP)) == WS_CHILD ? Parent->UiState : 0;
    Window->Style = Create->style & ~WS_VISIBLE;
    Window->ExStyle = Create->dwExStyle;
    Window->Instance = (ULONG_PTR)Create->hInstance;
    Window->MinPosition.x = Window->MinPosition.y = -1;
    Window->MaxPosition.x = Window->MaxPosition.y = -1;
    Window->NormalRect.left = Create->x;
    Window->NormalRect.top = Create->y;
    Window->NormalRect.right = (LONG)((ULONG)Create->x + (ULONG)Create->cx);
    Window->NormalRect.bottom = (LONG)((ULONG)Create->y + (ULONG)Create->cy);
    if (!(Window->Style & (WS_CHILD | WS_POPUP)))
        Window->Flags |= W32K_WINDOW_NEED_SIZE;
    if ((Window->Style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
        Window->Id = (ULONG_PTR)Create->hMenu;
    else if (Create->hMenu != NULL)
        W32kAttachCreateMenu(Window, Create->hMenu);
    Window->InputContext = !W32kIsClassNamed(Class, L"Button") ? W32kDefaultInputContext(W32Thread) : NULL;

    if (ClientClass != NULL && IS_INTRESOURCE(ClientClass))
    {
        Create->lpszClass = ClientClass;
    }
    else
    {
        W32kClassNameForCreate(Class, Context->ClassName);
        Create->lpszClass = Context->ClassName;
    }

    W32kUpdateWindowView(Window);
    if (!W32kCreateSequence(Window, Parent, Context))
    {
        if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            W32kDestroyWindow(Window);
        Handle = NULL;
    }
    else if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
    {
        Handle = NULL;
    }

    W32kThreadUnlock(&WindowLock);
    W32kThreadUnlock(&ParentLock);
    return Handle;
}

HWND
NTAPI
NtUserCreateWindowEx(
    _In_ DWORD ExStyle,
    _In_ PUNICODE_STRING UserClassName,
    _In_opt_ PUNICODE_STRING UserVersion,
    _In_opt_ PUNICODE_STRING UserWindowName,
    _In_ DWORD Style,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_opt_ HWND ParentHandle,
    _In_opt_ HMENU Menu,
    _In_opt_ HINSTANCE ClassInstance,
    _In_opt_ PVOID Parameters,
    _In_ DWORD Flags,
    _In_opt_ HINSTANCE Instance,
    _In_opt_ LPCWSTR ClientClass,
    _In_ BOOL Ansi)
{
    PW32K_CREATE_CONTEXT Context;
    UNICODE_STRING ClassName;
    UNICODE_STRING WindowName;
    PW32K_THREAD W32Thread;
    HWND Handle;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(UserClassName);
    UNREFERENCED_PARAMETER(Flags);

    /* The version name picks the class; the class itself knows the name its windows report */
    if (UserVersion == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    Context = ExAllocatePoolZero(PagedPool, sizeof(*Context), W32K_TAG_TEXT);
    if (Context == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    Status = W32kCopyUnicodeStringFromUser(&ClassName, UserVersion, TRUE);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Context, W32K_TAG_TEXT);
        W32kSetLastNtError(Status);
        return NULL;
    }
    Status = W32kCopyUnicodeStringFromUser(&WindowName, UserWindowName, FALSE);
    if (!NT_SUCCESS(Status))
    {
        W32kFreeCapturedString(&ClassName);
        ExFreePoolWithTag(Context, W32K_TAG_TEXT);
        W32kSetLastNtError(Status);
        return NULL;
    }

    Context->ShowCommand = SW_SHOW;
    Context->Create.lpCreateParams = Parameters;
    Context->Create.hInstance = Instance != NULL ? Instance : ClassInstance;
    Context->Create.hMenu = Menu;
    Context->Create.hwndParent = ParentHandle;
    Context->Create.style = Style;
    Context->Create.dwExStyle = ExStyle;
    Context->Create.lpszName = WindowName.Buffer;
    Context->Create.x = X;
    Context->Create.y = Y;
    Context->Create.cx = Width;
    Context->Create.cy = Height;

    W32kEnterUserExclusive();
    W32kLoadUserApiHook(W32Thread);
    Handle = W32kCreateWindowLocked(W32Thread, &ClassName, ClassInstance, ClientClass, Ansi != FALSE, Context);
    W32kLeaveUser();

    W32kFreeCapturedString(&WindowName);
    W32kFreeCapturedString(&ClassName);
    ExFreePoolWithTag(Context, W32K_TAG_TEXT);
    return Handle;
}

/* A window of a built-in class the kernel creates for itself, such as the popup window of a menu */
HWND
W32kCreateSystemClassWindow(
    _In_ RTL_ATOM Atom,
    _In_ DWORD ExStyle,
    _In_ DWORD Style,
    _In_opt_ HWND Parent,
    _In_opt_ HINSTANCE Instance,
    _In_opt_ PVOID Parameters)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_CREATE_CONTEXT Context;
    UNICODE_STRING ClassName;
    HWND Handle;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Atom != 0);

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    Context = ExAllocatePoolZero(PagedPool, sizeof(*Context), W32K_TAG_TEXT);
    if (Context == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    ClassName.Buffer = (PWSTR)(ULONG_PTR)Atom;
    ClassName.Length = 0;
    ClassName.MaximumLength = 0;
    Context->ShowCommand = SW_SHOW;
    Context->Create.lpCreateParams = Parameters;
    Context->Create.hInstance = Instance;
    Context->Create.hwndParent = Parent;
    Context->Create.style = Style;
    Context->Create.dwExStyle = ExStyle;
    Handle = W32kCreateWindowLocked(W32Thread, &ClassName, NULL, (LPCWSTR)(ULONG_PTR)Atom, FALSE, Context);
    ExFreePoolWithTag(Context, W32K_TAG_TEXT);
    return Handle;
}

/* A window of a built-in class named by its class name, with a title, for the thread's own use, such as its default IME window */
HWND
W32kCreateNamedClassWindow(
    _In_ PUNICODE_STRING ClassName,
    _In_opt_ PCWSTR WindowName,
    _In_ DWORD Style,
    _In_ INT Width,
    _In_ INT Height)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_CREATE_CONTEXT Context;
    HWND Handle;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    Context = ExAllocatePoolZero(PagedPool, sizeof(*Context), W32K_TAG_TEXT);
    if (Context == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Context->ShowCommand = SW_SHOW;
    Context->Create.style = Style;
    Context->Create.lpszName = WindowName;
    Context->Create.cx = Width;
    Context->Create.cy = Height;
    Handle = W32kCreateWindowLocked(W32Thread, ClassName, NULL, NULL, FALSE, Context);
    ExFreePoolWithTag(Context, W32K_TAG_TEXT);
    return Handle;
}

/* A CBT hook may keep a window its thread destroys */
BOOLEAN
W32kDestroyWindowUnlessHooked(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    BOOLEAN Destroyed = FALSE;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Thread == W32kGetCurrentThread());

    W32kThreadLock(Window, &Lock);
    if (!(Window->Flags & W32K_WINDOW_NCCREATED) || (Window->Flags & W32K_WINDOW_DESTROYING) || !W32kIsHooked(WH_CBT) ||
        W32kCallHooks(WH_CBT, HCBT_DESTROYWND, (WPARAM)W32kWindowHandle(Window), 0, NULL, 0, NULL, 0) == 0)
        Destroyed = W32kDestroyWindow(Window);
    W32kThreadUnlock(&Lock);
    return Destroyed;
}

BOOL
NTAPI
NtUserDestroyWindow(
    _In_ HWND Handle)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    BOOLEAN Destroyed;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Window->Thread != W32kGetCurrentThread())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kThreadLock(Window, &WindowLock);
    W32kEndMenuIfActive(Handle);
    Destroyed = W32kDestroyWindowUnlessHooked(Window);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return Destroyed;
}

static
ULONG_PTR
W32kSetWindowLongLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Offset,
    _In_ ULONG_PTR Value,
    _In_ ULONG Size,
    _In_ BOOLEAN Ansi)
{
    STYLESTRUCT StyleChange;
    ULONG_PTR Previous = 0;
    PW32K_WINDOW Owner;
    PW32K_WINDOW Current;
    BOOLEAN AnsiProc;
    LONG Extra = Window->WindowExtra;

    ASSERT(W32kIsUserLockedExclusive());

    if (Offset >= 0)
    {
        if ((ULONG)Offset > (ULONG)Extra || Extra - Offset < (LONG)Size)
        {
            W32kSetLastError(ERROR_INVALID_INDEX);
            return 0;
        }
        /* A menu window says no until it is created, and that it has no such bytes from then on */
        if (W32kIsPopupMenuWindow(Window) && !(Window->Flags & W32K_WINDOW_NCCREATED))
        {
            W32kSetLastError(ERROR_ACCESS_DENIED);
            return 0;
        }
        if (Offset < W32kControlExtraBytes(Window->Fnid))
        {
            /* The state of a button can be read and set as a word */
            if (Window->Fnid != (W32K_FNID_BUILTIN | W32kProcButton) || Offset != 0 || Size != sizeof(WORD))
            {
                W32kSetLastError(ERROR_INVALID_INDEX);
                return 0;
            }
            Previous = (WORD)Window->View->ControlData[0];
            Window->View->ControlData[0] = (WORD)Value;
            return Previous;
        }
        RtlCopyMemory(&Previous, (PUCHAR)(Window->View + 1) + Offset, Size);
        RtlCopyMemory((PUCHAR)(Window->View + 1) + Offset, &Value, Size);
        return Previous;
    }

    if (W32K_IS_CONTROL_DATA_OFFSET(Offset))
    {
        if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
        {
            W32kSetLastError(ERROR_ACCESS_DENIED);
            return 0;
        }
        ASSERT(Window->View != NULL);
        ASSERT((ULONG)(Offset - W32K_GWLP_CONTROL_DATA) < RTL_NUMBER_OF(Window->View->ControlData));
        Previous = (ULONG_PTR)Window->View->ControlData[Offset - W32K_GWLP_CONTROL_DATA];
        Window->View->ControlData[Offset - W32K_GWLP_CONTROL_DATA] = Value;
        return Previous;
    }

    /* A 64-bit program cannot set a pointer through 32 bits */
    if (Size < sizeof(PVOID) && (Offset == GWLP_WNDPROC || Offset == GWLP_HINSTANCE || Offset == GWLP_HWNDPARENT) &&
        PsGetCurrentProcessWow64Process() == NULL)
    {
        W32kSetLastError(ERROR_INVALID_INDEX);
        return 0;
    }

    switch (Offset)
    {
        case GWL_STYLE:
        case GWL_EXSTYLE:
            if (Offset == GWL_STYLE && !(Value & ES_PASSWORD) && W32kGuardsPassword(Window, W32kGetCurrentProcess()))
            {
                W32kSetLastError(ERROR_ACCESS_DENIED);
                return 0;
            }
            if (Offset == GWL_EXSTYLE && (((ULONG)Value ^ Window->ExStyle) & WS_EX_NOREDIRECTIONBITMAP))
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return 0;
            }
            StyleChange.styleOld = (Offset == GWL_STYLE) ? Window->Style : Window->ExStyle;
            StyleChange.styleNew = (ULONG)Value;
            W32kSendMessage(Window, WM_STYLECHANGING, (WPARAM)Offset, (LPARAM)&StyleChange, TRUE);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return 0;
            if (Offset == GWL_STYLE)
            {
                /* Siblings always clip a top-level window, and an icon opens only through ShowWindow */
                if (Window->Parent != NULL && (Window->Parent->Flags & W32K_WINDOW_DESKTOP))
                    StyleChange.styleNew |= WS_CLIPSIBLINGS;
                StyleChange.styleNew |= Window->Style & WS_MINIMIZE;
                Window->Style = StyleChange.styleNew;
                Window->ExStyle = W32kFixExStyle(Window->Style, Window->ExStyle);
            }
            else
            {
                /* WS_EX_TOPMOST is changed only through SetWindowPos, and WS_EX_NOREDIRECTIONBITMAP stays as created */
                StyleChange.styleNew = (StyleChange.styleNew & ~(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP)) |
                                       (Window->ExStyle & (WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP));
                /* A window on the screen keeps its picture when it becomes layered */
                if (!(Window->ExStyle & WS_EX_LAYERED))
                    Window->LayeredKeepsPicture = (Window->Style & WS_VISIBLE) && Window->Redirection != NULL;
                Window->ExStyle = W32kFixExStyle(Window->Style, StyleChange.styleNew);
                /* Clearing WS_EX_LAYERED drops the layered attributes */
                if (!(Window->ExStyle & WS_EX_LAYERED))
                {
                    Window->Flags &= ~(W32K_WINDOW_LAYERED_INFO | W32K_WINDOW_LAYERED_DRAWN);
                    Window->LayeredFlags = 0;
                    Window->LayeredPixelAlpha = FALSE;
                    Window->LayeredKeepsPicture = FALSE;
                }
                (VOID)W32kUpdateLayer(Window);
                W32kCompositionWindowChanged(Window);
            }
            W32kUpdateWindowView(Window);
            W32kInvalidateDces();
            W32kSendMessage(Window, WM_STYLECHANGED, (WPARAM)Offset, (LPARAM)&StyleChange, TRUE);
            return StyleChange.styleOld;

        case GWLP_WNDPROC:
            if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
            {
                W32kSetLastError(ERROR_ACCESS_DENIED);
                return 0;
            }
            Previous = W32kWindowProcFor(Window, Ansi);
            /* Without a procedure the window keeps its own and only takes on the character set of the caller */
            AnsiProc = Ansi;
            if (Value != 0)
            {
                W32kTakeClientProc(W32kFullProcess(Window->Thread->Process), Value, Ansi, &Window->ProcIndex,
                                   &Window->WindowProc, &AnsiProc);
                Window->Flags &= ~W32K_WINDOW_SERVER_PROC;
                Window->ServerProc = NULL;
            }
            if (AnsiProc)
                Window->Flags &= ~W32K_WINDOW_UNICODE;
            else
                Window->Flags |= W32K_WINDOW_UNICODE;
            break;

        case GWLP_HINSTANCE:
            Previous = Window->Instance;
            Window->Instance = Value;
            break;

        case GWLP_ID:
            Previous = Window->Id;
            Window->Id = Value;
            break;

        case GWLP_USERDATA:
            Previous = Window->UserData;
            Window->UserData = Size == sizeof(WORD) ? (ULONG)MAKELONG(Value, HIWORD(Previous)) : Value;
            break;

        case GWLP_HWNDPARENT:
            /* Under a parent other than the desktop GWLP_HWNDPARENT changes the parent, under the desktop the owner */
            if (Window->Parent != NULL && !(Window->Parent->Flags & W32K_WINDOW_DESKTOP))
                return (ULONG_PTR)W32kSetParentLocked(Window, (HWND)Value);
            Owner = (Value != 0) ? W32kValidateWindow((HWND)Value) : NULL;
            if (Value != 0 && Owner == NULL)
            {
                W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
                return 0;
            }
            /* An owner chain never leads back to the window */
            for (Current = Owner; Current != NULL; Current = Current->Owner)
            {
                if (Current == Window)
                {
                    W32kSetLastError(ERROR_INVALID_PARAMETER);
                    return 0;
                }
            }
            Previous = (ULONG_PTR)(Window->Owner != NULL ? W32kWindowHandle(Window->Owner) : Window->GoneOwner);
            if (Owner != Window->Owner)
            {
                W32kLeaveChildInput(Window, Window->Owner);
                W32kSetWindowOwner(Window, Owner);
                /* FIXME: a join that fails for want of memory leaves the window on its own input */
                if (Owner != NULL && Window->Class->ProcIndex != W32kProcIme)
                    W32kJoinChildInput(Window, Owner);
            }
            Window->GoneOwner = NULL;
            W32kInheritCloak(Window);
            break;

        default:
            W32kSetLastError(ERROR_INVALID_INDEX);
            return 0;
    }

    W32kUpdateWindowView(Window);
    return Previous;
}

static
ULONG_PTR
W32kSetWindowLongService(
    _In_ HWND Handle,
    _In_ INT Offset,
    _In_ ULONG_PTR Value,
    _In_ ULONG Size,
    _In_ BOOL Ansi)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    ULONG_PTR Previous;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL || (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
    {
        W32kLeaveUser();
        if (Window != NULL)
            W32kSetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    /* FIXME: a window of another process is changed directly, without the messages its own thread would send */
    W32kThreadLock(Window, &WindowLock);
    Previous = W32kSetWindowLongLocked(Window, Offset, Value, Size, Ansi != FALSE);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return Previous;
}

LONG
NTAPI
NtUserSetWindowLong(
    _In_ HWND Handle,
    _In_ INT Offset,
    _In_ LONG Value,
    _In_ BOOL Ansi)
{
    return (LONG)W32kSetWindowLongService(Handle, Offset, (ULONG_PTR)(LONG_PTR)Value, sizeof(LONG), Ansi);
}

LONG_PTR
NTAPI
NtUserSetWindowLongPtr(
    _In_ HWND Handle,
    _In_ INT Offset,
    _In_ LONG_PTR Value,
    _In_ BOOL Ansi)
{
    return (LONG_PTR)W32kSetWindowLongService(Handle, Offset, (ULONG_PTR)Value, sizeof(LONG_PTR), Ansi);
}

WORD
NTAPI
NtUserSetWindowWord(
    _In_ HWND Handle,
    _In_ INT Offset,
    _In_ WORD Value)
{
    if (Offset < 0 && Offset != GWLP_USERDATA)
    {
        W32kSetLastError(ERROR_INVALID_INDEX);
        return 0;
    }
    return (WORD)W32kSetWindowLongService(Handle, Offset, Value, sizeof(WORD), FALSE);
}

INT
NTAPI
NtUserInternalGetWindowText(
    _In_ HWND Handle,
    _Out_writes_opt_(Count) PWSTR UserText,
    _In_ INT Count)
{
    PW32K_WINDOW Window;
    ULONG Length;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Count < 0 || (Count != 0 && UserText == NULL))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }

    Length = Window->Text.Length / sizeof(WCHAR);
    if (Count == 0)
    {
        W32kLeaveUser();
        return 0;
    }
    if (Length > (ULONG)Count - 1)
        Length = (ULONG)Count - 1;

    _SEH2_TRY
    {
        ProbeForWrite(UserText, (Length + 1) * sizeof(WCHAR), sizeof(WCHAR));
        if (Length != 0)
            RtlCopyMemory(UserText, Window->Text.Buffer, Length * sizeof(WCHAR));
        UserText[Length] = UNICODE_NULL;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    W32kLeaveUser();

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    return (INT)Length;
}

/* The window GetParent names: the owner of a popup, the parent of a child, nothing for an overlapped window */
static
PW32K_WINDOW
W32kStyleParent(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());

    if (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
        return NULL;
    if (Window->Style & WS_POPUP)
        return Window->Owner;
    return (Window->Style & WS_CHILD) ? Window->Parent : NULL;
}

HWND
NTAPI
NtUserGetAncestor(
    _In_ HWND Handle,
    _In_ UINT Flags)
{
    PW32K_WINDOW Window;
    PW32K_WINDOW Result = NULL;
    PW32K_WINDOW Desktop;
    PW32K_WINDOW Next;
    HWND Answer;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }

    Desktop = W32kGetDesktopWindow(Window->Desktop);
    switch (Flags)
    {
        case GA_PARENT:
            Result = Window->Parent;
            if (Result == NULL && Window->GoneParent != NULL)
            {
                Answer = Window->GoneParent;
                W32kLeaveUser();
                return Answer;
            }
            break;
        case GA_ROOT:
            Result = Window;
            while (Result->Parent != NULL && Result->Parent != Desktop && !(Result->Parent->Flags & W32K_WINDOW_MESSAGE))
                Result = Result->Parent;
            if (Result->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
                Result = NULL;
            break;
        case GA_ROOTOWNER:
            Result = Window;
            while ((Next = W32kStyleParent(Result)) != NULL)
                Result = Next;
            if ((Result->Style & WS_POPUP) && Result->GoneOwner != NULL)
            {
                Answer = Result->GoneOwner;
                W32kLeaveUser();
                return Answer;
            }
            if (Result == Window && (Result->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
                Result = NULL;
            break;
        default:
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
    }

    Answer = W32kWindowHandle(Result);
    W32kLeaveUser();
    return Answer;
}

static
BOOLEAN
W32kWindowMatches(
    _In_ PW32K_WINDOW Window,
    _In_ RTL_ATOM Atom,
    _In_opt_ PCUNICODE_STRING Title)
{
    if (Atom != 0 && Window->Class->NameAtom != Atom)
        return FALSE;
    if (Title == NULL)
        return TRUE;
    if (Title->Length == 0)
        return Window->Text.Length == 0;
    return RtlEqualUnicodeString(&Window->Text, Title, TRUE);
}

static
HWND
W32kFindWindowLocked(
    _In_ PW32K_THREAD W32Thread,
    _In_opt_ HWND ParentHandle,
    _In_opt_ HWND ChildAfter,
    _In_ PUNICODE_STRING ClassName,
    _In_opt_ PCUNICODE_STRING Title)
{
    PW32K_WINDOW Parent;
    PW32K_WINDOW Other = NULL;
    PW32K_WINDOW After = NULL;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    RTL_ATOM Atom = 0;

    ASSERT(W32kIsUserLocked());

    if (W32Thread->Desktop == NULL || W32kFullDesktop(W32Thread->Desktop) == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    if (ClassName->Buffer != NULL && (IS_INTRESOURCE(ClassName->Buffer) || ClassName->Length != 0) &&
        !NT_SUCCESS(W32kLookupClassAtom(ClassName, &Atom)))
    {
        return NULL;
    }

    if (ParentHandle == W32K_HWND_MESSAGE)
        Parent = W32kFullDesktop(W32Thread->Desktop)->MessageWindow;
    else if (ParentHandle == NULL)
        Parent = W32kGetDesktopWindow(W32Thread->Desktop);
    else
        Parent = W32kValidateWindow(ParentHandle);
    if (Parent == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    /* Without a parent the message-only windows come after the top-level ones */
    if (ParentHandle == NULL)
        Other = W32kFullDesktop(W32Thread->Desktop)->MessageWindow;

    if (ChildAfter != NULL)
    {
        After = W32kValidateWindow(ChildAfter);
        if (After != NULL && Other != NULL && After->Parent == Other)
        {
            Parent = Other;
            Other = NULL;
        }
        if (After == NULL || After->Parent != Parent)
        {
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return NULL;
        }
    }

    Entry = (After != NULL) ? After->SiblingLink.Flink : Parent->Children.Flink;
    for (;;)
    {
        for (; Entry != &Parent->Children; Entry = Entry->Flink)
        {
            Window = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
            if (W32kWindowMatches(Window, Atom, Title))
                return W32kWindowHandle(Window);
        }
        if (Other == NULL)
            return NULL;
        Parent = Other;
        Other = NULL;
        Entry = Parent->Children.Flink;
    }
}

HWND
NTAPI
NtUserFindWindowEx(
    _In_opt_ HWND ParentHandle,
    _In_opt_ HWND ChildAfter,
    _In_opt_ PUNICODE_STRING UserClass,
    _In_opt_ PUNICODE_STRING UserTitle,
    _In_ DWORD Unknown)
{
    UNICODE_STRING ClassName;
    UNICODE_STRING Title;
    PW32K_THREAD W32Thread;
    HWND Found;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Unknown);

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    RtlZeroMemory(&Title, sizeof(Title));
    Status = W32kCopyUnicodeStringFromUser(&ClassName, UserClass, TRUE);
    if (NT_SUCCESS(Status) && UserTitle != NULL)
        Status = W32kCopyUnicodeStringFromUser(&Title, UserTitle, FALSE);
    if (!NT_SUCCESS(Status))
    {
        W32kFreeCapturedString(&ClassName);
        W32kSetLastNtError(Status);
        return NULL;
    }

    W32kEnterUserShared();
    Found = W32kFindWindowLocked(W32Thread, ParentHandle, ChildAfter, &ClassName,
                                 (UserTitle != NULL && Title.Buffer != NULL) ? &Title : NULL);
    W32kLeaveUser();

    W32kFreeCapturedString(&Title);
    W32kFreeCapturedString(&ClassName);
    return Found;
}

static
PW32K_PROPERTY
W32kFindProperty(
    _In_ PW32K_WINDOW Window,
    _In_ RTL_ATOM Atom)
{
    PW32K_PROPERTY Property;
    PLIST_ENTRY Entry;

    for (Entry = Window->Properties.Flink; Entry != &Window->Properties; Entry = Entry->Flink)
    {
        Property = CONTAINING_RECORD(Entry, W32K_PROPERTY, Link);
        if (Property->Atom == Atom)
            return Property;
    }
    return NULL;
}

#define W32K_PROPERTY_NAME_CHARS 256

static
PRTL_ATOM_TABLE
W32kPropertyAtomTable(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());

    if (Window->Desktop == NULL || Window->Desktop->WindowStation == NULL)
        return NULL;
    return W32kWindowStationAtomTable(Window->Desktop->WindowStation);
}

/* A property named by a string takes the global atom of that string in the window's window station */
static
NTSTATUS
W32kPropertyAtom(
    _In_ PW32K_WINDOW Window,
    _In_ PCWSTR Name,
    _In_ BOOLEAN Add,
    _Inout_ PRTL_ATOM Atom)
{
    PRTL_ATOM_TABLE Table;

    ASSERT(W32kIsUserLocked());

    if (*Atom != 0)
        return STATUS_SUCCESS;
    ASSERT(Name[0] != UNICODE_NULL);
    Table = W32kPropertyAtomTable(Window);
    if (Table == NULL)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Add)
        return RtlAddAtomToAtomTable(Table, (PWSTR)Name, Atom);
    return RtlLookupAtomInAtomTable(Table, (PWSTR)Name, Atom);
}

static
BOOLEAN
W32kIsPrivatePropertyAtom(
    _In_ PW32K_WINDOW Window,
    _In_ RTL_ATOM Atom)
{
    static const WCHAR Prefix[] = DWM_PROP_PREFIX;
    WCHAR Name[W32K_PROPERTY_NAME_CHARS];
    PRTL_ATOM_TABLE Table;
    ULONG Length = sizeof(Name);
    ULONG Index;

    ASSERT(W32kIsUserLocked());

    Table = W32kPropertyAtomTable(Window);
    if (Table == NULL || !NT_SUCCESS(RtlQueryAtomInAtomTable(Table, Atom, NULL, NULL, Name, &Length)))
        return FALSE;
    ASSERT(Length <= sizeof(Name));
    if (Length < sizeof(Prefix) - sizeof(WCHAR))
        return FALSE;
    for (Index = 0; Index < ARRAYSIZE(Prefix) - 1; Index++)
    {
        if (RtlUpcaseUnicodeChar(Name[Index]) != RtlUpcaseUnicodeChar(Prefix[Index]))
            return FALSE;
    }
    return TRUE;
}

static
VOID
W32kPropertyChanged(
    _In_ PW32K_WINDOW Window,
    _In_ const W32K_PROPERTY *Property)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (!Property->Private || (Window->Redirection == NULL && !(Window->Flags & W32K_WINDOW_DESKTOP)))
        return;
    if (Window->Flags & W32K_WINDOW_DESKTOP)
        W32kCompositionDesktopChanged();
    else
        W32kCompositionWindowChanged(Window);
}

HANDLE
W32kGetPropertyByName(
    _In_ PW32K_WINDOW Window,
    _In_ PCWSTR Name)
{
    PW32K_PROPERTY Property;
    RTL_ATOM Atom = 0;

    ASSERT(W32kIsUserLocked());

    if (!NT_SUCCESS(W32kPropertyAtom(Window, Name, FALSE, &Atom)))
        return NULL;
    Property = W32kFindProperty(Window, Atom);
    return Property != NULL ? Property->Data : NULL;
}

/* Name is a string or NULL for the atom the caller resolved */
static
NTSTATUS
W32kSetPropertyLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ PCWSTR Name,
    _In_ RTL_ATOM Atom,
    _In_opt_ HANDLE Data)
{
    BOOLEAN Owned = (Atom == 0);
    PW32K_PROPERTY Property;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Atom != 0 || Name != NULL);

    Status = W32kPropertyAtom(Window, Name, TRUE, &Atom);
    if (!NT_SUCCESS(Status))
        return Status;
    Property = W32kFindProperty(Window, Atom);
    if (Property != NULL)
    {
        Property->Data = Data;
        if (Owned)
            RtlDeleteAtomFromAtomTable(W32kPropertyAtomTable(Window), Atom);
        W32kPropertyChanged(Window, Property);
        return STATUS_SUCCESS;
    }
    Property = ExAllocatePoolWithTag(PagedPool, sizeof(*Property), W32K_TAG_TEXT);
    if (Property == NULL)
    {
        if (Owned)
            RtlDeleteAtomFromAtomTable(W32kPropertyAtomTable(Window), Atom);
        return STATUS_NO_MEMORY;
    }
    Property->Atom = Atom;
    Property->AtomOwned = Owned;
    Property->Private = W32kIsPrivatePropertyAtom(Window, Atom);
    Property->Data = Data;
    InsertTailList(&Window->Properties, &Property->Link);
    W32kPropertyChanged(Window, Property);
    return STATUS_SUCCESS;
}

BOOLEAN
W32kSetPropertyByName(
    _Inout_ PW32K_WINDOW Window,
    _In_ PCWSTR Name,
    _In_opt_ HANDLE Data)
{
    return NT_SUCCESS(W32kSetPropertyLocked(Window, Name, 0, Data));
}

static
NTSTATUS
W32kCapturePropertyName(
    _In_ PCWSTR UserString,
    _Out_writes_(W32K_PROPERTY_NAME_CHARS) PWCHAR Buffer,
    _Out_ PRTL_ATOM Atom)
{
    SIZE_T Length = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    *Atom = 0;
    Buffer[0] = UNICODE_NULL;
    if (IS_INTRESOURCE(UserString))
    {
        *Atom = (RTL_ATOM)(ULONG_PTR)UserString;
        return *Atom != 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    }

    _SEH2_TRY
    {
        while (Length < W32K_PROPERTY_NAME_CHARS - 1)
        {
            ProbeForRead(UserString + Length, sizeof(WCHAR), sizeof(WCHAR));
            Buffer[Length] = UserString[Length];
            if (Buffer[Length] == UNICODE_NULL)
                break;
            Length++;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    Buffer[Length] = UNICODE_NULL;
    if (Length == 0)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

#define W32K_HWND_LIST_MAX 0x10000UL

typedef struct _W32K_HWND_LIST
{
    HWND *Handles;
    ULONG Capacity;
    ULONG Count;
    PW32K_THREAD Thread;
} W32K_HWND_LIST, *PW32K_HWND_LIST;

static
VOID
W32kAppendHwnd(
    _Inout_ PW32K_HWND_LIST List,
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(List->Count < W32K_HWND_LIST_MAX);

    if (List->Thread != NULL && Window->Thread != List->Thread)
        return;
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return;
    if (List->Count < List->Capacity)
        List->Handles[List->Count] = W32kWindowHandle(Window);
    List->Count++;
}

static
PW32K_WINDOW
W32kFirstChildWindow(
    _In_ PW32K_WINDOW Window)
{
    if (IsListEmpty(&Window->Children))
        return NULL;
    return CONTAINING_RECORD(Window->Children.Flink, W32K_WINDOW, SiblingLink);
}

static
PW32K_WINDOW
W32kNextSiblingWindow(
    _In_ PW32K_WINDOW Window)
{
    if (Window->Parent == NULL || Window->SiblingLink.Flink == &Window->Parent->Children)
        return NULL;
    return CONTAINING_RECORD(Window->SiblingLink.Flink, W32K_WINDOW, SiblingLink);
}

static
VOID
W32kListDescendants(
    _Inout_ PW32K_HWND_LIST List,
    _In_ PW32K_WINDOW Root)
{
    PW32K_WINDOW Window = W32kFirstChildWindow(Root);
    PW32K_WINDOW Next;

    while (Window != NULL)
    {
        ASSERT(Window != Root);
        W32kAppendHwnd(List, Window);
        Next = W32kFirstChildWindow(Window);
        while (Next == NULL && Window != Root)
        {
            Next = W32kNextSiblingWindow(Window);
            if (Next == NULL)
            {
                Window = Window->Parent;
                ASSERT(Window != NULL);
            }
        }
        Window = Next;
    }
}

static
VOID
W32kListSiblings(
    _Inout_ PW32K_HWND_LIST List,
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW First = Window;

    /* The IME windows come after all others, wherever they are in the Z order */
    for (; Window != NULL; Window = W32kNextSiblingWindow(Window))
    {
        if (!W32kIsImeLikeWindow(Window))
            W32kAppendHwnd(List, Window);
    }
    for (Window = First; Window != NULL; Window = W32kNextSiblingWindow(Window))
    {
        if (W32kIsImeLikeWindow(Window))
            W32kAppendHwnd(List, Window);
    }
}

static
NTSTATUS
W32kBuildHwndListLocked(
    _Inout_ PW32K_HWND_LIST List,
    _In_opt_ PW32K_DESKTOP Desktop,
    _In_opt_ HWND Handle,
    _In_ BOOL Children)
{
    PW32K_FULL_DESKTOP FullDesktop;
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    if (Handle != NULL && W32kValidateWindow(Handle) == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return STATUS_INVALID_HANDLE;
    }
    if (Desktop != NULL)
    {
        Window = W32kGetDesktopWindow(Desktop);
        if (!Children && Window != NULL)
            W32kListSiblings(List, W32kFirstChildWindow(Window));
        return STATUS_SUCCESS;
    }

    if (Handle == NULL)
    {
        W32Thread = W32kGetCurrentThread();
        Window = (W32Thread != NULL && W32Thread->Desktop != NULL) ? W32kGetDesktopWindow(W32Thread->Desktop) : NULL;
        if (Window != NULL)
            W32kListSiblings(List, W32kFirstChildWindow(Window));
        return STATUS_SUCCESS;
    }

    Window = W32kValidateWindow(Handle);
    ASSERT(Window != NULL);
    if (Children)
    {
        W32kListDescendants(List, Window);
        return STATUS_SUCCESS;
    }
    if (Window->Parent != NULL)
    {
        W32kListSiblings(List, Window);
        return STATUS_SUCCESS;
    }

    W32kAppendHwnd(List, Window);
    FullDesktop = (Window->Flags & W32K_WINDOW_DESKTOP) ? W32kFullDesktop(Window->Desktop) : NULL;
    if (FullDesktop != NULL && FullDesktop->MessageWindow != NULL)
        W32kAppendHwnd(List, FullDesktop->MessageWindow);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtUserBuildHwndList(
    _In_opt_ HDESK DesktopHandle,
    _In_opt_ HWND Handle,
    _In_ BOOL Children,
    _In_ BOOL NonImmersive,
    _In_ ULONG ThreadId,
    _In_ ULONG Count,
    _Out_writes_opt_(Count) HWND *Buffer,
    _Out_ ULONG *Size)
{
    PW32K_DESKTOP Desktop = NULL;
    PETHREAD Thread = NULL;
    W32K_HWND_LIST List = { 0 };
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(NonImmersive);

    if (Count > W32K_HWND_LIST_MAX + 1)
        Count = W32K_HWND_LIST_MAX + 1;
    _SEH2_TRY
    {
        ProbeForWrite(Size, sizeof(*Size), sizeof(ULONG));
        if (Count != 0)
            ProbeForWrite(Buffer, Count * sizeof(HWND), sizeof(HWND));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (ThreadId != 0 && !NT_SUCCESS(W32kLookupSessionThread(ThreadId, &Thread)))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return STATUS_INVALID_HANDLE;
    }
    if (DesktopHandle != NULL)
    {
        Status = ObReferenceObjectByHandle(DesktopHandle, DESKTOP_READOBJECTS, ExDesktopObjectType, UserMode,
                                           (PVOID *)&Desktop, NULL);
        if (!NT_SUCCESS(Status))
        {
            if (Thread != NULL)
                ObDereferenceObject(Thread);
            W32kSetLastNtError(Status);
            return Status;
        }
    }

    List.Capacity = (Count != 0) ? Count - 1 : 0;
    if (List.Capacity != 0)
    {
        List.Handles = ExAllocatePoolWithTag(PagedPool, List.Capacity * sizeof(HWND), W32K_TAG_HWND_LIST);
        if (List.Handles == NULL)
        {
            if (Desktop != NULL)
                ObDereferenceObject(Desktop);
            if (Thread != NULL)
                ObDereferenceObject(Thread);
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return STATUS_NO_MEMORY;
        }
    }

    W32kEnterUserShared();
    List.Thread = NULL;
    Status = STATUS_SUCCESS;
    if (Thread != NULL)
    {
        List.Thread = PsIsThreadTerminating(Thread) ? NULL : PsGetThreadWin32Thread(Thread);
        if (List.Thread == NULL)
            Status = STATUS_NOT_FOUND;
    }
    if (Status == STATUS_SUCCESS)
    {
        Status = (Desktop != NULL && Desktop->FullState == NULL) ? STATUS_NOT_FOUND :
                 W32kBuildHwndListLocked(&List, Desktop, Handle, Children);
    }
    W32kLeaveUser();
    if (Status == STATUS_NOT_FOUND)
        Status = STATUS_SUCCESS;

    if (Desktop != NULL)
        ObDereferenceObject(Desktop);
    if (Thread != NULL)
        ObDereferenceObject(Thread);

    if (NT_SUCCESS(Status) && List.Count > List.Capacity)
        Status = STATUS_BUFFER_TOO_SMALL;
    _SEH2_TRY
    {
        if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL)
            *Size = List.Count + 1;
        if (NT_SUCCESS(Status))
        {
            ASSERT(List.Count < Count);
            for (Index = 0; Index < List.Count; Index++)
                Buffer[Index] = List.Handles[Index];
            Buffer[List.Count] = HWND_BOTTOM;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (List.Handles != NULL)
        ExFreePoolWithTag(List.Handles, W32K_TAG_HWND_LIST);
    return Status;
}

BOOL
NTAPI
NtUserSetDialogPointer(
    _In_ HWND Handle,
    _In_opt_ PVOID DialogInfo)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess() ||
        (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Window->DialogInfo = (ULONG_PTR)DialogInfo;
    W32kUpdateWindowView(Window);
    ASSERT(Window->View == NULL || Window->View->DialogInfo == (ULONG_PTR)DialogInfo);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserSetProp(
    _In_ HWND Handle,
    _In_ PCWSTR UserString,
    _In_opt_ HANDLE Data)
{
    WCHAR Name[W32K_PROPERTY_NAME_CHARS];
    PW32K_WINDOW Window;
    RTL_ATOM Atom;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCapturePropertyName(UserString, Name, &Atom);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Status = W32kSetPropertyLocked(Window, Name, Atom, Data);
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

HANDLE
W32kGetWindowProperty(
    _In_ HWND Handle,
    _In_ PCWSTR UserString)
{
    WCHAR Name[W32K_PROPERTY_NAME_CHARS];
    PW32K_PROPERTY Property;
    PW32K_WINDOW Window;
    HANDLE Data = NULL;
    BOOLEAN ByAtom;
    RTL_ATOM Atom;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kCapturePropertyName(UserString, Name, &Atom)))
        return NULL;
    ByAtom = (Atom != 0);

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window != NULL && NT_SUCCESS(W32kPropertyAtom(Window, Name, FALSE, &Atom)))
    {
        Property = W32kFindProperty(Window, Atom);
        if (Property != NULL && !(ByAtom && Property->Private))
            Data = Property->Data;
    }
    W32kLeaveUser();
    return Data;
}

/* Takes an atom alone: a name finds no property */
HANDLE
NTAPI
NtUserGetProp(
    _In_ HWND Handle,
    _In_ PCWSTR UserString)
{
    PAGED_CODE();

    return IS_INTRESOURCE(UserString) ? W32kGetWindowProperty(Handle, UserString) : NULL;
}

HANDLE
NTAPI
NtUserRemoveProp(
    _In_ HWND Handle,
    _In_ PCWSTR UserString)
{
    WCHAR Name[W32K_PROPERTY_NAME_CHARS];
    PRTL_ATOM_TABLE Table;
    PW32K_PROPERTY Property;
    PW32K_WINDOW Window;
    HANDLE Data = NULL;
    RTL_ATOM Atom;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kCapturePropertyName(UserString, Name, &Atom)))
        return NULL;

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window != NULL && NT_SUCCESS(W32kPropertyAtom(Window, Name, FALSE, &Atom)))
    {
        Property = W32kFindProperty(Window, Atom);
        /* What the system keeps with a window has no number a program could guess */
        if (Property != NULL && !(Property->Private && Name[0] == UNICODE_NULL))
        {
            Data = Property->Data;
            RemoveEntryList(&Property->Link);
            W32kPropertyChanged(Window, Property);
            Table = Property->AtomOwned ? W32kPropertyAtomTable(Window) : NULL;
            if (Table != NULL)
                RtlDeleteAtomFromAtomTable(Table, Property->Atom);
            ExFreePoolWithTag(Property, W32K_TAG_TEXT);
        }
    }
    W32kLeaveUser();
    return Data;
}

/* SetParent, and GWLP_HWNDPARENT of a window whose parent is not the desktop */
HWND
W32kSetParentLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ HWND ParentHandle)
{
    W32K_THREAD_LOCK Lock;
    W32K_THREAD_LOCK ParentLock;
    PW32K_WINDOW Parent;
    PW32K_WINDOW Current;
    HWND OldParent;
    BOOLEAN WasVisible;
    RECT Rect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (ParentHandle == (HWND)(ULONG_PTR)0xFFFF)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (ParentHandle == NULL)
        Parent = W32kGetDesktopWindow(Window->Desktop);
    else if (ParentHandle == W32K_HWND_MESSAGE)
        Parent = (W32kFullDesktop(Window->Desktop) != NULL) ? W32kFullDesktop(Window->Desktop)->MessageWindow : NULL;
    else
        Parent = W32kValidateWindow(ParentHandle);
    if (Parent == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (!(Parent->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) &&
        Parent->DpiHosting != DPI_HOSTING_BEHAVIOR_MIXED && !W32kSameDpiAwareness(Window, Parent))
    {
        W32kSetLastError(ERROR_INVALID_STATE);
        return NULL;
    }
    /* FIXME: the error Windows gives for a parent on another desktop is not confirmed */
    if (Window->NcDestroySent || Window->GoneParent != NULL || (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) || Parent->Desktop != Window->Desktop)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    /* Neither the window itself nor one of its children can become its parent */
    for (Current = Parent; Current != NULL; Current = Current->Parent)
    {
        if (Current == Window)
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
        }
    }
    if (W32kWindowLevel(Parent) + W32kWindowTreeHeight(Window) > W32K_MAX_WINDOW_LEVELS)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    W32kThreadLock(Window, &Lock);
    W32kThreadLock(Parent, &ParentLock);
    /* Windows hides the window first and shows it again, with WM_SHOWWINDOW both times */
    WasVisible = W32kShowWindow(Window, SW_HIDE);
    for (Current = Parent; W32kWindowAlive(Window) && W32kWindowAlive(Parent) && Current != NULL;
         Current = Current->Parent)
    {
        if (Current == Window)
            break;
    }
    if (!W32kWindowAlive(Window) || !W32kWindowAlive(Parent) || Current != NULL ||
        W32kWindowLevel(Parent) + W32kWindowTreeHeight(Window) > W32K_MAX_WINDOW_LEVELS)
    {
        W32kThreadUnlock(&ParentLock);
        W32kThreadUnlock(&Lock);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    /* The window keeps its position in the client area of its parent */
    Rect = Window->WindowRect;
    W32kScreenToParentRect(Window, &Rect);
    OldParent = W32kWindowHandle(Window->Parent);
    W32kForgetMergedFrames(W32kComposeState(), Window);
    W32kUnlinkWindow(Window);
    W32kLeaveChildInput(Window, Window->Parent);
    Window->Parent = Parent;
    W32kInheritWindowDpi(Window);
    W32kLinkWindow(Window, Parent, HWND_TOP);
    /* FIXME: a join that fails for want of memory leaves the reparented child on its own input */
    W32kJoinChildInput(Window, Parent);
    W32kLayerParentChanged(Window);
    W32kInvalidateDces();
    W32kNotifyWinEvent(EVENT_OBJECT_PARENTCHANGE, Window, OBJID_WINDOW, 0);
    if (W32kWindowAlive(Window))
        W32kSetWindowPos(Window, HWND_TOP, Rect.left, Rect.top, 0, 0, SWP_NOSIZE);
    if (WasVisible && W32kWindowAlive(Window))
        W32kShowWindow(Window, SW_SHOW);

    W32kThreadUnlock(&ParentLock);
    W32kThreadUnlock(&Lock);
    return OldParent;
}

HWND
NTAPI
NtUserSetParent(
    _In_ HWND Handle,
    _In_opt_ HWND ParentHandle)
{
    PW32K_WINDOW Window;
    HWND OldParent;

    PAGED_CODE();

    if (Handle == (HWND)(ULONG_PTR)0xFFFF || ParentHandle == (HWND)(ULONG_PTR)0xFFFF)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return NULL;
    }
    OldParent = W32kSetParentLocked(Window, ParentHandle);
    W32kLeaveUser();
    return OldParent;
}

ULONG
NTAPI
NtUserAlterWindowStyle(
    _In_ HWND Handle,
    _In_ UINT Mask,
    _In_ UINT Style)
{
    PW32K_WINDOW Window;
    ULONG Previous;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    Mask &= WS_VSCROLL | WS_HSCROLL | 0x23F;
    /* The control styles change silently, without WM_STYLECHANGING or WM_STYLECHANGED */
    Previous = Window->Style;
    Window->Style = (Previous & ~Mask) | (Style & Mask);
    W32kUpdateWindowView(Window);
    if ((Previous ^ Window->Style) & (WS_VSCROLL | WS_HSCROLL))
        W32kInvalidateDces();
    W32kLeaveUser();
    return Previous != 0;
}

NTSTATUS
NTAPI
NtUserBuildPropList(
    _In_ HWND Handle,
    _In_ ULONG Count,
    _Out_writes_opt_(Count) PW32K_PROPERTY_LIST_ENTRY UserBuffer,
    _Out_ PULONG UserCount)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PW32K_PROPERTY_LIST_ENTRY List = NULL;
    PW32K_PROPERTY Property;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    ULONG Total = 0;
    ULONG Filled = 0;

    PAGED_CODE();

    if (UserBuffer == NULL || UserCount == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Count > MAXULONG / sizeof(*List))
        return STATUS_INVALID_PARAMETER;
    if (Count != 0)
    {
        List = ExAllocatePoolZero(PagedPool, Count * sizeof(*List), W32K_TAG_TEXT);
        if (List == NULL)
            return STATUS_NO_MEMORY;
    }

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        if (List != NULL)
            ExFreePoolWithTag(List, W32K_TAG_TEXT);
        return STATUS_INVALID_HANDLE;
    }
    for (Entry = Window->Properties.Flink; Entry != &Window->Properties; Entry = Entry->Flink)
    {
        Property = CONTAINING_RECORD(Entry, W32K_PROPERTY, Link);
        if (Property->Private)
            continue;
        if (Filled < Count)
        {
            ASSERT(List != NULL);
            List[Filled].Data = (UINT64)(ULONG_PTR)Property->Data;
            List[Filled].Atom = Property->Atom;
            List[Filled].String = Property->AtomOwned;
            Filled++;
        }
        Total++;
    }
    W32kLeaveUser();
    ASSERT(Filled <= Count);
    ASSERT(Filled <= Total);

    _SEH2_TRY
    {
        ProbeForWrite(UserCount, sizeof(*UserCount), sizeof(ULONG));
        *UserCount = Total;
        if (Filled != 0)
        {
            ProbeForWrite(UserBuffer, Filled * sizeof(*List), sizeof(UINT64));
            RtlCopyMemory(UserBuffer, List, Filled * sizeof(*List));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (List != NULL)
        ExFreePoolWithTag(List, W32K_TAG_TEXT);
    if (NT_SUCCESS(Status) && Total > Count)
        Status = STATUS_BUFFER_TOO_SMALL;
    return Status;
}

/* The builtin control a window's procedure belongs to, as user32 names it; a window keeps the first one */
BOOLEAN
W32kSetWindowFnidLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ WORD Fnid)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kBuiltinClassName(Fnid) != NULL);

    if (Window->Fnid == Fnid)
        return TRUE;
    if (Window->Fnid != 0)
        return FALSE;
    Window->Fnid = Fnid;
    W32kUpdateWindowView(Window);
    return TRUE;
}

BOOL
NTAPI
NtUserSetWindowFNID(
    _In_ HWND Handle,
    _In_ WORD Fnid)
{
    /* The window procedures in the order Windows numbers them */
    static const UCHAR NativeProcs[] =
    {
        W32kProcScrollBar, W32kProcIconTitle, W32kProcMenu, W32kProcDesktop, W32kProcDefWindow, W32kProcMessage,
        W32kProcUnknown, W32kProcButton, W32kProcCombo, W32kProcComboLBox, W32kProcDialog, W32kProcEdit,
        W32kProcListBox, W32kProcMDIClient, W32kProcStatic, W32kProcIme, W32kProcGhost
    };
    PW32K_WINDOW Window;
    BOOL Result;

    PAGED_CODE();

    if (Fnid >= W32K_FNID_FIRST && Fnid < W32K_FNID_FIRST + RTL_NUMBER_OF(NativeProcs))
        Fnid = W32K_FNID_BUILTIN | NativeProcs[Fnid - W32K_FNID_FIRST];
    if (W32kBuiltinClassName(Fnid) == NULL || Fnid == (W32K_FNID_BUILTIN | W32kProcMenu) ||
        Fnid == (W32K_FNID_BUILTIN | W32kProcIconTitle) || Fnid == (W32K_FNID_BUILTIN | W32kProcDesktop))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if ((Window->Flags & W32K_WINDOW_DESKTOP) || Window->Thread == NULL ||
        Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Result = W32kSetWindowFnidLocked(Window, Fnid);
    W32kLeaveUser();
    if (!Result)
        W32kSetLastError(ERROR_INVALID_PARAMETER);
    return Result;
}

DWORD
APIENTRY
NtUserGetWindowThreadProcessId(
    _In_ HWND Handle,
    _Out_opt_ LPDWORD UserProcessId)
{
    PW32K_WINDOW Window;
    PW32K_THREAD Owner;
    DWORD ThreadId = 0, ProcessId = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (Window->ConsoleProcessId != 0 &&
        (Window->Thread == NULL || PsGetThreadProcess(Window->Thread->Thread) != PsGetCurrentProcess()))
    {
        ASSERT(Window->ConsoleThreadId != 0);
        ThreadId = Window->ConsoleThreadId;
        ProcessId = Window->ConsoleProcessId;
    }
    else
    {
        Owner = (Window->Thread == NULL && (Window->Flags & W32K_WINDOW_DESKTOP)) ? W32kDesktopWindowThread() : Window->Thread;
        if (Owner != NULL)
        {
            ThreadId = HandleToUlong(PsGetThreadId(Owner->Thread));
            ProcessId = HandleToUlong(PsGetThreadProcessId(Owner->Thread));
        }
    }
    W32kLeaveUser();

    if (UserProcessId != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserProcessId, sizeof(*UserProcessId), sizeof(DWORD));
            *UserProcessId = ProcessId;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastNtError(_SEH2_GetExceptionCode());
            _SEH2_YIELD(return 0);
        }
        _SEH2_END;
    }
    return ThreadId;
}

HANDLE
NTAPI
NtUserQueryWindow(
    _In_ HWND Handle,
    _In_ ULONG InfoClass)
{
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window;
    PW32K_WINDOW Foreground;
    HANDLE Result = NULL;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    switch (InfoClass)
    {
        case W32K_WINDOW_PROCESS:
        case W32K_WINDOW_PROCESS2:
            if (Window->Thread != NULL)
                Result = PsGetThreadProcessId(Window->Thread->Thread);
            break;

        case W32K_WINDOW_THREAD:
            if (Window->Thread != NULL)
                Result = PsGetThreadId(Window->Thread->Thread);
            break;

        case W32K_WINDOW_ACTIVE_WINDOW:
            Input = W32kWindowInput(Window);
            if (Input != NULL)
                Result = W32kWindowHandle((PW32K_WINDOW)Input->Active);
            break;

        case W32K_WINDOW_FOCUS_WINDOW:
            Input = W32kWindowInput(Window);
            if (Input != NULL)
                Result = W32kWindowHandle((PW32K_WINDOW)Input->Focus);
            break;

        case W32K_WINDOW_IS_HUNG:
            if (Window->Thread != NULL)
                Result = ULongToHandle(W32kIsThreadHung(Window->Thread));
            break;

        case W32K_WINDOW_IS_FOREGROUND_THREAD:
            Foreground = W32kGetForegroundWindow();
            Result = ULongToHandle(Foreground != NULL && Foreground->Thread == Window->Thread);
            break;

        case W32K_WINDOW_DEFAULT_IME_WINDOW:
            Result = W32kDefaultImeWindow(Window->Thread);
            break;

        case W32K_WINDOW_DEFAULT_INPUT_CONTEXT:
            Result = (Window->Thread != NULL && W32kThreadQueue(Window->Thread) != NULL) ?
                     W32kThreadQueue(Window->Thread)->DefaultInputContext : NULL;
            break;

        case W32K_WINDOW_CLIENT_BASE:
        default:
            break;
    }
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserGetProcessDefaultLayout(
    _Out_ PULONG UserLayout)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PW32K_FULL_PROCESS FullProcess;
    ULONG Layout = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    FullProcess = (W32kGetCurrentProcess() != NULL) ? W32kFullProcess(W32kGetCurrentProcess()) : NULL;
    if (FullProcess != NULL)
        Layout = FullProcess->DefaultLayout;
    W32kLeaveUser();

    if (UserLayout == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserLayout, sizeof(*UserLayout), sizeof(ULONG));
        *UserLayout = Layout;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserSetProcessDefaultLayout(
    _In_ ULONG Layout)
{
    PW32K_FULL_PROCESS FullProcess;

    PAGED_CODE();

    W32kEnterUserExclusive();
    FullProcess = (W32kGetCurrentProcess() != NULL) ? W32kFullProcess(W32kGetCurrentProcess()) : NULL;
    if (FullProcess == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    FullProcess->DefaultLayout = Layout;
    W32kLeaveUser();
    return TRUE;
}
