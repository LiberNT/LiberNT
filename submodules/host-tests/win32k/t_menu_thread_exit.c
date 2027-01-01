/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies measuring an owner-drawn menu item releases the menu and the item text it copied
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/menu.c"
#include <hostrt.h>
#include "unscaled.h"
#include "session.h"
#include <setjmp.h>

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kMenuMetricSessionPart };

#define MENU_HANDLE ((HMENU)(ULONG_PTR)0x10050)
#define TEST_DC ((HDC)(ULONG_PTR)0x10060)

static LONG LockDepth;
static LONG MenuReferences;
static LONG WindowReferences;
static ULONG Measures;
static ULONG TextFrees;
static BOOLEAN DieInCallback;
static jmp_buf ThreadDeath;

static W32K_THREAD Thread;
static W32K_WINDOW Window;
static W32K_MENU Menu;
static W32K_MENU_ITEM Item;
static WCHAR ItemText[] = L"Owner";

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }
LONG NTAPI W32kGetSystemMetric(INT Index) { (VOID)Index; return 20; }
BOOLEAN W32kWindowAlive(PW32K_WINDOW Target) { return Target == &Window; }
HDC W32kGetDcEx(PW32K_WINDOW Target, HRGN ClipRegion, ULONG Flags) { (VOID)Flags; HOST_CHECK(Target == &Window && ClipRegion == NULL); return TEST_DC; }
BOOLEAN W32kReleaseDc(HDC Handle, BOOLEAN EndPaint) { HOST_CHECK(Handle == TEST_DC && !EndPaint); return TRUE; }
HFONT W32kKSelectFont(HDC Dc, HFONT Font) { (VOID)Font; HOST_CHECK(Dc == TEST_DC); return NULL; }
HGDIOBJ W32kKStockObject(INT Index) { (VOID)Index; return NULL; }
HFONT W32kKCreateSessionFont(const LOGFONTW *Logical) { (VOID)Logical; return (HFONT)(ULONG_PTR)0x10070; }
VOID NTAPI W32kGetNonClientMetricsLocked(struct tagNONCLIENTMETRICSW *Metrics, ULONG Dpi) { (VOID)Dpi; RtlZeroMemory(Metrics, sizeof(*Metrics)); }


BOOLEAN W32kMayChangeOwned(PW32K_PROCESS Owner) { (VOID)Owner; return TRUE; }

PVOID NTAPI W32kValidateUserHandle(HANDLE Handle, W32K_USER_TYPE Type)
{
    return (Handle == (HANDLE)MENU_HANDLE && Type == W32kUserMenu) ? &Menu : NULL;
}

VOID NTAPI W32kReferenceUserObject(PVOID Object)
{
    if (Object == &Menu)
        MenuReferences++;
    else if (Object == &Window)
        WindowReferences++;
    else
        HOST_CHECK_MSG(FALSE, "an unexpected object is referenced");
}

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    if (Object == &Menu)
    {
        HOST_CHECK_MSG(MenuReferences > 0, "the menu is dereferenced below zero");
        MenuReferences--;
    }
    else if (Object == &Window)
    {
        HOST_CHECK_MSG(WindowReferences > 0, "the window is dereferenced below zero");
        WindowReferences--;
    }
    else
    {
        HOST_CHECK_MSG(FALSE, "an unexpected object is dereferenced");
    }
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (Tag == W32K_TAG_MENU)
        TextFrees++;
    ExFreePool(P);
}

LRESULT W32kSendMessage(PW32K_WINDOW Target, UINT Message, WPARAM WParam, LPARAM LParam, BOOLEAN KernelLParam)
{
    MEASUREITEMSTRUCT *Measure = (MEASUREITEMSTRUCT *)LParam;

    HOST_CHECK(Target == &Window && Message == WM_MEASUREITEM && WParam == 0 && KernelLParam);
    HOST_CHECK(Measure->CtlType == ODT_MENU && Measure->itemID == 7);
    Measures++;
    if (DieInCallback)
    {
        DieInCallback = FALSE;
        longjmp(ThreadDeath, 1);
    }
    Measure->itemWidth = 40;
    return TRUE;
}

static VOID Setup(VOID)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    Window.Header.Handle = (HANDLE)(ULONG_PTR)0x10020;
    Window.Thread = &Thread;
    Window.Id = (ULONG_PTR)MENU_HANDLE;
    Menu.Header.Handle = (HANDLE)MENU_HANDLE;
    Menu.Items = &Item;
    Menu.ItemCount = 1;
    Menu.Window = (HWND)Window.Header.Handle;
    Item.Type = MF_OWNERDRAW;
    Item.Id = 7;
    Item.Text = ItemText;
}

static VOID TestReturningMeasure(VOID)
{
    UINT Height;

    W32kEnterUserExclusive();
    Height = W32kMenuBarHeight(&Window, 200, 0, 0);
    HOST_CHECK_MSG(Height == 21, "the menu bar is %u high", Height);
    W32kLeaveUser();
    HOST_CHECK(Measures == 1);
    HOST_CHECK(TextFrees == 1);
    HOST_CHECK(MenuReferences == 0 && WindowReferences == 0);
    HOST_CHECK(Thread.ThreadLocks == NULL && Thread.PoolLocks == NULL);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID MeasureBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    W32kMenuBarHeight(&Window, 200, 0, 0);
    HOST_CHECK_MSG(FALSE, "the menu measure returned from a dead thread");
}

static VOID TestThreadDeathInMeasure(VOID)
{
    Measures = 0;
    TextFrees = 0;
    DieInCallback = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        MeasureBelowPad();
    HOST_CHECK(!DieInCallback);
    HOST_CHECK(Measures == 1);
    HOST_CHECK(TextFrees == 0);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.ThreadLocks == NULL && Thread.PoolLocks == NULL, "the thread cleanup leaves locks behind");
    HOST_CHECK_MSG(MenuReferences == 0, "a thread that dies measuring a menu item keeps %ld menu references", (long)MenuReferences);
    HOST_CHECK(WindowReferences == 0);
    HOST_CHECK_MSG(TextFrees == 1, "a thread that dies measuring a menu item leaks the copy of its text");
}

BOOL W32kKGetTextExtent(HDC Dc, PCWSTR String, INT Count, PSIZE Size)
{
    UNREFERENCED_PARAMETER(Dc);
    UNREFERENCED_PARAMETER(String);
    Size->cx = Count * 8;
    Size->cy = 16;
    return TRUE;
}

int main(void)
{
    Setup();
    TestReturningMeasure();
    TestThreadDeathInMeasure();
    return HOST_CHECK_DONE();
}
