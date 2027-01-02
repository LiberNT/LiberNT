/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies answering WM_NCHITTEST for a mouse message releases the message and the input queue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/mouse.c"
#include <hostrt.h>
#include "session.h"
#include <setjmp.h>

W32K_DECLARE_SESSION_PART(W32kInputSession);

static const PCW32K_SESSION_PART HostBaseParts[] = { &W32kInputSessionPart };

static LONG LockDepth;
static LONG References;
static ULONG HitTests;
static ULONG EntryFrees;
static BOOLEAN DieInHitTest;
static jmp_buf ThreadDeath;

static W32K_THREAD Thread;
static W32K_QUEUE Queue;
static W32K_WINDOW Window;
static PW32K_INPUT_QUEUE Input;
static W32K_INPUT_MESSAGE Entry;

#define WINDOW_HANDLE ((HWND)(ULONG_PTR)0x10020)

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }
BOOLEAN W32kWindowAlive(PW32K_WINDOW Target) { return Target == &Window; }
BOOLEAN W32kIsWindowShown(PW32K_WINDOW Target) { HOST_CHECK(Target == &Window); return TRUE; }
PW32K_WINDOW W32kValidateWindow(HWND Handle) { return Handle == WINDOW_HANDLE ? &Window : NULL; }
VOID W32kScreenToClientPoint(PW32K_WINDOW Target, PPOINT Point) { (VOID)Target; (VOID)Point; }

VOID W32kFreeInputMessage(PW32K_INPUT_MESSAGE Target)
{
    HOST_CHECK(Target == &Entry);
    HOST_CHECK_MSG(!Target->Busy, "a busy mouse message is freed");
    RemoveEntryList(&Target->Link);
    InitializeListHead(&Target->Link);
    EntryFrees++;
}

VOID NTAPI W32kReferenceUserObject(PVOID Object)
{
    HOST_CHECK(Object == &Window);
    References++;
}

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    HOST_CHECK(Object == &Window);
    HOST_CHECK_MSG(References > 0, "the window is dereferenced below zero");
    References--;
}

LRESULT W32kSendMessage(PW32K_WINDOW Target, UINT Message, WPARAM WParam, LPARAM LParam, BOOLEAN KernelLParam)
{
    (VOID)WParam; (VOID)LParam;
    HOST_CHECK(Target == &Window && !KernelLParam);
    if (Message == WM_SETCURSOR)
        return TRUE;
    HOST_CHECK(Message == WM_NCHITTEST);
    HOST_CHECK_MSG(Entry.Busy, "the mouse message is not busy during WM_NCHITTEST");
    HOST_CHECK_MSG(Input->Locks == 1, "the input queue is not locked during WM_NCHITTEST");
    HitTests++;
    if (DieInHitTest)
    {
        DieInHitTest = FALSE;
        longjmp(ThreadDeath, 1);
    }
    return HTCLIENT;
}

static VOID ResetEntry(VOID)
{
    RtlZeroMemory(&Entry, sizeof(Entry));
    Entry.Thread = &Thread;
    Entry.WakeBit = QS_MOUSEMOVE;
    Entry.Message.hwnd = WINDOW_HANDLE;
    Entry.Message.message = WM_MOUSEMOVE;
    Entry.Message.pt.x = 30;
    Entry.Message.pt.y = 40;
    InsertTailList(&Input->Messages, &Entry.Link);
}

static VOID TestReturningHitTest(VOID)
{
    ResetEntry();
    W32kEnterUserExclusive();
    HOST_CHECK(W32kTranslateMouseInput(&Queue, &Entry));
    W32kLeaveUser();
    HOST_CHECK(HitTests == 1);
    HOST_CHECK(Entry.Translated && !Entry.Busy);
    HOST_CHECK(EntryFrees == 0);
    HOST_CHECK(Input->Locks == 0);
    HOST_CHECK(References == 0);
    HOST_CHECK(Thread.PoolLocks == NULL);
    RemoveEntryList(&Entry.Link);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID TranslateBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    W32kTranslateMouseInput(&Queue, &Entry);
    HOST_CHECK_MSG(FALSE, "the mouse translation returned from a dead thread");
}

static VOID TestThreadDeathInHitTest(VOID)
{
    ResetEntry();
    HitTests = 0;
    DieInHitTest = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        TranslateBelowPad();
    HOST_CHECK(!DieInHitTest);
    HOST_CHECK(HitTests == 1);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.ThreadLocks == NULL && Thread.PoolLocks == NULL, "the thread cleanup leaves locks behind");
    HOST_CHECK_MSG(!Entry.Busy, "a thread that dies answering WM_NCHITTEST leaves its mouse message busy, so it is never freed");
    HOST_CHECK_MSG(Input->Locks == 0, "a thread that dies answering WM_NCHITTEST keeps %ld input queue locks", (long)Input->Locks);
    HOST_CHECK(References == 0);
    HOST_CHECK(EntryFrees == 0);
}

int main(void)
{
    HostSessionState.UserState = HOST_SESSION_AREA(HostBaseParts);
    Input = ExAllocatePoolZero(PagedPool, sizeof(*Input), 'tsoH');
    HOST_CHECK(Input != NULL);
    Input->Threads = 1;
    InitializeListHead(&Input->Messages);
    Queue.Thread = &Thread;
    Queue.Input = Input;
    Window.Header.Handle = (HANDLE)WINDOW_HANDLE;
    Window.Thread = &Thread;
    Window.Style = WS_POPUP;

    TestReturningHitTest();
    TestThreadDeathInHitTest();
    return HOST_CHECK_DONE();
}
