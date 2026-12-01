/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * PURPOSE:          Session stuff
 * FILE:             win32ss/user/ntuser/session.c
 * PROGRAMER:        Gunnar
 */

#include <win32k.h>
#include <internal/exwin32reg.h>

/* GLOBALS *******************************************************************/

PRTL_ATOM_TABLE gAtomTable = NULL;
static PUSER_SESSION gpUserSessions = NULL;
PUSER_SESSION gpDisplaySession = NULL;
BOOLEAN gbConsoleSession = FALSE;

/* FUNCTIONS *******************************************************************/

NTSTATUS FASTCALL
InitSessionImpl(VOID)
{
   return RtlCreateAtomTable(37, &gAtomTable);
}

PUSER_SESSION FASTCALL
UserFindSession(ULONG SessionId)
{
    PUSER_SESSION Session;

    for (Session = ReadPointerAcquire((PVOID volatile *)&gpUserSessions); Session; Session = Session->Next)
    {
        if (Session->SessionId == SessionId)
            return Session;
    }
    return NULL;
}

PUSER_SESSION FASTCALL
UserGetProcessSession(PEPROCESS Process)
{
    ULONG SessionId = PsGetProcessSessionIdEx(Process);

    if (SessionId == (ULONG)-1)
        return ReadPointerAcquire((PVOID volatile *)&gpDisplaySession);
    return UserFindSession(SessionId);
}

PUSER_SESSION FASTCALL
UserGetCurrentSession(VOID)
{
    return UserGetProcessSession(PsGetCurrentProcess());
}

HWND FASTCALL
UserGetSasWindow(VOID)
{
    PUSER_SESSION Session = UserGetCurrentSession();

    return Session ? Session->SasWindow : NULL;
}

BOOL FASTCALL
UserPostMessageToSas(
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    HWND SasWindow = UserGetSasWindow();

    return SasWindow ? UserPostMessage(SasWindow, Msg, wParam, lParam) : FALSE;
}

NTSTATUS FASTCALL
UserCreateSession(ULONG SessionId, PUSER_SESSION *Session)
{
    PUSER_SESSION NewSession;
    PEX_WIN32_REGISTRY Registry;
    NTSTATUS Status;

    ASSERT(UserIsEnteredExclusive());

    NewSession = UserFindSession(SessionId);
    if (NewSession)
    {
        *Session = NewSession;
        return STATUS_SUCCESS;
    }

    Status = ExReferenceCurrentWin32Registry(&Registry);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Registry != NULL);
    if (Registry == NULL)
        return STATUS_NOT_FOUND;

    NewSession = ExAllocatePoolZero(NonPagedPool, sizeof(*NewSession), TAG_SESSION);
    if (!NewSession)
    {
        ExDereferenceWin32Registry(Registry);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    NewSession->SessionId = SessionId;
    KeInitializeSpinLock(&NewSession->DesktopThreadLock);
    NewSession->Win32Registry = Registry;
    KeInitializeEvent(&NewSession->DesktopThreadStarted, SynchronizationEvent, FALSE);
    InitializeListHead(&NewSession->DesktopsToDestroy);
    KeInitializeGuardedMutex(&NewSession->StationAdmissionLock);
    KeInitializeEvent(&NewSession->InteractiveStartupIdle, NotificationEvent, TRUE);
    NewSession->Next = gpUserSessions;
    WritePointerRelease((PVOID volatile *)&gpUserSessions, NewSession);
    *Session = NewSession;
    return STATUS_SUCCESS;
}

BOOLEAN FASTCALL
UserDetachNextInteractive(
    _Inout_ PUSER_INTERACTIVE_RELEASE Release)
{
    PUSER_SESSION Session;

    ASSERT(UserIsEnteredExclusive());
    for (Session = ReadPointerAcquire((PVOID volatile *)&gpUserSessions); Session; Session = Session->Next)
    {
        if (Session->InputWindowStation == NULL)
            continue;
#if DBG
        DbgPrint("WIN32K: session %lu ended with its interactive window station attached\n", Session->SessionId);
        UserTestStationSignal(L"LiberNTStationFallback", Session->SessionId, TRUE);
#endif
        IntDetachInteractiveState(Session, TRUE, Release);
        ASSERT(Session->InputWindowStation == NULL && Session->DesktopSwitchEvent == NULL);
        return TRUE;
    }
    return FALSE;
}

VOID FASTCALL
UserBeginSessionsEnd(VOID)
{
    PUSER_SESSION Session;

    ASSERT(UserIsEnteredExclusive());
    for (Session = ReadPointerAcquire((PVOID volatile *)&gpUserSessions); Session; Session = Session->Next)
        Session->Ending = TRUE;
}

VOID FASTCALL
UserReleaseSessions(VOID)
{
    PUSER_SESSION Session;

    for (Session = ReadPointerAcquire((PVOID volatile *)&gpUserSessions); Session; Session = Session->Next)
    {
        ASSERT(Session->Ending);
        ASSERT(Session->InputWindowStation == NULL && Session->InputWindowStationHandle == NULL);
        ASSERT(Session->DesktopSwitchEvent == NULL && Session->DesktopSwitchEventHandle == NULL);
        ResetCsrApiPort(Session);
        ResetCsrProcess(Session);
        if (Session->Win32Registry != NULL)
        {
            ExDereferenceWin32Registry(Session->Win32Registry);
            Session->Win32Registry = NULL;
        }
        if (Session->DesktopSwitchEvent)
        {
            ObDereferenceObject(Session->DesktopSwitchEvent);
            Session->DesktopSwitchEvent = NULL;
            Session->DesktopSwitchEventHandle = NULL;
        }
        if (Session->WinStaDir)
        {
            ZwClose(Session->WinStaDir);
            Session->WinStaDir = NULL;
        }
    }
}

VOID FASTCALL
FreeSessionImpl(VOID)
{
    PUSER_SESSION Session;

    WritePointerRelease((PVOID volatile *)&gpDisplaySession, NULL);
    while ((Session = gpUserSessions) != NULL)
    {
        ASSERT(Session->Ending);
        ASSERT(Session->CsrProcess == NULL && Session->CsrApiPort == NULL);
        ASSERT(Session->WinStaDir == NULL && Session->DesktopSwitchEvent == NULL);
        ASSERT(Session->InputWindowStation == NULL);
        WritePointerRelease((PVOID volatile *)&gpUserSessions, Session->Next);
        RtlFreeUnicodeString(&Session->WinStaDirName);
        ExFreePoolWithTag(Session, TAG_SESSION);
    }
    if (gAtomTable)
    {
        RtlDestroyAtomTable(gAtomTable);
        gAtomTable = NULL;
    }
}

PUNICODE_STRING FASTCALL
UserGetWinStaDirName(PEPROCESS Process)
{
    static UNICODE_STRING EmptyName = RTL_CONSTANT_STRING(L"");
    PUSER_SESSION Session = UserGetProcessSession(Process);

    if (!Session)
        Session = ReadPointerAcquire((PVOID volatile *)&gpDisplaySession);
    return Session ? &Session->WinStaDirName : &EmptyName;
}

PWINSTATION_OBJECT FASTCALL
UserGetInputWindowStation(PEPROCESS Process)
{
    PUSER_SESSION Session = UserGetProcessSession(Process);

    return Session ? Session->InputWindowStation : NULL;
}

PWINSTATION_OBJECT FASTCALL
UserGetDisplayInputWindowStation(VOID)
{
    PUSER_SESSION Session = ReadPointerAcquire((PVOID volatile *)&gpDisplaySession);

    return Session ? Session->InputWindowStation : NULL;
}

BOOLEAN FASTCALL
UserIsCsrProcess(PEPROCESS Process)
{
    PUSER_SESSION Session;

    for (Session = ReadPointerAcquire((PVOID volatile *)&gpUserSessions); Session; Session = Session->Next)
    {
        if (Session->CsrProcess == Process)
            return TRUE;
    }
    return FALSE;
}

PUSER_SESSION FASTCALL
UserGetDesktopThreadSession(PTHREADINFO pti)
{
    PUSER_SESSION Session;

    if (!pti)
        return NULL;
    for (Session = ReadPointerAcquire((PVOID volatile *)&gpUserSessions); Session; Session = Session->Next)
    {
        if (Session->DesktopThread == pti)
            return Session;
    }
    return NULL;
}

BOOLEAN FASTCALL
UserIsDesktopThread(PTHREADINFO pti)
{
    return UserGetDesktopThreadSession(pti) != NULL;
}

PTHREADINFO FASTCALL
UserGetDesktopThread(VOID)
{
    PUSER_SESSION Session = UserGetCurrentSession();

    return Session ? Session->DesktopThread : NULL;
}

VOID FASTCALL
UserSetDesktopThread(PUSER_SESSION Session, PTHREADINFO pti)
{
    KIRQL OldIrql;

    ASSERT(pti == NULL || pti == PsGetCurrentThreadWin32Thread());
    KeAcquireSpinLock(&Session->DesktopThreadLock, &OldIrql);
    ASSERT((Session->DesktopThread == NULL) != (pti == NULL));
    WritePointerRelease((PVOID volatile *)&Session->DesktopThread, pti);
    KeReleaseSpinLock(&Session->DesktopThreadLock, OldIrql);
}

VOID FASTCALL
UserWakeDesktopThread(PUSER_SESSION Session)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Session->DesktopThreadLock, &OldIrql);
    if (Session->DesktopThread != NULL)
        KeSetEvent(Session->DesktopThread->pEventQueueServer, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&Session->DesktopThreadLock, OldIrql);
}

BOOLEAN FASTCALL
UserIsLogonProcess(HANDLE ProcessId)
{
    PUSER_SESSION Session;

    if (!ProcessId)
        return FALSE;
    for (Session = ReadPointerAcquire((PVOID volatile *)&gpUserSessions); Session; Session = Session->Next)
    {
        if (Session->LogonPid == ProcessId)
            return TRUE;
    }
    return FALSE;
}

