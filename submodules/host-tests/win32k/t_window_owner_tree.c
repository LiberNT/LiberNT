/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     SetWindowPos of a window with an owner or owned windows, against the results of the API test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/winpos.c"
#include "modules/rostests/apitests/user32/ownertree_cases.h"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define T_ACTIVE W_COUNT
#define T_SHELL (W_COUNT + 1)
#define T_OTHER (W_COUNT + 2)
#define T_COUNT (W_COUNT + 3)

static const char Names[] = "OABCPQ";
static W32K_WINDOW Desktop;
static W32K_WINDOW Windows[T_COUNT];
static W32K_INPUT_QUEUE Input;
static UCHAR ThreadA;
static W32K_THREAD W32Thread = { (PETHREAD)&ThreadA };
static char Log[512];
static ULONG LastError;
static HWND DefaultIme;

#define HandleOf(Index) ((HWND)(ULONG_PTR)(0x10004 + (Index) * 4))

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return TRUE; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return TRUE; }
VOID W32kCompositionPlacementChanged(PW32K_WINDOW Window, const RECT *OldWindow, const RECT *OldClient, BOOLEAN WasShown)
{
    (VOID)Window; (VOID)OldWindow; (VOID)OldClient; (VOID)WasShown;
}
VOID W32kCompositionWindowHiding(PW32K_WINDOW Window) { (VOID)Window; }
BOOLEAN W32kIsInCompositedWindow(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }
VOID W32kReleaseBootDisplayToWindow(PW32K_WINDOW Window) { (VOID)Window; }
VOID W32kShowWindowCaret(PW32K_WINDOW Window) { (VOID)Window; }
VOID W32kImeFollowsPlacement(PW32K_WINDOW Window) { (VOID)Window; }
VOID W32kFollowRestoredDpi(PW32K_WINDOW Window) { (VOID)Window; }
BOOLEAN W32kHideWindowCaret(PW32K_WINDOW Window)
{
    (VOID)Window;
    return FALSE;
}
BOOLEAN W32kIsTaskWindow(PW32K_WINDOW Window)
{
    (VOID)Window;
    return FALSE;
}
VOID W32kEraseNow(PW32K_WINDOW Window, ULONG RdwFlags)
{
    (VOID)Window;
    (VOID)RdwFlags;
}
ULONG W32kPlacementDpi(PW32K_WINDOW Window, const RECT *Rect)
{
    (VOID)Window;
    (VOID)Rect;
    return 0;
}
VOID NTAPI W32kSetLastError(ULONG Error) { LastError = Error; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &W32Thread; }
PW32K_INPUT_QUEUE W32kThreadInput(PW32K_THREAD Thread) { return Thread == &W32Thread ? &Input : NULL; }
VOID NTAPI W32kReferenceUserObject(PVOID Object) { ((PW32K_USER_OBJECT)Object)->References++; }
VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    HOST_CHECK(((PW32K_USER_OBJECT)Object)->References > 1);
    ((PW32K_USER_OBJECT)Object)->References--;
}
HWND W32kWindowHandle(PW32K_WINDOW Window) { return Window != NULL ? (HWND)Window->Header.Handle : NULL; }
BOOLEAN W32kWindowAlive(PW32K_WINDOW Window) { return Window != NULL && !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED); }
HWND W32kDefaultImeWindow(PW32K_THREAD Thread) { return Thread == &W32Thread ? DefaultIme : NULL; }
BOOLEAN W32kIsShellWindow(PW32K_WINDOW Window) { return Window == &Windows[T_SHELL]; }

PVOID NTAPI W32kValidateUserHandle(HANDLE Handle, W32K_USER_TYPE Type)
{
    ULONG Index;

    HOST_CHECK(Type == W32kUserWindow);
    for (Index = 0; Index < T_COUNT; Index++)
    {
        if (Windows[Index].Parent != NULL && HandleOf(Index) == Handle)
            return &Windows[Index];
    }
    return NULL;
}

static char NameOf(HWND Handle)
{
    PW32K_WINDOW Window = W32kValidateWindow(Handle);

    return Window != NULL && Window < &Windows[W_COUNT] ? Names[Window - Windows] : '?';
}

LRESULT W32kSendMessage(PW32K_WINDOW Window, UINT Message, WPARAM WParam, LPARAM LParam, BOOLEAN KernelLParam)
{
    PWINDOWPOS Pos = (PWINDOWPOS)LParam;
    char Text[16];

    (VOID)WParam;
    HOST_CHECK(KernelLParam);
    HOST_CHECK(Window->Header.References > 1);
    if (Window >= &Windows[W_COUNT])
        return 0;
    if (Message == WM_WINDOWPOSCHANGED)
        snprintf(Text, sizeof(Text), "%c!", NameOf(Pos->hwnd));
    else if (Message != WM_WINDOWPOSCHANGING)
        return 0;
    else if (Pos->hwndInsertAfter == HWND_BOTTOM)
        snprintf(Text, sizeof(Text), "%c>BOTTOM", NameOf(Pos->hwnd));
    else
        snprintf(Text, sizeof(Text), "%c>%c", NameOf(Pos->hwnd), NameOf(Pos->hwndInsertAfter));
    HOST_CHECK(strlen(Log) + strlen(Text) + 2 < sizeof(Log));
    if (Log[0] != 0)
        strcat(Log, " ");
    strcat(Log, Text);
    return 0;
}

#include "subsystems/win/win32k/win32kfull/window.c"

BOOLEAN W32kUpdateLayer(PW32K_WINDOW Window) { (VOID)Window; return FALSE; }
VOID W32kInvalidateDces(VOID) { }
VOID W32kNotifyStillMouse(PW32K_DESKTOP Desktop) { (VOID)Desktop; }
VOID W32kNotifyWinEvent(DWORD Event, PW32K_WINDOW Window, LONG Object, LONG Child)
{
    (VOID)Event;
    (VOID)Window;
    (VOID)Object;
    (VOID)Child;
}
BOOLEAN W32kGetWindowVisibleRegion(PW32K_WINDOW Window, ULONG Flags, PW32K_RGN Region)
{
    (VOID)Window;
    (VOID)Flags;
    W32kRgnInitialize(Region);
    return TRUE;
}
VOID W32kExposeWindowPos(PW32K_WINDOW Window, const RECT *OldWindow, const RECT *OldClient, const W32K_RGN *OldVisible,
                         UINT Flags, const RECT *Valid)
{
    (VOID)Valid;
    (VOID)Window;
    (VOID)OldWindow;
    (VOID)OldClient;
    (VOID)OldVisible;
    (VOID)Flags;
}

static VOID AddWindow(ULONG Index, PW32K_WINDOW Owner, ULONG ExStyle)
{
    PW32K_WINDOW Window = &Windows[Index];

    memset(Window, 0, sizeof(*Window));
    Window->Header.Handle = HandleOf(Index);
    Window->Header.References = 1;
    Window->Thread = &W32Thread;
    Window->Parent = &Desktop;
    Window->Owner = Owner;
    Window->Style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
    Window->ExStyle = ExStyle;
    InitializeListHead(&Window->Children);
    InitializeListHead(&Window->SiblingLink);
    Window->WindowRect.right = 160;
    Window->WindowRect.bottom = 120;
    Window->ClientRect = Window->WindowRect;
}

static VOID SetupTree(const char *Spec, char Active)
{
    ULONG Index;
    PCSTR Name;

    memset(&Desktop, 0, sizeof(Desktop));
    memset(Windows, 0, sizeof(Windows));
    Desktop.Flags = W32K_WINDOW_DESKTOP;
    Desktop.Style = WS_VISIBLE;
    Desktop.Header.References = 1;
    InitializeListHead(&Desktop.Children);
    AddWindow(T_SHELL, NULL, 0);
    InsertTailList(&Desktop.Children, &Windows[T_SHELL].SiblingLink);
    AddWindow(T_OTHER, NULL, 0);
    InsertTailList(&Windows[T_SHELL].SiblingLink, &Windows[T_OTHER].SiblingLink);
    AddWindow(T_ACTIVE, NULL, WS_EX_TOPMOST);
    InsertHeadList(&Desktop.Children, &Windows[T_ACTIVE].SiblingLink);
    for (Name = Spec; *Name != 0; Name++)
    {
        Index = (ULONG)(strchr(Names, *Name) - Names);
        AddWindow(Index, *Name == 'A' || *Name == 'B' ? &Windows[W_O] : *Name == 'C' ? &Windows[W_A] : NULL, 0);
        InsertTailList(&Windows[T_OTHER].SiblingLink, &Windows[Index].SiblingLink);
    }
    Input.Active = &Windows[Active == '-' ? T_ACTIVE : strchr(Names, Active) - Names].Header;
    Log[0] = 0;
}

static VOID GetOrder(char *Order, BOOLEAN Topmost)
{
    PLIST_ENTRY Entry;
    PW32K_WINDOW Window;
    ULONG Length = 0;
    BOOLEAN Below = FALSE;

    for (Entry = Desktop.Children.Flink; Entry != &Desktop.Children; Entry = Entry->Flink)
    {
        Window = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Window->ExStyle & WS_EX_TOPMOST)
            HOST_CHECK_MSG(!Below, "a topmost window is below one that is not");
        else
            Below = TRUE;
        if (Window < &Windows[W_COUNT] && ((Window->ExStyle & WS_EX_TOPMOST) != 0) == Topmost)
            Order[Length++] = Names[Window - Windows];
    }
    Order[Length] = 0;
    HOST_CHECK_MSG(Desktop.Children.Blink == &Windows[T_SHELL].SiblingLink, "a window is below the shell window");
}

static VOID CheckReferences(VOID)
{
    ULONG Index;

    for (Index = 0; Index < T_COUNT; Index++)
        HOST_CHECK(Windows[Index].Parent == NULL || Windows[Index].Header.References == 1);
}

#define PLACE_FLAGS (SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE)

static VOID TestTable(VOID)
{
    static const HWND Fixed[] = { HWND_NOTOPMOST, HWND_TOP, HWND_BOTTOM };
    static const int Named[] = { W_P, W_Q, W_O, W_A, W_B, W_C };
    const OWNER_TREE_CASE *Case;
    char Order[W_COUNT + 1];
    HWND After;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        Case = &Cases[Index];
        SetupTree(Case->Spec, Case->Active);
        After = Case->Op < OP_AFTER_P ? Fixed[Case->Op] : HandleOf(Named[Case->Op - OP_AFTER_P]);
        HOST_CHECK(W32kSetWindowPos(&Windows[strchr(Names, Case->Target) - Names], After, 0, 0, 0, 0, PLACE_FLAGS));
        GetOrder(Order, FALSE);
        HOST_CHECK_MSG(strcmp(Order, Case->ZOrder) == 0, "%c %s %c op %d: order %s, expected %s", Case->Active,
                       Case->Spec, Case->Target, Case->Op, Order, Case->ZOrder);
        HOST_CHECK_MSG(strcmp(Log, Case->Messages) == 0, "%c %s %c op %d: messages \"%s\", expected \"%s\"",
                       Case->Active, Case->Spec, Case->Target, Case->Op, Log, Case->Messages);
        CheckReferences();
    }
}

static VOID TestTopmost(VOID)
{
    char Order[W_COUNT + 1];

    SetupTree("PAOB", '-');
    HOST_CHECK(W32kSetWindowPos(&Windows[W_O], HWND_TOPMOST, 0, 0, 0, 0, PLACE_FLAGS));
    GetOrder(Order, TRUE);
    HOST_CHECK_MSG(strcmp(Order, "ABO") == 0, "topmost owner: topmost windows %s", Order);
    HOST_CHECK(W32kSetWindowPos(&Windows[W_A], HWND_NOTOPMOST, 0, 0, 0, 0, PLACE_FLAGS));
    GetOrder(Order, TRUE);
    HOST_CHECK_MSG(Order[0] == 0, "no longer topmost owned window: topmost windows %s", Order);
    GetOrder(Order, FALSE);
    HOST_CHECK_MSG(strchr(Order, 'O') > strchr(Order, 'A') && strchr(Order, 'O') > strchr(Order, 'B'),
                   "the owner is not below its owned windows: %s", Order);

    SetupTree("PAOB", '-');
    HOST_CHECK(W32kSetWindowPos(&Windows[W_O], HWND_TOP, 0, 0, 0, 0, PLACE_FLAGS | SWP_NOOWNERZORDER));
    GetOrder(Order, FALSE);
    HOST_CHECK_MSG(strcmp(Order, "OPAB") == 0, "SWP_NOOWNERZORDER: order %s", Order);
    CheckReferences();
}

/* The class "IME" starts directly below its owner and does not follow it; an own class with CS_IME is an ordinary owned
 * window. Placing a window after itself does nothing. */
static VOID TestImeWindow(VOID)
{
    static W32K_CLASS ImeClass = { .Style = CS_IME }, DefaultImeClass = { .ProcIndex = W32kProcIme };
    PW32K_CLASS Classes[] = { &ImeClass, &DefaultImeClass };
    static const char *Created[] = { "ABPO", "BPOA" }, *Raised[] = { "ABOP", "BOPA" };
    char Order[W_COUNT + 1];
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Classes); Index++)
    {
        SetupTree("BPOA", '-');
        W32kUnlinkWindow(&Windows[W_A]);
        W32kLinkCreatedWindow(&Windows[W_A], &Desktop);
        GetOrder(Order, FALSE);
        HOST_CHECK_MSG(strcmp(Order, "ABPO") == 0, "created owned window: order %s", Order);
        Windows[W_A].Class = Classes[Index];
        W32kUnlinkWindow(&Windows[W_A]);
        W32kLinkCreatedWindow(&Windows[W_A], &Desktop);
        GetOrder(Order, FALSE);
        HOST_CHECK_MSG(strcmp(Order, Created[Index]) == 0, "created IME window: order %s", Order);
        HOST_CHECK(W32kSetWindowPos(&Windows[W_O], HWND_TOP, 0, 0, 0, 0, PLACE_FLAGS));
        GetOrder(Order, FALSE);
        HOST_CHECK_MSG(strcmp(Order, Raised[Index]) == 0, "raised owner of an IME window: order %s", Order);
        CheckReferences();
    }

    SetupTree("POA", '-');
    HOST_CHECK(W32kSetWindowPos(&Windows[W_O], HandleOf(W_O), 70, 70, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE));
    GetOrder(Order, FALSE);
    HOST_CHECK_MSG(Log[0] == 0 && strcmp(Order, "POA") == 0 && Windows[W_O].WindowRect.left == 0,
                   "after itself: order %s, messages %s", Order, Log);
}

/* The IME windows of a thread stay directly above their owner, in the order they have */
static VOID TestImeWindowsFollow(VOID)
{
    static const char *Trees[][2] = {
        { "ABO", "ABO" }, { "BAO", "BAO" }, { "AOB", "ABO" }, { "PABO", "ABOP" }, { "APBO", "ABOP" },
        { "APOB", "ABOP" }, { "POAB", "ABOP" }, { "PO", "OP" }, { "PAO", "AOP" },
        { "ABOP", "PABO" }, { "AOBP", "PABO" }, { "AOP", "PAO" }
    };
    enum { RAISED_TREES = 9 };
    static W32K_CLASS ImeClass = { .Style = CS_IME };
    char Order[W_COUNT + 1];
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Trees); Index++)
    {
        BOOLEAN Lowered = Index >= RAISED_TREES;

        SetupTree(Trees[Index][0], '-');
        Windows[W_A].Class = &ImeClass;
        Windows[W_B].Class = &ImeClass;
        DefaultIme = HandleOf(W_A);
        HOST_CHECK(W32kSetWindowPos(&Windows[W_O], Lowered ? HWND_BOTTOM : HWND_TOP, 0, 0, 0, 0, PLACE_FLAGS));
        DefaultIme = NULL;
        GetOrder(Order, FALSE);
        HOST_CHECK_MSG(strcmp(Order, Trees[Index][1]) == 0, "%s with the owner %s: order %s, expected %s",
                       Trees[Index][0], Lowered ? "lowered" : "raised", Order, Trees[Index][1]);
        CheckReferences();
    }
}

/* The client coordinates of the desktop stay those of the screen with a monitor left of and above the main one */
static VOID TestDesktopOrigin(VOID)
{
    static W32K_WINDOW Root;
    POINT Point = { 30, 40 };
    RECT Rect = { 1, 2, 3, 4 };

    Root.Flags = W32K_WINDOW_DESKTOP;
    Root.WindowRect = Root.ClientRect = (RECT){ -1280, -200, 1024, 768 };
    W32kClientToScreenPoint(&Root, &Point);
    HOST_CHECK_MSG(Point.x == 30 && Point.y == 40, "a desktop point moves to %ld,%ld", (long)Point.x, (long)Point.y);
    W32kScreenToClientPoint(&Root, &Point);
    HOST_CHECK(Point.x == 30 && Point.y == 40);
    W32kClientToScreenRect(&Root, &Rect);
    HOST_CHECK(Rect.left == 1 && Rect.top == 2 && Rect.right == 3 && Rect.bottom == 4);
    W32kScreenToClientRect(&Root, &Rect);
    HOST_CHECK(Rect.left == 1 && Rect.top == 2 && Rect.right == 3 && Rect.bottom == 4);
    Root.Flags = 0;
    W32kClientToScreenPoint(&Root, &Point);
    HOST_CHECK(Point.x == -1250 && Point.y == -160);
}

int main(void)
{
    TestTable();
    TestImeWindowsFollow();
    TestImeWindow();
    TestTopmost();
    TestDesktopOrigin();
    return HOST_CHECK_DONE();
}
