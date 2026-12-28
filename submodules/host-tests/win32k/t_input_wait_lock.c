/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A wait for input that ends the start pointer of a program owns the USER lock
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "subsystems/win/win32k/user/ntuser/simplecall.c"
#include <hostrt.h>

extern DWORD gtimeStartCursorHide;

static SERVERINFO Server;
PSERVERINFO gpsi = &Server;
PPROCESSINFO gppiList;
PTHREADINFO gptiForeground;
static PROCESSINFO Process;
static THREADINFO Thread;
static CLIENTINFO Client;
static USER_MESSAGE_QUEUE Queue;
static CLIENTTHREADINFO ClientThread;
static KEVENT Input;
static CURICON_OBJECT Arrow, Starting;
static ULONG Shared, Exclusive, Changes;

VOID FASTCALL UserEnterShared(VOID) { ++Shared; }
VOID FASTCALL UserEnterExclusive(VOID) { ++Exclusive; }
VOID FASTCALL UserLeave(VOID)
{
    HOST_CHECK(Shared + Exclusive == 1);
    Shared = Exclusive = 0;
}
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return Exclusive != 0; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return &Process; }
PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return &Thread; }
HDC FASTCALL IntGetScreenDC(VOID) { return (HDC)1; }
ULONGLONG APIENTRY EngGetTickCount(VOID) { return 1000; }
LONG NTAPI KeSetEvent(PKEVENT Event, KPRIORITY Increment, BOOLEAN Wait) { return 0; }
VOID NTAPI KeClearEvent(PKEVENT Event) { }

VOID FASTCALL UserReferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &Arrow);
    HOST_CHECK_MSG(UserIsEnteredExclusive(), "the pointer changed without the exclusive USER lock");
    ++Changes;
}

BOOL FASTCALL UserDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &Starting && UserIsEnteredExclusive());
    return FALSE;
}

ULONG APIENTRY GreSetPointerShape(HDC Dc, HBITMAP Mask, HBITMAP Color, LONG HotX, LONG HotY, LONG X, LONG Y, FLONG Flags)
{
    return 0;
}

VOID IntCompositionPointerChanged(VOID) { HOST_CHECK(UserIsEnteredExclusive()); }

int main(void)
{
    ULONG Round;

    Thread.pClientInfo = &Client;
    Thread.MessageQueue = &Queue;
    Thread.pcti = &ClientThread;
    Thread.pEventQueueServer = &Input;
    Thread.hEventQueueClient = (HANDLE)0x44;
    Thread.ppi = &Process;
    gppiList = &Process;
    gpqCursor = &Queue;
    Queue.CursorObject = SYSTEMCUR(ARROW) = &Arrow;
    SYSTEMCUR(APPSTARTING) = &Starting;

    for (Round = 0; Round < 2; ++Round)
    {
        /* The first wait of a starting program gives the pointer back, the next one finds nothing to do. */
        if (!Round)
        {
            IntGetSysCursorInfo()->CurrentCursorObject = &Starting;
            Process.W32PF_flags = W32PF_STARTGLASS;
            gtimeStartCursorHide = 1;
        }
        HOST_CHECK(NtUserCallOneParam(MAKELONG(QS_ALLINPUT, 0), ONEPARAM_ROUTINE_GETINPUTEVENT) == 0x44);
        HOST_CHECK(IntGetSysCursorInfo()->CurrentCursorObject == &Arrow && Changes == 1);
        HOST_CHECK(!(Process.W32PF_flags & W32PF_STARTGLASS) && !gtimeStartCursorHide);
        HOST_CHECK(ClientThread.fsWakeMask == QS_ALLINPUT && !Shared && !Exclusive);
    }
    return HOST_CHECK_DONE();
}
