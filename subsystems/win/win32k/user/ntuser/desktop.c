/*
 *  COPYRIGHT:        See COPYING in the top level directory
 *  PROJECT:          ReactOS Win32k subsystem
 *  PURPOSE:          Desktops
 *  FILE:             subsystems/win32/win32k/ntuser/desktop.c
 *  PROGRAMMER:       Casper S. Hornstrup (chorns@users.sourceforge.net)
 */

/* INCLUDES ******************************************************************/

#include <win32k.h>
#include <internal/exwin32reg.h>
#include <libernt/buildstamp.h>
#include <ndk/inbvfuncs.h>
DBG_DEFAULT_CHANNEL(UserDesktop);


static NTSTATUS
UserInitializeDesktop(PDESKTOP pdesk, PUNICODE_STRING DesktopName, PWINSTATION_OBJECT pwinsta);

static NTSTATUS
IntMapDesktopView(IN PDESKTOP pdesk);

static NTSTATUS
IntUnmapDesktopView(IN PDESKTOP pdesk);

static VOID
IntFreeDesktopHeap(IN PDESKTOP pdesk);

/* GLOBALS *******************************************************************/

/* These can be changed via registry settings.
 * Default values (interactive desktop / non-interactive desktop):
 * Windows 2003 x86: 3 MB / 512 KB (Disconnect: 64 KB, Winlogon: 128 KB)
 * Windows 7 x86: 12 MB / 512 KB
 * Windows 7 x64: 20 MB / 768 KB
 * Windows 10 x64: 20 MB / 4 MB
 * See:
 * - https://dbmentors.blogspot.com/2011/09/desktop-heap-overview.html
 * - https://www.ibm.com/support/pages/using-microsoft-desktop-heap-monitor-dheapmon-determine-desktop-heap-space-and-troubleshoot-filenet-p8-and-image-services-issues
 * - https://www.betaarchive.com/wiki/index.php?title=Microsoft_KB_Archive/184802
 * - https://kb.firedaemon.com/support/solutions/articles/4000086192-windows-service-quota-limits-and-desktop-heap-exhaustion
 * - https://learn.microsoft.com/en-us/troubleshoot/windows-server/performance/desktop-heap-limitation-out-of-memory
 */
#ifdef _WIN64
DWORD gdwDesktopSectionSize = 20 * 1024; // 20 MB (Windows 7 style)
#else
DWORD gdwDesktopSectionSize = 3 * 1024; // 3 MB (Windows 2003 style)
#endif
DWORD gdwNOIOSectionSize    = 128;
DWORD gdwWinlogonSectionSize = 128;

/* Currently active desktop */
PDESKTOP gpdeskInputDesktop = NULL;
HDC ScreenDeviceContext = NULL;
HCURSOR gDesktopCursor = NULL;

/* OBJECT CALLBACKS **********************************************************/

#if DBG
static PDESKTOP IntTestRetainedDesktop;

static
VOID
IntTestDesktopConstructPause(
    _In_ PDESKTOP Desktop)
{
    USER_TEST_PAUSE Pause;

    if (!UserTestStationPausePrepare(L"LiberNTDesktopConstructPause", Desktop->dwSessionId, &Pause))
        return;
    UserLeave();
    UserTestStationPauseWait(&Pause);
    UserEnterExclusive();
    UserTestStationPauseClose(&Pause);
}

static
VOID
IntTestRetainFailedDesktop(
    _In_ PDESKTOP Desktop)
{
    if (IntTestRetainedDesktop == NULL && UserTestStationHook(L"LiberNTDesktopRetainFailed", Desktop->dwSessionId))
    {
        ObReferenceObject(Desktop);
        IntTestRetainedDesktop = Desktop;
    }
}

static
VOID
IntTestReleaseRetainedDesktop(VOID)
{
    PDESKTOP Desktop = IntTestRetainedDesktop;

    if (Desktop != NULL && UserTestStationHook(L"LiberNTDesktopReleaseRetained", Desktop->dwSessionId))
    {
        IntTestRetainedDesktop = NULL;
        ObDereferenceObject(Desktop);
    }
}
#else
#define IntTestDesktopConstructPause(Desktop) ((VOID)0)
#define IntTestRetainFailedDesktop(Desktop) ((VOID)0)
#define IntTestReleaseRetainedDesktop() ((VOID)0)
#endif

typedef struct _DESKTOP_CREATE_CONTEXT
{
    BOOLEAN Created;
    PDESKTOP Desktop;
    EX_WIN32_PIN Pin;
} DESKTOP_CREATE_CONTEXT, *PDESKTOP_CREATE_CONTEXT;

static
NTSTATUS
IntPrepareDesktopRecord(
    _Out_ PEX_WIN32_RECORD *Record,
    _Out_ PEX_WIN32_PIN Pin)
{
    return ExPrepareWin32SessionRecord(ExWin32Desktop, Record, Pin);
}

static NTSTATUS
IntReferenceDesktopByName(
    _In_ PWINSTATION_OBJECT WinStaObject,
    _In_ PCUNICODE_STRING Name,
    _In_ BOOLEAN CaseInsensitive,
    _In_ BOOLEAN Create,
    _Out_ PDESKTOP *Found)
{
    PLIST_ENTRY NextEntry;
    PDESKTOP Desktop;
    UNICODE_STRING DesktopName;
    NTSTATUS Status = STATUS_SUCCESS;

    *Found = NULL;
    UserEnterExclusive();
    for (NextEntry = WinStaObject->DesktopListHead.Flink;
         NextEntry != &WinStaObject->DesktopListHead;
         NextEntry = NextEntry->Flink)
    {
        Desktop = CONTAINING_RECORD(NextEntry, DESKTOP, ListEntry);
        ASSERT(Desktop->pDeskInfo != NULL);
        ASSERT(!(Desktop->dwDTFlags & DF_DYING));
        RtlInitUnicodeString(&DesktopName, Desktop->pDeskInfo->szDesktopName);
        if (!RtlEqualUnicodeString(Name, &DesktopName, CaseInsensitive))
            continue;
        if (ExQueryWin32ObjectLife(Desktop) != ExWin32LifeReady)
        {
            if (Create)
            {
                Status = STATUS_OBJECT_NAME_COLLISION;
                break;
            }
            continue;
        }
        if (ObReferenceObjectSafe(Desktop))
        {
            ASSERT(Desktop->rpwinstaParent == WinStaObject);
            *Found = Desktop;
            break;
        }
    }
    UserLeave();
    return Status;
}

NTSTATUS
APIENTRY
IntDesktopObjectParse(IN PVOID ParseObject,
                      IN PVOID ObjectType,
                      IN OUT PACCESS_STATE AccessState,
                      IN KPROCESSOR_MODE AccessMode,
                      IN ULONG Attributes,
                      IN OUT PUNICODE_STRING CompleteName,
                      IN OUT PUNICODE_STRING RemainingName,
                      IN OUT PVOID Context OPTIONAL,
                      IN PSECURITY_QUALITY_OF_SERVICE SecurityQos OPTIONAL,
                      OUT PVOID *Object)
{
    NTSTATUS Status, AccessStatus;
    PDESKTOP Desktop;
    OBJECT_ATTRIBUTES ObjectAttributes;
    PWINSTATION_OBJECT WinStaObject = (PWINSTATION_OBJECT)ParseObject;
    PDESKTOP_CREATE_CONTEXT CreateContext = Context;
    PEX_WIN32_RECORD Record;

    if (CreateContext)
    {
        CreateContext->Created = FALSE;
        CreateContext->Desktop = NULL;
    }

    Status = IntReferenceDesktopByName(WinStaObject, RemainingName, (Attributes & OBJ_CASE_INSENSITIVE) != 0,
                                       Context != NULL, &Desktop);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Desktop)
    {
        /* We found a match. Did this come from a create? */
        if (Context)
        {
            /* Unless OPEN_IF was given, fail with an error */
            if (!(Attributes & OBJ_OPENIF))
            {
                ObDereferenceObject(Desktop);
                /* Name collision */
                return STATUS_OBJECT_NAME_COLLISION;
            }
            else
            {
                /* Otherwise, return with a warning only */
                Status = STATUS_OBJECT_NAME_EXISTS;
            }
        }
        else
        {
            /* This was a real open, so this is OK */
            Status = STATUS_SUCCESS;
        }

        AccessStatus = IntCheckParsedObjectAccess(Desktop, ExDesktopObjectType, AccessState, AccessMode);
        if (!NT_SUCCESS(AccessStatus))
        {
            ObDereferenceObject(Desktop);
            return AccessStatus;
        }

        *Object = Desktop;
        return Status;
    }

    /* If we got here but this isn't a create, just fail */
    if (!Context) return STATUS_OBJECT_NAME_NOT_FOUND;

    Status = IntPrepareDesktopRecord(&Record, &CreateContext->Pin);
    if (!NT_SUCCESS(Status))
        return Status;

    /* Create the desktop object */
    InitializeObjectAttributes(&ObjectAttributes, RemainingName, 0, NULL, NULL);
    Status = ObCreateObject(KernelMode,
                            ExDesktopObjectType,
                            &ObjectAttributes,
                            KernelMode,
                            NULL,
                            sizeof(DESKTOP),
                            0,
                            0,
                            (PVOID*)&Desktop);
    if (!NT_SUCCESS(Status))
    {
        ExReleasePreparedWin32Record(Record);
        return Status;
    }
    RtlZeroMemory(Desktop, sizeof(DESKTOP));

    /* Assign the session ID to the desktop; a body whose bind fails is still deleted in its session */
    Desktop->dwSessionId = PsGetCurrentProcessSessionId(); // gSessionId
    ASSERT(Desktop->dwSessionId == WinStaObject->dwSessionId);

    /* A registry that closed since the record was prepared refuses the bind */
    Status = ExBindWin32Record(Record, Desktop);
    ASSERT(Status == STATUS_SUCCESS || Status == STATUS_PROCESS_IS_TERMINATING);
    if (!NT_SUCCESS(Status))
    {
        ExSetWin32ObjectLife(Desktop, ExWin32LifeFailed);
        ObDereferenceObject(Desktop);
        return Status;
    }

    /* Assign security to the desktop we have created */
    if (UserTestStationHook(L"LiberNTDesktopSecurityFail", Desktop->dwSessionId))
        Status = STATUS_ACCESS_DENIED;
    else
        Status = IntAssignDesktopSecurityOnParse(WinStaObject, Desktop, AccessState);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Desktop);
        return Status;
    }

    /* Initialize the desktop */
    Status = UserInitializeDesktop(Desktop, RemainingName, WinStaObject);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Desktop);
        return Status;
    }

    /* Set the desktop object and return success */
    IntTestRetainFailedDesktop(Desktop);
    ObReferenceObject(Desktop);
    CreateContext->Desktop = Desktop;
    CreateContext->Created = TRUE;
    *Object = Desktop;
    return STATUS_SUCCESS;
}

/* A retired desktop is linked through its own ListEntry, which left the station list when it was marked dying */
static VOID
IntUnlinkDesktop(_Inout_ PDESKTOP pdesk)
{
    ASSERT(UserIsEnteredExclusive());
    ASSERT(pdesk->ListEntry.Flink != NULL && pdesk->ListEntry.Blink != NULL);
    RemoveEntryList(&pdesk->ListEntry);
    pdesk->ListEntry.Flink = pdesk->ListEntry.Blink = NULL;
}

#if DBG
static BOOLEAN
IntIsExitTestDesktop(_In_ PDESKTOP pdesk)
{
    static const WCHAR Prefix[] = L"LntRetirePauseExit";

    return pdesk->pDeskInfo != NULL &&
           _wcsnicmp(pdesk->pDeskInfo->szDesktopName, Prefix, ARRAYSIZE(Prefix) - 1) == 0;
}
#endif

static BOOLEAN
IntDesktopHasRoots(_In_ PDESKTOP pdesk)
{
    return pdesk->spwndMessage != NULL || (pdesk->pDeskInfo != NULL && pdesk->pDeskInfo->spwnd != NULL);
}

VOID FASTCALL
IntWakeDesktopDestroy(_In_ PDESKTOP pdesk)
{
    PUSER_SESSION Session;

    ASSERT(UserIsEnteredExclusive());
    if (!(pdesk->dwDTFlags & DF_DYING) || pdesk->ListEntry.Flink == NULL)
        return;
    Session = UserFindSession(pdesk->dwSessionId);
    if (Session != NULL && Session->DesktopThread != NULL)
        UserWakeDesktopThread(Session);
}

/* Moves a desktop from its station to the session's destroy queue, which owns its roots from then on */
static VOID
IntRetireDesktopLocked(_Inout_ PDESKTOP pdesk)
{
    PUSER_SESSION Session;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(!(pdesk->dwDTFlags & DF_DYING));
    pdesk->dwDTFlags |= DF_DYING;
    /* DESKTOP_RESOURCE_LINK is station membership only; the destroy queue reuses ListEntry without it */
    if (ExQueryWin32Resources(pdesk) & DESKTOP_RESOURCE_LINK)
    {
        IntUnlinkDesktop(pdesk);
        ExClearWin32Resource(pdesk, DESKTOP_RESOURCE_LINK);
    }
    ASSERT(pdesk->ListEntry.Flink == NULL);
    if (!IntDesktopHasRoots(pdesk))
    {
#if DBG
        Session = UserFindSession(pdesk->dwSessionId);
        if (Session != NULL && Session->DesktopCleanup == USER_DESKTOP_CLEANUP_COMPLETE && IntIsExitTestDesktop(pdesk))
            UserTestStationSignal(L"LiberNTDesktopRetiredAfterExit", pdesk->dwSessionId, TRUE);
#endif
        return;
    }

    Session = UserFindSession(pdesk->dwSessionId);
    ASSERT(Session != NULL && Session->DesktopCleanup != USER_DESKTOP_CLEANUP_COMPLETE);
    if (Session == NULL)
        return;
    if (Session->DesktopCleanup == USER_DESKTOP_CLEANUP_COMPLETE)
        ERR("Desktop %p is retired with roots after its session's desktop thread completed its exit\n", pdesk);
    ObReferenceObject(pdesk);
    InsertTailList(&Session->DesktopsToDestroy, &pdesk->ListEntry);
#if DBG
    if (Session->DesktopCleanup == USER_DESKTOP_CLEANUP_IN_PROGRESS && IntIsExitTestDesktop(pdesk))
        UserTestStationSignal(L"LiberNTDesktopQueuedInExit", pdesk->dwSessionId, TRUE);
#endif
    if (Session->DesktopThread != NULL)
        UserWakeDesktopThread(Session);
}

static VOID
IntQueueDesktopDestroy(_In_ PDESKTOP pdesk)
{
    UserEnterExclusive();
    /* An open that won the race since the last charge went away keeps the desktop */
    if (*(volatile LONG_PTR *)&OBJECT_TO_OBJECT_HEADER(pdesk)->HandleCount == 0 &&
        !(pdesk->dwDTFlags & DF_DYING))
    {
        IntRetireDesktopLocked(pdesk);
    }
    UserLeave();
}

/* Called by co_UserFreeWindow at the end of every window's kernel cleanup, while its own reference still pins the window */
VOID FASTCALL
IntDesktopRootFreed(_In_ PWND pwnd)
{
    PDESKTOP pdesk = pwnd->head.rpdesk;
    PWND *Slot;

    ASSERT(UserIsEnteredExclusive());
    if (pdesk == NULL)
        return;
    if (pdesk->pDeskInfo != NULL && pdesk->pDeskInfo->spwnd == pwnd)
        Slot = &pdesk->pDeskInfo->spwnd;
    else if (pdesk->spwndMessage == pwnd)
        Slot = &pdesk->spwndMessage;
    else
        return;

    *Slot = NULL;
    if (Slot == &pdesk->spwndMessage)
    {
        if (ExQueryWin32Resources(pdesk) & DESKTOP_RESOURCE_MESSAGE)
            ExClearWin32Resource(pdesk, DESKTOP_RESOURCE_MESSAGE);
    }
    else if (ExQueryWin32Resources(pdesk) & DESKTOP_RESOURCE_WINDOW)
    {
        ExClearWin32Resource(pdesk, DESKTOP_RESOURCE_WINDOW);
    }
    if (pdesk->DesktopWindow == UserHMGetHandle(pwnd))
        pdesk->DesktopWindow = NULL;
    UserDereferenceObject(pwnd);

    /* The last root of a queued desktop ends its queue entry, wherever that root's destroy completed */
    if ((pdesk->dwDTFlags & DF_DYING) && pdesk->ListEntry.Flink != NULL && !IntDesktopHasRoots(pdesk))
    {
        ASSERT(!(ExQueryWin32Resources(pdesk) & DESKTOP_RESOURCE_LINK));
        IntUnlinkDesktop(pdesk);
        ObDereferenceObjectDeferDelete(pdesk);
    }
}

#if DBG
typedef struct _DESKTOP_ROOT_HOLD
{
    PWND Window;
    USER_TEST_PAUSE Pause;
} DESKTOP_ROOT_HOLD, *PDESKTOP_ROOT_HOLD;

static VOID NTAPI
IntTestDesktopRootHoldThread(_In_ PVOID Context)
{
    PDESKTOP_ROOT_HOLD Hold = Context;
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -300000000LL;
    KeWaitForSingleObject(Hold->Pause.Release, Executive, KernelMode, FALSE, &Timeout);
    UserEnterExclusive();
    UserDereferenceObject(Hold->Window);
    UserLeave();
    UserTestStationPauseClose(&Hold->Pause);
    ExFreePoolWithTag(Hold, USERTAG_TRACKDESKTOP);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* Keeps a reference to a test desktop's desktop window across its destroy, on a thread of the desktop thread's process */
static VOID
IntTestHoldDesktopRoot(_In_ PDESKTOP pdesk, _In_ PWND pwnd)
{
    static const WCHAR Prefix[] = L"LntRetirePauseHold";
    PDESKTOP_ROOT_HOLD Hold;
    HANDLE Thread;

    ASSERT(UserIsEnteredExclusive());
    if (pdesk->pDeskInfo == NULL || pdesk->pDeskInfo->spwnd != pwnd ||
        _wcsnicmp(pdesk->pDeskInfo->szDesktopName, Prefix, ARRAYSIZE(Prefix) - 1) != 0)
    {
        return;
    }
    Hold = ExAllocatePoolZero(NonPagedPool, sizeof(*Hold), USERTAG_TRACKDESKTOP);
    if (Hold == NULL)
        return;
    if (!UserTestStationPausePrepare(L"LiberNTDesktopRootHold", pdesk->dwSessionId, &Hold->Pause))
    {
        ExFreePoolWithTag(Hold, USERTAG_TRACKDESKTOP);
        return;
    }
    UserReferenceObject(pwnd);
    Hold->Window = pwnd;
    if (!NT_SUCCESS(PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), NULL,
                                         IntTestDesktopRootHoldThread, Hold)))
    {
        UserDereferenceObject(pwnd);
        UserTestStationPauseClose(&Hold->Pause);
        ExFreePoolWithTag(Hold, USERTAG_TRACKDESKTOP);
        return;
    }
    ZwClose(Thread);
    KeSetEvent(Hold->Pause.Arrived, IO_NO_INCREMENT, FALSE);
}
#endif

/* Runs a root's destroy when this thread may; its completion is the slot being cleared by IntDesktopRootFreed */
static BOOLEAN
co_IntReleaseDesktopRoot(_In_ PDESKTOP pdesk, _Inout_ PWND *Slot)
{
    PWND pwnd = *Slot;
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    ASSERT(UserIsEnteredExclusive());
    if (pwnd == NULL)
        return TRUE;

    ASSERT(pwnd->head.rpdesk == pdesk);
    ASSERT(pwnd->head.pti == pti);
    if (pwnd->head.pti != pti)
        return FALSE;
    /* Another destroy of this window is still in charge unless its abandoned frame belongs to this exiting thread */
    if ((pwnd->state2 & WNDS2_INDESTROY) && !(pti->TIF_flags & TIF_INCLEANUP))
        return FALSE;

    UserReferenceObject(pwnd);
#if DBG
    IntTestHoldDesktopRoot(pdesk, pwnd);
#endif
    co_UserFreeWindow(pwnd, pti->ppi, pti, FALSE);
    UserDereferenceObject(pwnd);
    return *Slot != pwnd;
}

static BOOLEAN
co_IntReleaseDesktopRoots(_In_ PDESKTOP pdesk)
{
    BOOLEAN Done = TRUE;

    if (pdesk->pDeskInfo != NULL)
        Done = co_IntReleaseDesktopRoot(pdesk, &pdesk->pDeskInfo->spwnd);
    return co_IntReleaseDesktopRoot(pdesk, &pdesk->spwndMessage) && Done;
}

/* A desktop takes new threads and input only while it is live with both roots and its session's windows still have an owner */
static BOOLEAN
IntDesktopAcceptsThreads(_In_ PDESKTOP pdesk)
{
    PUSER_SESSION Session;

    ASSERT(UserIsEnteredExclusive());
    if ((pdesk->dwDTFlags & DF_DYING) || pdesk->pDeskInfo == NULL ||
        pdesk->pDeskInfo->spwnd == NULL || pdesk->spwndMessage == NULL)
    {
        return FALSE;
    }
    Session = UserFindSession(pdesk->dwSessionId);
    return Session != NULL && Session->DesktopCleanup == USER_DESKTOP_CLEANUP_NONE;
}

static BOOLEAN
IntDesktopBusy(_In_ PDESKTOP pdesk)
{
    return !IsListEmpty(&pdesk->PtiList) || pdesk == gpdeskInputDesktop;
}

static VOID
co_IntDestroyPendingDesktops(_In_ PUSER_SESSION Session)
{
    PLIST_ENTRY Entry;
    PDESKTOP pdesk;
    ULONG Count = 0, Index;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(Session->DesktopThread == PsGetCurrentThreadWin32Thread());

    for (Entry = Session->DesktopsToDestroy.Flink; Entry != &Session->DesktopsToDestroy; Entry = Entry->Flink)
        Count++;

    /* Each pass takes the head and moves it to the tail first, so no position is held while USER may be left */
    for (Index = 0; Index < Count && !IsListEmpty(&Session->DesktopsToDestroy); Index++)
    {
        Entry = Session->DesktopsToDestroy.Flink;
        pdesk = CONTAINING_RECORD(Entry, DESKTOP, ListEntry);
        ASSERT(pdesk->dwDTFlags & DF_DYING);
        RemoveEntryList(Entry);
        InsertTailList(&Session->DesktopsToDestroy, Entry);
        if (IntDesktopBusy(pdesk))
            continue;

        ASSERT(pdesk->pDeskInfo == NULL || pdesk->pDeskInfo->spwnd == NULL ||
               pdesk->pDeskInfo->spwnd->spwndChild == NULL);
        ObReferenceObject(pdesk);
        co_IntReleaseDesktopRoots(pdesk);
        ObDereferenceObject(pdesk);
    }
}

/* The exit is published before anything that can leave USER; the owner sweep and the final pass then own every root */
VOID FASTCALL
co_UserEndDesktopThread(_In_ PTHREADINFO pti)
{
    PUSER_SESSION Session = UserGetDesktopThreadSession(pti);

    ASSERT(UserIsEnteredExclusive());
    ASSERT(pti == PsGetCurrentThreadWin32Thread());
    if (Session == NULL)
        return;
    ASSERT(Session->DesktopCleanup == USER_DESKTOP_CLEANUP_NONE);
    Session->ExitingDesktopThread = pti;
    Session->DesktopCleanup = USER_DESKTOP_CLEANUP_IN_PROGRESS;
    UserSetDesktopThread(Session, NULL);
    ASSERT(Session->DesktopThread == NULL);
    if (gpdeskInputDesktop && gpdeskInputDesktop->dwSessionId == Session->SessionId)
        IntReleaseInputDesktop();
}

static PWND *
IntDesktopRootSlot(_In_ PWND pwnd)
{
    PDESKTOP pdesk = pwnd->head.rpdesk;

    if (pdesk == NULL)
        return NULL;
    if (pdesk->pDeskInfo != NULL && pdesk->pDeskInfo->spwnd == pwnd)
        return &pdesk->pDeskInfo->spwnd;
    if (pdesk->spwndMessage == pwnd)
        return &pdesk->spwndMessage;
    return NULL;
}

static VOID FASTCALL
IntCountOwnedRoot(PVOID Object, PVOID Context)
{
    if (IntDesktopRootSlot(Object) != NULL)
        (*(PULONG)Context)++;
}

static VOID FASTCALL
co_IntReleaseOwnedRoot(PVOID Object, PVOID Context)
{
    PWND pwnd = Object;
    PDESKTOP pdesk = pwnd->head.rpdesk;
    PWND *Slot;

    UNREFERENCED_PARAMETER(Context);
    Slot = IntDesktopRootSlot(pwnd);
    if (Slot == NULL)
        return;
    ObReferenceObject(pdesk);
    co_IntReleaseDesktopRoot(pdesk, Slot);
    ObDereferenceObject(pdesk);
}

/* Runs after the exiting desktop thread's owner sweep; the exit completes only once every root it owned has */
VOID FASTCALL
co_UserFinishDesktopThreadCleanup(_In_ PTHREADINFO pti)
{
    PUSER_SESSION Session = UserGetCurrentSession();
    PLIST_ENTRY Entry;
    PDESKTOP pdesk;
    ULONG Count = 0, Index, Remaining = 0;

    ASSERT(UserIsEnteredExclusive());
    if (Session == NULL || Session->ExitingDesktopThread != pti)
        return;
    ASSERT(Session->DesktopCleanup == USER_DESKTOP_CLEANUP_IN_PROGRESS);

    UserForEachOwnerObject(gHandleTable, pti, TYPE_WINDOW, co_IntReleaseOwnedRoot, NULL);

    for (Entry = Session->DesktopsToDestroy.Flink; Entry != &Session->DesktopsToDestroy; Entry = Entry->Flink)
        Count++;
    for (Index = 0; Index < Count && !IsListEmpty(&Session->DesktopsToDestroy); Index++)
    {
        Entry = Session->DesktopsToDestroy.Flink;
        pdesk = CONTAINING_RECORD(Entry, DESKTOP, ListEntry);
        RemoveEntryList(Entry);
        InsertTailList(&Session->DesktopsToDestroy, Entry);
        ObReferenceObject(pdesk);
        co_IntReleaseDesktopRoots(pdesk);
        ObDereferenceObject(pdesk);
    }

    /* No later pass owns these roots: one left here is an invariant failure, contained by keeping its entry pinned */
    UserForEachOwnerObject(gHandleTable, pti, TYPE_WINDOW, IntCountOwnedRoot, &Remaining);
    Session->ExitingDesktopThread = NULL;
    if (Remaining != 0 || !IsListEmpty(&Session->DesktopsToDestroy))
    {
        ERR("The desktop thread of session %lu exits with %lu owned desktop roots and %s queue left\n",
            Session->SessionId, Remaining, IsListEmpty(&Session->DesktopsToDestroy) ? "an empty" : "a non-empty");
        ASSERT(FALSE);
        return;
    }
    Session->DesktopCleanup = USER_DESKTOP_CLEANUP_COMPLETE;
#if DBG
    UserTestStationSignal(L"LiberNTDesktopExitAfter", Session->SessionId, TRUE);
#endif
}

#if DBG
/* Holds the exiting desktop thread before its owner sweep, with USER released, so a test can close a desktop during the exit */
VOID FASTCALL
UserTestPauseDesktopThreadExit(_In_ PTHREADINFO pti)
{
    PUSER_SESSION Session = UserGetCurrentSession();
    USER_TEST_PAUSE Pause;

    ASSERT(UserIsEnteredExclusive());
    if (Session == NULL || Session->ExitingDesktopThread != pti || gUserCrit.RecursionExclusive != 1)
        return;
    ASSERT(Session->DesktopCleanup == USER_DESKTOP_CLEANUP_IN_PROGRESS);
    if (!UserTestStationPausePrepare(L"LiberNTDesktopExitDuring", Session->SessionId, &Pause))
        return;
    UserLeave();
    UserTestStationPauseWait(&Pause);
    UserEnterExclusive();
    UserTestStationPauseClose(&Pause);
}

/* NtUserCloseDesktop closes the handle under one exclusive USER level, which the pause gives up while it waits */
static VOID
IntTestPauseDesktopClose(_In_ PDESKTOP pdesk)
{
    BOOLEAN Unlock = UserIsEnteredExclusive();

    if (!IntIsExitTestDesktop(pdesk) || (Unlock ? gUserCrit.RecursionExclusive != 1 : UserIsEntered()))
        return;
    if (Unlock)
        UserLeave();
    UserTestStationPause(L"LiberNTDesktopClosePause", pdesk->dwSessionId);
    if (Unlock)
        UserEnterExclusive();
}
#endif

NTSTATUS
FASTCALL
IntReferenceStationDesktops(
    _In_ PWINSTATION_OBJECT WinSta,
    _In_ ULONG Tag,
    _Outptr_result_maybenull_ PDESKTOP **Desktops,
    _Out_ PULONG Count)
{
    PLIST_ENTRY Entry;
    PDESKTOP Desktop, *Array;
    ULONG Listed = 0, Referenced = 0;

    *Desktops = NULL;
    *Count = 0;

    UserEnterShared();
    for (Entry = WinSta->DesktopListHead.Flink; Entry != &WinSta->DesktopListHead; Entry = Entry->Flink)
        Listed++;
    if (Listed == 0)
    {
        UserLeave();
        return STATUS_SUCCESS;
    }

    Array = ExAllocatePoolWithTag(PagedPool, Listed * sizeof(PDESKTOP), Tag);
    if (Array == NULL)
    {
        UserLeave();
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    for (Entry = WinSta->DesktopListHead.Flink; Entry != &WinSta->DesktopListHead; Entry = Entry->Flink)
    {
        Desktop = CONTAINING_RECORD(Entry, DESKTOP, ListEntry);
        ASSERT(Desktop->rpwinstaParent == WinSta);
        if (ExQueryWin32ObjectLife(Desktop) == ExWin32LifeReady && ObReferenceObjectSafe(Desktop))
            Array[Referenced++] = Desktop;
    }
    UserLeave();

    ASSERT(Referenced <= Listed);
    if (Referenced == 0)
    {
        ExFreePoolWithTag(Array, Tag);
        return STATUS_SUCCESS;
    }

    *Desktops = Array;
    *Count = Referenced;
    return STATUS_SUCCESS;
}

VOID
FASTCALL
IntDereferenceStationDesktops(
    _In_opt_ PDESKTOP *Desktops,
    _In_ ULONG Count,
    _In_ ULONG Tag)
{
    ULONG Index;

    ASSERT(Desktops != NULL || Count == 0);
    for (Index = 0; Index < Count; Index++)
        ObDereferenceObject(Desktops[Index]);
    if (Desktops != NULL)
        ExFreePoolWithTag(Desktops, Tag);
}

#if DBG
#define DESKTOP_TEST_NAME_LENGTH 32

static
BOOLEAN
IntTestDesktopDeleteEvent(
    _In_ PCWSTR Kind,
    _In_ ULONG SessionId,
    _In_ PCWSTR DesktopName,
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Event)
{
    WCHAR Buffer[128];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;

    *Event = NULL;
    if (!NT_SUCCESS(RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\BaseNamedObjects\\LiberNTDesktopDelete%ls-%lu-%ls",
                                       Kind, SessionId, DesktopName)))
    {
        return FALSE;
    }
    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NT_SUCCESS(ZwOpenEvent(Event, Access, &Attributes));
}

static
VOID
IntTestPauseDesktopDelete(
    _In_ PDESKTOP Desktop,
    _Out_writes_(DESKTOP_TEST_NAME_LENGTH) PWCHAR DesktopName)
{
    static const WCHAR Prefix[] = L"LntRetirePause";
    HANDLE Arrived, Release;
    BOOLEAN Unlock;

    DesktopName[0] = UNICODE_NULL;
    if (Desktop->pDeskInfo == NULL ||
        _wcsnicmp(Desktop->pDeskInfo->szDesktopName, Prefix, ARRAYSIZE(Prefix) - 1) != 0 ||
        !NT_SUCCESS(RtlStringCchCopyW(DesktopName, DESKTOP_TEST_NAME_LENGTH, Desktop->pDeskInfo->szDesktopName)))
    {
        DesktopName[0] = UNICODE_NULL;
        return;
    }

    Unlock = UserIsEnteredExclusive();
    if (Unlock)
    {
        if (gUserCrit.RecursionExclusive != 1 || !(Desktop->dwDTFlags & DF_DYING))
            return;
    }
    else if (UserIsEntered())
    {
        return;
    }

    if (!IntTestDesktopDeleteEvent(L"Arrived", Desktop->dwSessionId, DesktopName, EVENT_MODIFY_STATE, &Arrived))
        return;
    if (IntTestDesktopDeleteEvent(L"Release", Desktop->dwSessionId, DesktopName, SYNCHRONIZE, &Release))
    {
        if (Unlock)
            UserLeave();
        ZwSetEvent(Arrived, NULL);
        ZwWaitForSingleObject(Release, FALSE, NULL);
        if (Unlock)
            UserEnterExclusive();
        ZwClose(Release);
    }
    ZwClose(Arrived);
}

static
VOID
IntTestDesktopDeleteDone(
    _In_ ULONG SessionId,
    _In_ PCWSTR DesktopName)
{
    HANDLE Done;

    if (DesktopName[0] == UNICODE_NULL)
        return;
    if (IntTestDesktopDeleteEvent(L"Done", SessionId, DesktopName, EVENT_MODIFY_STATE, &Done))
    {
        ZwSetEvent(Done, NULL);
        ZwClose(Done);
    }
}
#endif

static
VOID
IntClearDesktopResource(
    _In_ PDESKTOP pdesk,
    _In_ ULONG Resource)
{
    if (ExQueryWin32Resources(pdesk) & Resource)
        ExClearWin32Resource(pdesk, Resource);
}

static
PWINSTATION_OBJECT
IntReleaseDesktopResources(
    _Inout_ PDESKTOP pdesk)
{
    PWINSTATION_OBJECT Parent;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(pdesk != gpdeskInputDesktop);
#if DBG
    {
        ULONG Resources = ExQueryWin32Resources(pdesk);

        ASSERT(!(Resources & (DESKTOP_RESOURCE_WINDOW | DESKTOP_RESOURCE_MESSAGE)));
        ASSERT(!!(Resources & DESKTOP_RESOURCE_LINK) ==
               (pdesk->ListEntry.Flink != NULL && !(pdesk->dwDTFlags & DF_DYING)));
        ASSERT(!!(Resources & DESKTOP_RESOURCE_PARENT) == (pdesk->rpwinstaParent != NULL));
        ASSERT(!!(Resources & DESKTOP_RESOURCE_INFO) == (pdesk->pDeskInfo != NULL));
    }
#endif

    /* Every desktop-heap object pins its desktop and the destroy queue owns the roots, so no window work is left */
    ASSERT(pdesk->spwndMessage == NULL);
    ASSERT(pdesk->pDeskInfo == NULL || pdesk->pDeskInfo->spwnd == NULL);
    ASSERT(pdesk->ListEntry.Flink == NULL || !(pdesk->dwDTFlags & DF_DYING));

    /* Remove the desktop from the window station's list of associated desktops */
    if (ExQueryWin32Resources(pdesk) & DESKTOP_RESOURCE_LINK)
    {
        RemoveEntryList(&pdesk->ListEntry);
        pdesk->ListEntry.Flink = pdesk->ListEntry.Blink = NULL;
        ExClearWin32Resource(pdesk, DESKTOP_RESOURCE_LINK);
    }
    ASSERT(pdesk->ListEntry.Flink == NULL);
    if (pdesk->rpwinstaParent != NULL && pdesk->rpwinstaParent->ActiveDesktop == pdesk)
        pdesk->rpwinstaParent->ActiveDesktop = NULL;

    /* Free the heap; the cutoff sweep and a later Delete may both release the same body */
    IntFreeDesktopHeap(pdesk);
    pdesk->pDeskInfo = NULL;
    IntClearDesktopResource(pdesk, DESKTOP_RESOURCE_INFO);
    IntClearDesktopResource(pdesk, DESKTOP_RESOURCE_HEAP);

    Parent = pdesk->rpwinstaParent;
    pdesk->rpwinstaParent = NULL;
    IntClearDesktopResource(pdesk, DESKTOP_RESOURCE_PARENT);
    ASSERT(ExQueryWin32Resources(pdesk) == 0);
    return Parent;
}

VOID
NTAPI
IntRetireDesktopResources(
    _In_ PVOID Body)
{
    PWINSTATION_OBJECT Parent;

    ASSERT(!UserIsEntered() || !ExIsWin32ObjectParticipating(Body));
    UserEnterExclusive();
    Parent = IntReleaseDesktopResources((PDESKTOP)Body);
    UserLeave();
    if (Parent != NULL)
        ObDereferenceObject(Parent);
}

NTSTATUS
NTAPI
IntDesktopObjectDelete(
    _In_ PVOID Parameters)
{
    PWIN32_DELETEMETHOD_PARAMETERS DeleteParameters = Parameters;
    PDESKTOP pdesk = (PDESKTOP)DeleteParameters->Object;
#if DBG
    WCHAR TestName[DESKTOP_TEST_NAME_LENGTH];
    ULONG TestSessionId;
#endif

    TRACE("Deleting desktop object 0x%p\n", pdesk);

#if DBG
    IntTestPauseDesktopDelete(pdesk, TestName);
    TestSessionId = pdesk->dwSessionId;
#endif
    IntRetireDesktopResources(pdesk);
#if DBG
    IntTestDesktopDeleteDone(TestSessionId, TestName);
#endif
    return STATUS_SUCCESS;
}

static BOOL
IntIsDesktopHandleInUse(_In_ PPROCESSINFO ppi, _In_ HDESK hDesktop)
{
    PTHREADINFO pti;

    if (hDesktop == ppi->hdeskStartup)
        return TRUE;
    for (pti = ppi->ptiList; pti != NULL; pti = pti->ptiSibling)
    {
        if (pti->hdesk == hDesktop)
            return TRUE;
    }
    return FALSE;
}

NTSTATUS
NTAPI
IntDesktopOkToClose(
    _In_ PVOID Parameters)
{
    PWIN32_OKAYTOCLOSEMETHOD_PARAMETERS OkToCloseParameters = Parameters;
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    BOOL InUse;

    if (pti == NULL)
    {
        /* This happens when we leak desktop handles */
        return STATUS_SUCCESS;
    }

    UserEnterShared();
    InUse = IntIsDesktopHandleInUse(pti->ppi, OkToCloseParameters->Handle);
    UserLeave();
    return InUse ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IntDesktopObjectOpen(
    _In_ PVOID Parameters)
{
    NTSTATUS Ret;
    PWIN32_OPENMETHOD_PARAMETERS OpenParameters = Parameters;
    PDESKTOP pdesk = (PDESKTOP)OpenParameters->Object;
    PPROCESSINFO ppi = PsGetProcessWin32Process(OpenParameters->Process);

    UserEnterExclusive();
    /* Every charge is admitted here, whether or not the process has window manager state */
    if (pdesk->dwDTFlags & DF_DYING)
    {
        UserLeave();
        return STATUS_ACCESS_DENIED;
    }
    if (ExQueryWin32ObjectLife(pdesk) != ExWin32LifeReady &&
        UserTestStationHook(L"LiberNTDesktopHandleFail", pdesk->dwSessionId))
    {
        UserLeave();
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (ExQueryWin32ObjectLife(pdesk) != ExWin32LifeReady &&
        !(OpenParameters->OpenReason == ObOpenHandle && ExConsumeWin32CreatorOpen(pdesk)))
    {
        UserLeave();
        return STATUS_ACCESS_DENIED;
    }
    if (pdesk->pDeskInfo != NULL &&
        _wcsnicmp(pdesk->pDeskInfo->szDesktopName, L"LntDeskLife", 11) == 0 &&
        UserTestStationHook(L"LiberNTDesktopOpenFail", pdesk->dwSessionId))
    {
        UserLeave();
        return STATUS_ACCESS_DENIED;
    }
    /* The view goes only into the handle's own process, the one Close unmaps it from */
    Ret = (ppi != NULL && PsGetCurrentProcess() == OpenParameters->Process) ? IntMapDesktopView(pdesk) : STATUS_SUCCESS;
    UserLeave();
    return Ret;
}

NTSTATUS
NTAPI
IntDesktopObjectClose(
    _In_ PVOID Parameters)
{
    NTSTATUS Ret;
    PWIN32_CLOSEMETHOD_PARAMETERS CloseParameters = Parameters;
    PPROCESSINFO ppi;

    /* A rollback that took the last charge has no process and nothing mapped, only the retirement */
    if (CloseParameters->Process == NULL)
    {
        ASSERT(CloseParameters->SystemHandleCount == 1 && CloseParameters->ProcessHandleCount == 0);
        IntQueueDesktopDestroy((PDESKTOP)CloseParameters->Object);
        return STATUS_SUCCESS;
    }

    ppi = PsGetProcessWin32Process(CloseParameters->Process);
    if (CloseParameters->SystemHandleCount == 1)
    {
#if DBG
        IntTestPauseDesktopClose((PDESKTOP)CloseParameters->Object);
#endif
        IntQueueDesktopDestroy((PDESKTOP)CloseParameters->Object);
    }

    if (ppi == NULL || PsGetCurrentProcess() != CloseParameters->Process)
    {
        /* This happens when the process leaks desktop handles.
         * At this point the PPROCESSINFO is already destroyed */
        return STATUS_SUCCESS;
    }

    UserEnterExclusive();
    Ret = IntUnmapDesktopView((PDESKTOP)CloseParameters->Object);
    UserLeave();
    return Ret;
}


/* PRIVATE FUNCTIONS **********************************************************/

CODE_SEG("INIT")
NTSTATUS
NTAPI
InitDesktopImpl(VOID)
{
    GENERIC_MAPPING IntDesktopMapping = { DESKTOP_READ,
                                          DESKTOP_WRITE,
                                          DESKTOP_EXECUTE,
                                          DESKTOP_ALL_ACCESS};

    /* Set Desktop Object Attributes */
    ExDesktopObjectType->TypeInfo.DefaultNonPagedPoolCharge = sizeof(DESKTOP);
    ExDesktopObjectType->TypeInfo.GenericMapping = IntDesktopMapping;
    ExDesktopObjectType->TypeInfo.ValidAccessMask = DESKTOP_ALL_ACCESS;

    return STATUS_SUCCESS;
}

#ifdef REMOTE_ASSISTANCE
static VOID
IntQueryNetworkAssistanceKey(OUT PWSTR pwszText,
                             IN SIZE_T cchText)
{
    WCHAR KeyBuffer[40];
    UNICODE_STRING KeyString;
    RTL_QUERY_REGISTRY_TABLE QueryTable[] =
    {
        {
            NULL,
            RTL_QUERY_REGISTRY_DIRECT,
            L"Key",
            &KeyString,
            REG_NONE, NULL, 0
        },

        {0}
    };

    pwszText[0] = UNICODE_NULL;
    RtlInitEmptyUnicodeString(&KeyString, KeyBuffer, sizeof(KeyBuffer));
    if (!NT_SUCCESS(RtlQueryRegistryValues(RTL_REGISTRY_CONTROL,
                                           L"NetworkAssistance",
                                           QueryTable,
                                           NULL,
                                           NULL)) ||
        KeyString.Length == 0)
    {
        return;
    }

    if (!NT_SUCCESS(RtlStringCchPrintfW(pwszText,
                                        cchText,
                                        L"Network assistance key %wZ",
                                        &KeyString)))
    {
        pwszText[0] = UNICODE_NULL;
    }
}
#endif

#if DBG
#define LIBERNT_BUILD_FLAVOUR L"debug"
#else
#define LIBERNT_BUILD_FLAVOUR L"release"
#endif

#define LIBERNT_BUILD_HEADING L"LiberNT " LIBERNT_BUILD_FLAVOUR L" build"

static NTSTATUS
GetSystemVersionString(OUT PWSTR pwszzVersion,
                       IN SIZE_T cchDest,
                       IN BOOLEAN InSafeMode)
{
    NTSTATUS Status;
    PWCHAR EndBuffer;

    /* Safe Mode has one line to show it on, the desktop has two */
    Status = RtlStringCchCopyW(pwszzVersion,
                               cchDest,
                               InSafeMode
                                   ? LIBERNT_BUILD_HEADING L" " LIBERNT_BUILD_STAMP_W L"\n"
                                   : LIBERNT_BUILD_HEADING L"\n" LIBERNT_BUILD_STAMP_W L"\n");
    if (!NT_SUCCESS(Status))
    {
        /* General failure, NULL-terminate the string */
        pwszzVersion[0] = UNICODE_NULL;
        return Status;
    }

    /*
     * Convert the string separators (newlines) into NULLs
     * and NULL-terminate the multi-string.
     */
    while (*pwszzVersion)
    {
        EndBuffer = wcschr(pwszzVersion, L'\n');
        if (!EndBuffer) break;
        pwszzVersion = EndBuffer;

        *pwszzVersion++ = UNICODE_NULL;
    }
    *pwszzVersion = UNICODE_NULL;

    return Status;
}


/*
 * IntResolveDesktop
 *
 * The IntResolveDesktop function attempts to retrieve valid handles to
 * a desktop and a window station suitable for the specified process.
 * The specified desktop path string is used only as a hint for the resolution.
 *
 * - If the process is already assigned to a window station and a desktop,
 *   handles to these objects are returned directly regardless of the specified
 *   desktop path string. This is what happens when this function is called for
 *   a process that has been already started and connected to the Win32 USER.
 *
 * - If the process is being connected to the Win32 USER, or is in a state
 *   where a window station is assigned to it but no desktop yet, the desktop
 *   path string is used as a hint for the resolution.
 *   A specified window station (if any, otherwise "WinSta0" is used as default)
 *   is tested for existence and accessibility. If the checks are OK a handle
 *   to it is returned. Otherwise we either fail (the window station does not
 *   exist) or, in case a default window station was used, we attempt to open
 *   or create a non-interactive Service-0xXXXX-YYYY$ window station. This is
 *   typically what happens when a non-interactive process is started while
 *   the WinSta0 window station was used as the default one.
 *   A specified desktop (if any, otherwise "Default" is used as default)
 *   is then tested for existence on the opened window station.
 *
 * - Rules for the choice of the default window station, when none is specified
 *   in the desktop path:
 *
 *   1. By default, a SYSTEM process connects to a non-interactive window
 *      station, either the Service-0x0-3e7$ (from the SYSTEM LUID) station,
 *      or one that has been inherited and that is non-interactive.
 *      Only when the interactive window station WinSta0 is specified that
 *      the process can connect to it (e.g. the case of interactive services).
 *
 *   2. An interactive process, i.e. a process whose LUID is the same as the
 *      one assigned to WinSta0 by Winlogon on user logon, connects by default
 *      to the WinSta0 window station, unless it has inherited from another
 *      interactive window station (which must be... none other than WinSta0).
 *
 *   3. A non-interactive (but not SYSTEM) process connects by default to
 *      a non-interactive Service-0xXXXX-YYYY$ window station (whose name
 *      is derived from the process' LUID), or to another non-interactive
 *      window station that has been inherited.
 *      Otherwise it may be able connect to the interactive WinSta0 only if
 *      it has explicit access rights to it.
 *
 * Parameters
 *    Process
 *       The user process object.
 *
 *    DesktopPath
 *       The desktop path string used as a hint for desktop resolution.
 *
 *    bInherit
 *       Whether or not the returned handles are inheritable.
 *
 *    phWinSta
 *       Pointer to a window station handle.
 *
 *    phDesktop
 *       Pointer to a desktop handle.
 *
 * Return Value
 *    Status code.
 */

/* With retirement active an inherited handle must name an object its holder may use; the first such one is taken */
static
BOOLEAN
IntFindInheritedHandle(
    _In_ PEPROCESS Holder,
    _In_ POBJECT_TYPE Type,
    _Out_ PHANDLE Handle,
    _Outptr_result_maybenull_ PVOID *Candidate)
{
    *Candidate = NULL;
    if (!ExIsWin32RetirementEnabled())
        return ObFindHandleForObject(Holder, NULL, Type, NULL, Handle);
    return ExFindWin32HolderHandle(Holder, Type, Handle, Candidate);
}

NTSTATUS
FASTCALL
IntResolveDesktop(
    IN PEPROCESS Process,
    IN PUNICODE_STRING DesktopPath,
    IN BOOL bInherit,
    OUT HWINSTA* phWinSta,
    OUT HDESK* phDesktop)
{
    NTSTATUS Status;
    HWINSTA hWinSta = NULL, hWinStaDup = NULL;
    HDESK hDesktop = NULL, hDesktopDup = NULL;
    PPROCESSINFO ppi;
    HANDLE hProcess = NULL;
    LUID ProcessLuid;
    USHORT StrSize;
    SIZE_T MemSize;
    PSECURITY_DESCRIPTOR ServiceSD;
    POBJECT_ATTRIBUTES ObjectAttributes = NULL;
    PUNICODE_STRING ObjectName;
    UNICODE_STRING WinStaName, DesktopName;
    const UNICODE_STRING WinSta0Name = RTL_CONSTANT_STRING(L"WinSta0");
    const UNICODE_STRING DefaultDesktopName = RTL_CONSTANT_STRING(L"Default");
    PWINSTATION_OBJECT WinStaObject;
    PVOID InheritedStation = NULL, InheritedDesktop = NULL;
    HWINSTA hTempWinSta = NULL;
    BOOLEAN bUseDefaultWinSta = FALSE;
    BOOLEAN bInteractive = FALSE;
    BOOLEAN bAccessAllowed = FALSE;

    ASSERT(UserIsEnteredExclusive());

    ASSERT(phWinSta);
    ASSERT(phDesktop);
    ASSERT(DesktopPath);

    *phWinSta  = NULL;
    *phDesktop = NULL;

    ppi = PsGetProcessWin32Process(Process);
    /* ppi is typically NULL for console applications that connect to Win32 USER */
    if (!ppi) TRACE("IntResolveDesktop: ppi is NULL!\n");

    if (ppi && ppi->hwinsta != NULL && ppi->hdeskStartup != NULL)
    {
        /*
         * If this process is the current one, just return the cached handles.
         * Otherwise, open the window station and desktop objects.
         */
        if (Process == PsGetCurrentProcess())
        {
            hWinSta  = ppi->hwinsta;
            hDesktop = ppi->hdeskStartup;
        }
        else
        {
            Status = ObOpenObjectByPointer(ppi->prpwinsta,
                                           0,
                                           NULL,
                                           MAXIMUM_ALLOWED,
                                           ExWindowStationObjectType,
                                           UserMode,
                                           (PHANDLE)&hWinSta);
            if (!NT_SUCCESS(Status))
            {
                ERR("IntResolveDesktop: Could not reference window station 0x%p\n", ppi->prpwinsta);
                SetLastNtError(Status);
                return Status;
            }

            Status = ObOpenObjectByPointer(ppi->rpdeskStartup,
                                           0,
                                           NULL,
                                           MAXIMUM_ALLOWED,
                                           ExDesktopObjectType,
                                           UserMode,
                                           (PHANDLE)&hDesktop);
            if (!NT_SUCCESS(Status))
            {
                ERR("IntResolveDesktop: Could not reference desktop 0x%p\n", ppi->rpdeskStartup);
                ObCloseHandle(hWinSta, UserMode);
                SetLastNtError(Status);
                return Status;
            }
        }

        *phWinSta  = hWinSta;
        *phDesktop = hDesktop;
        return STATUS_SUCCESS;
    }

    /* We will by default use the default window station and desktop */
    RtlInitEmptyUnicodeString(&WinStaName, NULL, 0);
    RtlInitEmptyUnicodeString(&DesktopName, NULL, 0);

    /*
     * Parse the desktop path string which can be of the form "WinSta\Desktop"
     * or just "Desktop". In the latter case we use the default window station
     * on which the process is attached to (or if none, "WinSta0").
     */
    if (DesktopPath->Buffer != NULL && DesktopPath->Length > sizeof(WCHAR))
    {
        DesktopName = *DesktopPath;

        /* Find the separator */
        while (DesktopName.Length > 0 && *DesktopName.Buffer &&
               *DesktopName.Buffer != OBJ_NAME_PATH_SEPARATOR)
        {
            DesktopName.Buffer++;
            DesktopName.Length -= sizeof(WCHAR);
            DesktopName.MaximumLength -= sizeof(WCHAR);
        }
        if (DesktopName.Length > 0)
        {
            RtlInitEmptyUnicodeString(&WinStaName, DesktopPath->Buffer,
                                      DesktopPath->Length - DesktopName.Length);
            // (USHORT)((ULONG_PTR)DesktopName.Buffer - (ULONG_PTR)DesktopPath->Buffer);
            WinStaName.Length = WinStaName.MaximumLength;

            /* Skip the separator */
            DesktopName.Buffer++;
            DesktopName.Length -= sizeof(WCHAR);
            DesktopName.MaximumLength -= sizeof(WCHAR);
        }
        else
        {
            RtlInitEmptyUnicodeString(&WinStaName, NULL, 0);
            DesktopName = *DesktopPath;
        }
    }

    TRACE("IntResolveDesktop: WinStaName:'%wZ' ; DesktopName:'%wZ'\n", &WinStaName, &DesktopName);

    /* Retrieve the process LUID */
    Status = GetProcessLuid(NULL, Process, &ProcessLuid);
    if (!NT_SUCCESS(Status))
    {
        ERR("IntResolveDesktop: Failed to retrieve the process LUID, Status 0x%08lx\n", Status);
        SetLastNtError(Status);
        return Status;
    }

    /*
     * If this process is not the current one, obtain a temporary handle
     * to it so that we can perform handles duplication later.
     */
    if (Process != PsGetCurrentProcess())
    {
        Status = ObOpenObjectByPointer(Process,
                                       OBJ_KERNEL_HANDLE,
                                       NULL,
                                       0,
                                       *PsProcessType,
                                       KernelMode,
                                       &hProcess);
        if (!NT_SUCCESS(Status))
        {
            ERR("IntResolveDesktop: Failed to obtain a handle to process 0x%p, Status 0x%08lx\n", Process, Status);
            SetLastNtError(Status);
            return Status;
        }
        ASSERT(hProcess);
    }

    /*
     * If no window station has been specified, search the process handle table
     * for inherited window station handles, otherwise use a default one.
     */
    if (WinStaName.Buffer == NULL)
    {
        /*
         * We want to find a suitable default window station.
         * For applications that can be interactive, i.e. that have allowed
         * access to the single interactive window station on the system,
         * the default window station is 'WinSta0'.
         * For applications that cannot be interactive, i.e. that do not have
         * access to 'WinSta0' (e.g. non-interactive services), the default
         * window station is 'Service-0xXXXX-YYYY$' (created if needed).
         * Precedence will however be taken by any inherited window station
         * that possesses the required interactivity property.
         */
        bUseDefaultWinSta = TRUE;

        /*
         * Use the default 'WinSta0' window station. Whether we should
         * use 'Service-0xXXXX-YYYY$' instead will be determined later.
         */
        // RtlInitUnicodeString(&WinStaName, L"WinSta0");
        WinStaName = WinSta0Name;

        if (DesktopName.Buffer == NULL &&
            IntFindInheritedHandle(Process, ExWindowStationObjectType, (PHANDLE)&hWinSta, &InheritedStation))
        {
            TRACE("IntResolveDesktop: Inherited window station is: 0x%p\n", hWinSta);
        }
    }

    /*
     * If no desktop has been specified, search the process handle table
     * for inherited desktop handles, otherwise use the Default desktop.
     * Note that the inherited desktop that we may use, may not belong
     * to the window station we will connect to.
     */
    if (DesktopName.Buffer == NULL)
    {
        /* Use a default desktop name */
        RtlInitUnicodeString(&DesktopName, L"Default");

        if (IntFindInheritedHandle(Process, ExDesktopObjectType, (PHANDLE)&hDesktop, &InheritedDesktop))
        {
            TRACE("IntResolveDesktop: Inherited desktop is: 0x%p\n", hDesktop);
        }
    }


    /*
     * We are going to open either a window station or a desktop.
     * Even if this operation is done from kernel-mode, we should
     * "emulate" an opening from user-mode (i.e. using an ObjectAttributes
     * allocated in user-mode, with AccessMode == UserMode) for the
     * Object Manager to perform proper access validation to the
     * window station or desktop.
     */

    /*
     * Estimate the maximum size needed for the window station name
     * and desktop name to be given to ObjectAttributes->ObjectName.
     */
    StrSize = 0;

    /* Window station name */
    MemSize = _scwprintf(L"Service-0x%x-%x$", MAXULONG, MAXULONG) * sizeof(WCHAR);
    MemSize = UserGetWinStaDirName(Process)->Length + sizeof(OBJ_NAME_PATH_SEPARATOR)
              + max(WinStaName.Length, MemSize) + sizeof(UNICODE_NULL);
    if (MemSize > MAXUSHORT)
    {
        ERR("IntResolveDesktop: Window station name length is too long.\n");
        Status = STATUS_NAME_TOO_LONG;
        goto Quit;
    }
    StrSize = max(StrSize, (USHORT)MemSize);

    /* Desktop name */
    MemSize = max(DesktopName.Length + sizeof(UNICODE_NULL), sizeof(L"Default"));
    StrSize = max(StrSize, (USHORT)MemSize);

    /* Size for the OBJECT_ATTRIBUTES */
    MemSize = ALIGN_UP(sizeof(OBJECT_ATTRIBUTES), sizeof(PVOID));

    /* Add the string size */
    MemSize += ALIGN_UP(sizeof(UNICODE_STRING), sizeof(PVOID));
    MemSize += StrSize;

    /* Allocate the memory in user-mode */
    Status = ZwAllocateVirtualMemory(ZwCurrentProcess(),
                                     (PVOID*)&ObjectAttributes,
                                     0,
                                     &MemSize,
                                     MEM_COMMIT,
                                     PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        ERR("ZwAllocateVirtualMemory() failed, Status 0x%08lx\n", Status);
        goto Quit;
    }

    ObjectName = (PUNICODE_STRING)((ULONG_PTR)ObjectAttributes +
                     ALIGN_UP(sizeof(OBJECT_ATTRIBUTES), sizeof(PVOID)));

    RtlInitEmptyUnicodeString(ObjectName,
                              (PWCHAR)((ULONG_PTR)ObjectName +
                                  ALIGN_UP(sizeof(UNICODE_STRING), sizeof(PVOID))),
                              StrSize);


    /* If we got an inherited window station handle, duplicate and use it */
    if (hWinSta)
    {
        ASSERT(bUseDefaultWinSta);

        /* Duplicate the handle if it belongs to another process than the current one */
        if (Process != PsGetCurrentProcess())
        {
            ASSERT(hProcess);
            Status = ZwDuplicateObject(hProcess,
                                       hWinSta,
                                       ZwCurrentProcess(),
                                       (PHANDLE)&hWinStaDup,
                                       0,
                                       0,
                                       DUPLICATE_SAME_ACCESS);
            if (!NT_SUCCESS(Status))
            {
                ERR("IntResolveDesktop: Failed to duplicate the window station handle, Status 0x%08lx\n", Status);
                /* We will use a default window station */
                hWinSta = NULL;
            }
            else
            {
                hWinSta = hWinStaDup;
            }
        }
    }

    /*
     * If we have an inherited window station, check whether
     * it is interactive and remember that for later.
     */
    if (hWinSta)
    {
        ASSERT(bUseDefaultWinSta);

        /* Reference the inherited window station */
        Status = ObReferenceObjectByHandle(hWinSta,
                                           0,
                                           ExWindowStationObjectType,
                                           KernelMode,
                                           (PVOID*)&WinStaObject,
                                           NULL);
        if (NT_SUCCESS(Status) && InheritedStation != NULL && WinStaObject != InheritedStation)
        {
            ObDereferenceObject(WinStaObject);
            Status = STATUS_ACCESS_DENIED;
        }
        if (!NT_SUCCESS(Status))
        {
            ERR("Failed to reference the inherited window station, Status 0x%08lx\n", Status);
            /* We will use a default window station */
            if (hWinStaDup)
            {
                ASSERT(hWinSta == hWinStaDup);
                ObCloseHandle(hWinStaDup, UserMode);
                hWinStaDup = NULL;
            }
            hWinSta = NULL;
        }
        else
        {
            ERR("Process LUID is: 0x%x-%x, inherited window station LUID is: 0x%x-%x\n",
                ProcessLuid.HighPart, ProcessLuid.LowPart,
                WinStaObject->luidUser.HighPart, WinStaObject->luidUser.LowPart);

            /* Check whether this window station is interactive, and remember it for later */
            bInteractive = !(WinStaObject->Flags & WSS_NOIO);

            /* Dereference the window station */
            ObDereferenceObject(WinStaObject);
        }
    }

    /* Build a valid window station name */
    Status = RtlStringCbPrintfW(ObjectName->Buffer,
                                ObjectName->MaximumLength,
                                L"%wZ\\%wZ",
                                UserGetWinStaDirName(Process),
                                &WinStaName);
    if (!NT_SUCCESS(Status))
    {
        ERR("Impossible to build a valid window station name, Status 0x%08lx\n", Status);
        goto Quit;
    }
    ObjectName->Length = (USHORT)(wcslen(ObjectName->Buffer) * sizeof(WCHAR));

    TRACE("Parsed initial window station: '%wZ'\n", ObjectName);

    /* Try to open the window station */
    InitializeObjectAttributes(ObjectAttributes,
                               ObjectName,
                               OBJ_CASE_INSENSITIVE,
                               NULL,
                               NULL);
    if (bInherit)
        ObjectAttributes->Attributes |= OBJ_INHERIT;

    Status = ObOpenObjectByName(ObjectAttributes,
                                ExWindowStationObjectType,
                                UserMode,
                                NULL,
                                MAXIMUM_ALLOWED,
                                NULL,
                                (PHANDLE)&hTempWinSta);
    if (!NT_SUCCESS(Status))
    {
        if (bUseDefaultWinSta)
            TRACE("Failed to open the window station '%wZ', Status 0x%08lx\n", ObjectName, Status);
        else
            ERR("Failed to open the window station '%wZ', Status 0x%08lx\n", ObjectName, Status);
    }
    else
    {
        //
        // FIXME TODO: Perform a window station access check!!
        // If we fail AND bUseDefaultWinSta == FALSE we just quit.
        //

        /*
         * Check whether we are opening the (single) interactive
         * window station, and if so, perform an access check.
         */
        /* Check whether we are allowed to perform interactions */
        WinStaObject = RtlEqualUnicodeString(&WinStaName, &WinSta0Name, TRUE) ?
                       UserGetInputWindowStation(Process) : NULL;
        if (WinStaObject != NULL)
        {
            LUID SystemLuid = SYSTEM_LUID;

            /* Interactive window station: check for user LUID */

            Status = STATUS_ACCESS_DENIED;

            // TODO: Check also that we compare wrt. window station WinSta0
            // which is the only one that can be interactive on the system.
            /* A process that names the window station got in through its DACL, which is what grants another logon session (CreateProcessWithTokenW) */
            if ((!bUseDefaultWinSta && Process == PsGetCurrentProcess()) ||
                (bInherit && RtlEqualLuid(&ProcessLuid, &SystemLuid)) ||
                RtlEqualLuid(&ProcessLuid, &WinStaObject->luidUser))
            {
                /* We are interactive on this window station */
                bAccessAllowed = TRUE;
                Status = STATUS_SUCCESS;
            }
        }
        else
        {
            /* Non-interactive window station: we have access since we were able to open it */
            bAccessAllowed = TRUE;
            Status = STATUS_SUCCESS;
        }
    }

    /* If we failed, bail out if we were not trying to open the default window station */
    if (!NT_SUCCESS(Status) && !bUseDefaultWinSta) // if (!bAccessAllowed)
        goto Quit;

    if (/* bAccessAllowed && */ bInteractive || !bAccessAllowed)
    {
        /*
         * Close WinSta0 if the inherited window station is interactive so that
         * we can use it, or we do not have access to the interactive WinSta0.
         */
        ObCloseHandle(hTempWinSta, UserMode);
        hTempWinSta = NULL;
    }
    if (bInteractive == bAccessAllowed)
    {
        /* Keep using the inherited window station */
        NOTHING;
    }
    else // if (bInteractive != bAccessAllowed)
    {
        /*
         * Close the inherited window station, we will either keep using
         * the interactive WinSta0, or use Service-0xXXXX-YYYY$.
         */
        if (hWinStaDup)
        {
            ASSERT(hWinSta == hWinStaDup);
            ObCloseHandle(hWinStaDup, UserMode);
            hWinStaDup = NULL;
        }
        hWinSta = hTempWinSta; // hTempWinSta is NULL in case bAccessAllowed == FALSE
    }

    if (bUseDefaultWinSta)
    {
        if (hWinSta == NULL && !bInteractive)
        {
            /* Build a valid window station name from the LUID */
            Status = RtlStringCbPrintfW(ObjectName->Buffer,
                                        ObjectName->MaximumLength,
                                        L"%wZ\\Service-0x%x-%x$",
                                        UserGetWinStaDirName(Process),
                                        ProcessLuid.HighPart,
                                        ProcessLuid.LowPart);
            if (!NT_SUCCESS(Status))
            {
                ERR("Impossible to build a valid window station name, Status 0x%08lx\n", Status);
                goto Quit;
            }
            ObjectName->Length = (USHORT)(wcslen(ObjectName->Buffer) * sizeof(WCHAR));

            /*
             * Set up a security descriptor for the new service's window station.
             * A service has an associated window station and desktop. The newly
             * created window station and desktop will get this security descriptor
             * if such objects weren't created before.
             */
            Status = IntCreateServiceSecurity(&ServiceSD);
            if (!NT_SUCCESS(Status))
            {
                ERR("Failed to create a security descriptor for service window station, Status 0x%08lx\n", Status);
                goto Quit;
            }

            /*
             * Create or open the non-interactive window station.
             * NOTE: The non-interactive window station handle is never inheritable.
             */
            InitializeObjectAttributes(ObjectAttributes,
                                       ObjectName,
                                       OBJ_CASE_INSENSITIVE | OBJ_OPENIF,
                                       NULL,
                                       ServiceSD);

            {
                USER_INTERACTIVE_RELEASE Release = { NULL, NULL };

                Status = IntCreateWindowStation(&hWinSta,
                                                ObjectAttributes,
                                                UserMode,
                                                KernelMode,
                                                MAXIMUM_ALLOWED,
                                                0, 0, 0, 0, 0,
                                                &Release);
                ASSERT(Release.Station == NULL && Release.InputDesktop == NULL);
            }

            if (!NT_SUCCESS(Status))
            {
                ASSERT(hWinSta == NULL);
                ERR("Failed to create or open the non-interactive window station '%wZ', Status 0x%08lx\n",
                    ObjectName, Status);
                IntFreeSecurityBuffer(ServiceSD);
                goto Quit;
            }

            Status = RtlStringCbCopyNW(ObjectName->Buffer,
                                       ObjectName->MaximumLength,
                                       DesktopName.Buffer,
                                       DesktopName.Length);
            if (!NT_SUCCESS(Status))
            {
                ERR("Impossible to build a valid desktop name, Status 0x%08lx\n", Status);
                IntFreeSecurityBuffer(ServiceSD);
                goto Quit;
            }
            ObjectName->Length = (USHORT)(wcslen(ObjectName->Buffer) * sizeof(WCHAR));

            /*
             * NOTE: The non-interactive desktop handle is never inheritable.
             * The desktop carries the same security descriptor as its window
             * station: mandatory label ACEs do not propagate by inheritance.
             */
            InitializeObjectAttributes(ObjectAttributes,
                                       ObjectName,
                                       OBJ_CASE_INSENSITIVE | OBJ_OPENIF,
                                       hWinSta,
                                       ServiceSD);

            if (RtlEqualUnicodeString(&DesktopName, &DefaultDesktopName, TRUE))
            {
                Status = IntCreateDesktop(&hDesktop,
                                          ObjectAttributes,
                                          UserMode,
                                          NULL,
                                          NULL,
                                          0,
                                          MAXIMUM_ALLOWED);
            }
            else
            {
                ObjectAttributes->Attributes &= ~OBJ_OPENIF;
                Status = ObOpenObjectByName(ObjectAttributes,
                                            ExDesktopObjectType,
                                            UserMode,
                                            NULL,
                                            MAXIMUM_ALLOWED,
                                            NULL,
                                            (PHANDLE)&hDesktop);
            }
            IntFreeSecurityBuffer(ServiceSD);

            if (!NT_SUCCESS(Status))
            {
                ASSERT(hDesktop == NULL);
                ERR("Failed to create or open the desktop '%wZ' on window station 0x%p, Status 0x%08lx\n",
                    ObjectName, hWinSta, Status);
            }

            goto Quit;
        }
/*
        if (hWinSta == NULL)
        {
            Status = STATUS_UNSUCCESSFUL;
            goto Quit;
        }
*/
    }

    /*
     * If we got an inherited desktop handle, duplicate and use it,
     * otherwise open a new desktop.
     */
    if (hDesktop != NULL)
    {
        /* Duplicate the handle if it belongs to another process than the current one */
        if (Process != PsGetCurrentProcess())
        {
            ASSERT(hProcess);
            Status = ZwDuplicateObject(hProcess,
                                       hDesktop,
                                       ZwCurrentProcess(),
                                       (PHANDLE)&hDesktopDup,
                                       0,
                                       0,
                                       DUPLICATE_SAME_ACCESS);
            if (!NT_SUCCESS(Status))
            {
                ERR("IntResolveDesktop: Failed to duplicate the desktop handle, Status 0x%08lx\n", Status);
                /* We will use a default desktop */
                hDesktop = NULL;
            }
            else
            {
                hDesktop = hDesktopDup;
            }
        }
    }

    if ((hWinSta != NULL) && (hDesktop == NULL))
    {
        Status = RtlStringCbCopyNW(ObjectName->Buffer,
                                   ObjectName->MaximumLength,
                                   DesktopName.Buffer,
                                   DesktopName.Length);
        if (!NT_SUCCESS(Status))
        {
            ERR("Impossible to build a valid desktop name, Status 0x%08lx\n", Status);
            goto Quit;
        }
        ObjectName->Length = (USHORT)(wcslen(ObjectName->Buffer) * sizeof(WCHAR));

        TRACE("Parsed initial desktop: '%wZ'\n", ObjectName);

        /* Open the desktop object */
        InitializeObjectAttributes(ObjectAttributes,
                                   ObjectName,
                                   OBJ_CASE_INSENSITIVE,
                                   hWinSta,
                                   NULL);
        if (bInherit)
            ObjectAttributes->Attributes |= OBJ_INHERIT;

        /* Startup connects with the rights allowed by the desktop's DACL. */
        Status = ObOpenObjectByName(ObjectAttributes, ExDesktopObjectType, UserMode, NULL, MAXIMUM_ALLOWED, NULL, (PHANDLE)&hDesktop);
        if (!NT_SUCCESS(Status))
        {
            ERR("Failed to open the desktop '%wZ' on window station 0x%p, Status 0x%08lx\n",
                ObjectName, hWinSta, Status);
            goto Quit;
        }
    }

Quit:
    if (InheritedStation != NULL)
        ObDereferenceObject(InheritedStation);
    if (InheritedDesktop != NULL)
        ObDereferenceObject(InheritedDesktop);

    /* Release the object attributes */
    if (ObjectAttributes)
    {
        MemSize = 0;
        ZwFreeVirtualMemory(ZwCurrentProcess(),
                            (PVOID*)&ObjectAttributes,
                            &MemSize,
                            MEM_RELEASE);
    }

    /* Close the temporary process handle */
    if (hProcess) // if (Process != PsGetCurrentProcess())
        ObCloseHandle(hProcess, KernelMode);

    if (NT_SUCCESS(Status))
    {
        *phWinSta  = hWinSta;
        *phDesktop = hDesktop;
        return STATUS_SUCCESS;
    }
    else
    {
        ERR("IntResolveDesktop(%wZ) failed, Status 0x%08lx\n", DesktopPath, Status);

        if (hDesktopDup)
            ObCloseHandle(hDesktopDup, UserMode);
        if (hWinStaDup)
            ObCloseHandle(hWinStaDup, UserMode);

        if (hDesktop)
            ObCloseHandle(hDesktop, UserMode);
        if (hWinSta)
            ObCloseHandle(hWinSta, UserMode);

        SetLastNtError(Status);
        return Status;
    }
}

/*
 * IntValidateDesktopHandle
 *
 * Validates the desktop handle.
 *
 * Remarks
 *    If the function succeeds, the handle remains referenced. If the
 *    fucntion fails, last error is set.
 */

/* A retained association is checked against the process that will hold it; that live member keeps its session open */
NTSTATUS FASTCALL
IntAdmitAssociation(
    _In_ PVOID Body,
    _In_ PEPROCESS Holder)
{
    ASSERT(Holder != NULL);
    return ExCheckWin32ObjectHolder(Body, Holder);
}

NTSTATUS FASTCALL
IntValidateDesktopHandle(
    HDESK Desktop,
    KPROCESSOR_MODE AccessMode,
    ACCESS_MASK DesiredAccess,
    PDESKTOP *Object)
{
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle(Desktop,
                                       DesiredAccess,
                                       ExDesktopObjectType,
                                       AccessMode,
                                       (PVOID*)Object,
                                       NULL);

    if (NT_SUCCESS(Status) && ExQueryWin32ObjectLife(*Object) != ExWin32LifeReady)
    {
        ObDereferenceObject(*Object);
        *Object = NULL;
        Status = STATUS_ACCESS_DENIED;
    }

    TRACE("IntValidateDesktopHandle: handle:0x%p obj:0x%p access:0x%x Status:0x%lx\n",
          Desktop, *Object, DesiredAccess, Status);

    if (!NT_SUCCESS(Status))
        SetLastNtError(Status);

    return Status;
}

PDESKTOP FASTCALL
IntGetActiveDesktop(VOID)
{
    return gpdeskInputDesktop;
}

/*
 * Returns or creates a handle to the desktop object
 */
HDESK FASTCALL
IntGetDesktopObjectHandle(PDESKTOP DesktopObject)
{
    NTSTATUS Status;
    HDESK hDesk;

    ASSERT(DesktopObject);

    if (!ObFindHandleForObject(PsGetCurrentProcess(),
                               DesktopObject,
                               ExDesktopObjectType,
                               NULL,
                               (PHANDLE)&hDesk))
    {
        Status = ObOpenObjectByPointer(DesktopObject,
                                       0,
                                       NULL,
                                       0,
                                       ExDesktopObjectType,
                                       KernelMode,
                                       (PHANDLE)&hDesk);
        if (!NT_SUCCESS(Status))
        {
            /* Unable to create a handle */
            ERR("Unable to create a desktop handle\n");
            return NULL;
        }
    }
    else
    {
        TRACE("Got handle: 0x%p\n", hDesk);
    }

    return hDesk;
}

PUSER_MESSAGE_QUEUE FASTCALL
IntGetFocusMessageQueue(VOID)
{
    PDESKTOP pdo = IntGetActiveDesktop();
    if (!pdo)
    {
        TRACE("No active desktop\n");
        return(NULL);
    }
    return (PUSER_MESSAGE_QUEUE)pdo->ActiveMessageQueue;
}

VOID FASTCALL
IntSetFocusMessageQueue(PUSER_MESSAGE_QUEUE NewQueue)
{
    PUSER_MESSAGE_QUEUE Old;
    PDESKTOP pdo = IntGetActiveDesktop();
    if (!pdo)
    {
        TRACE("No active desktop\n");
        return;
    }
    if (NewQueue != NULL)
    {
        if (NewQueue->Desktop != NULL)
        {
            TRACE("Message Queue already attached to another desktop!\n");
            return;
        }
        IntReferenceMessageQueue(NewQueue);
        (void)InterlockedExchangePointer((PVOID*)&NewQueue->Desktop, pdo);
    }
    Old = (PUSER_MESSAGE_QUEUE)InterlockedExchangePointer((PVOID*)&pdo->ActiveMessageQueue, NewQueue);
    gpqForegroundPrev = Old;
    if (Old != NULL)
    {
        (void)InterlockedExchangePointer((PVOID*)&Old->Desktop, 0);
        IntDereferenceMessageQueue(Old);
    }
    // Only one Q can have active foreground even when there are more than one desktop.
    if (NewQueue)
    {
        gpqForeground = pdo->ActiveMessageQueue;
    }
    else
    {
        gpqForeground = NULL;
        TRACE("ptiLastInput is CLEARED!!\n");
        ptiLastInput = NULL; // ReactOS hacks... should check for process death.
    }
}

PWND FASTCALL
IntGetThreadDesktopWindow(PTHREADINFO pti)
{
    if (!pti) pti = PsGetCurrentThreadWin32Thread();
    if (pti->pDeskInfo) return pti->pDeskInfo->spwnd;
    return NULL;
}

PWND FASTCALL co_GetDesktopWindow(PWND pWnd)
{
    if (pWnd->head.rpdesk &&
        pWnd->head.rpdesk->pDeskInfo)
        return pWnd->head.rpdesk->pDeskInfo->spwnd;
    return NULL;
}

HWND FASTCALL IntGetDesktopWindow(VOID)
{
    PDESKTOP pdo = IntGetActiveDesktop();
    if (!pdo)
    {
        TRACE("No active desktop\n");
        return NULL;
    }
    return pdo->DesktopWindow;
}

PWND FASTCALL UserGetDesktopWindow(VOID)
{
    PDESKTOP pdo = IntGetActiveDesktop();
    if (!pdo)
    {
        TRACE("No active desktop\n");
        return NULL;
    }
    // return pdo->pDeskInfo->spwnd;
    return UserGetWindowObject(pdo->DesktopWindow);
}

HWND FASTCALL IntGetMessageWindow(VOID)
{
    PDESKTOP pdo = IntGetActiveDesktop();
    if (!pdo)
    {
        TRACE("No active desktop\n");
        return NULL;
    }
    return UserHMGetHandle(pdo->spwndMessage);
}

PWND FASTCALL UserGetMessageWindow(VOID)
{
    PDESKTOP pdo = IntGetActiveDesktop();
    if (!pdo)
    {
        TRACE("No active desktop\n");
        return NULL;
    }
    return pdo->spwndMessage;
}

HWND FASTCALL IntGetCurrentThreadDesktopWindow(VOID)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    PDESKTOP pdo = pti->rpdesk;
    if (!pdo)
    {
        ERR("Thread doesn't have a desktop\n");
        return NULL;
    }
    return pdo->DesktopWindow;
}

/* PUBLIC FUNCTIONS ***********************************************************/

BOOL FASTCALL
DesktopWindowProc(PWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam, LRESULT *lResult)
{
    *lResult = 0;

    switch (Msg)
    {
        case WM_NCCREATE:
            if (!Wnd->fnid)
                Wnd->fnid = FNID_DESKTOP;
            *lResult = (LRESULT)TRUE;
            return TRUE;

        case WM_CREATE:
        case WM_CLOSE:
            return TRUE;

        case WM_DISPLAYCHANGE:
            /* The message gives the primary display's size; the desktop window covers every display */
            co_WinPosSetWindowPos(Wnd, 0, gpsi->aiSysMet[SM_XVIRTUALSCREEN], gpsi->aiSysMet[SM_YVIRTUALSCREEN],
                                  gpsi->aiSysMet[SM_CXVIRTUALSCREEN], gpsi->aiSysMet[SM_CYVIRTUALSCREEN],
                                  SWP_NOZORDER | SWP_NOACTIVATE);
            return TRUE;

        case WM_ERASEBKGND:
            IntPaintDesktop((HDC)wParam);
            *lResult = (LRESULT)TRUE;
            return TRUE;

        case WM_PAINT:
        {
            PAINTSTRUCT Ps;
            if (IntBeginPaint(Wnd, &Ps))
                IntEndPaint(Wnd, &Ps);
            return TRUE;
        }

        case WM_SYSCOLORCHANGE:
            co_UserRedrawWindow(Wnd, NULL, NULL, RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
            return TRUE;

        case WM_SETCURSOR:
        {
            PCURICON_OBJECT pcurOld, pcurNew;
            pcurNew = UserGetCurIconObject(gDesktopCursor);
            if (!pcurNew)
                return TRUE;

            pcurNew->CURSORF_flags |= CURSORF_CURRENT;
            pcurOld = UserSetCursor(pcurNew, FALSE);
            if (pcurOld)
            {
                pcurOld->CURSORF_flags &= ~CURSORF_CURRENT;
                UserDereferenceObject(pcurOld);
            }
            return TRUE;
        }

        case WM_WINDOWPOSCHANGING:
        {
            PWINDOWPOS pWindowPos = (PWINDOWPOS)lParam;
            if ((pWindowPos->flags & SWP_SHOWWINDOW) != 0)
            {
                HDESK hdesk = UserOpenInputDesktop(0, FALSE, DESKTOP_ALL_ACCESS);
                if (hdesk && !IntSetThreadDesktop(hdesk, FALSE))
                    ObCloseHandle(hdesk, UserMode);
            }
            break;
        }

        default:
            TRACE("DWP calling IDWP Msg %d\n",Msg);
            *lResult = IntDefWindowProc(Wnd, Msg, wParam, lParam, FALSE);
    }

    return TRUE; /* We are done. Do not do any callbacks to user mode */
}

BOOL FASTCALL
UserMessageWindowProc(PWND pwnd, UINT Msg, WPARAM wParam, LPARAM lParam, LRESULT *lResult)
{
    *lResult = 0;

    switch(Msg)
    {
    case WM_NCCREATE:
        pwnd->fnid |= FNID_MESSAGEWND;
        *lResult = (LRESULT)TRUE;
        break;
    case WM_DESTROY:
        pwnd->fnid |= FNID_DESTROY;
        break;
    default:
        TRACE("UMWP calling IDWP\n");
        *lResult = IntDefWindowProc(pwnd, Msg, wParam, lParam, FALSE);
    }

    return TRUE; /* We are done. Do not do any callbacks to user mode */
}

VOID NTAPI DesktopThreadMain(VOID)
{
    BOOL Ret;
    MSG Msg;
    PUSER_SESSION Session = UserGetCurrentSession();
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    ASSERT(pti->pEventQueueServer != NULL);

    UserTestStationPause(L"LiberNTStationPauseDesktopThread", Session->SessionId);
    UserEnterExclusive();
    if (Session->InputWindowStation == NULL)
    {
        KeSetEvent(&Session->DesktopThreadStarted, IO_NO_INCREMENT, FALSE);
        UserLeave();
        return;
    }
    ASSERT(Session->DesktopCleanup == USER_DESKTOP_CLEANUP_NONE && Session->ExitingDesktopThread == NULL);
    UserSetDesktopThread(Session, pti);

    /* Register system classes. This thread does not belong to any desktop so the
       classes will be allocated from the shared heap */
    UserRegisterSystemClasses();

    KeSetEvent(&Session->DesktopThreadStarted, IO_NO_INCREMENT, FALSE);

    while (TRUE)
    {
        while ((Ret = co_IntGetPeekMessage(&Msg, 0, 0, 0, PM_REMOVE | PM_NOYIELD, FALSE)) != FALSE)
        {
            IntDispatchMessage(&Msg);
        }
        /* A display change is applied in the session that drives the display; the desktop threads of other sessions wake for their own messages */
        if (Session == ReadPointerAcquire((PVOID volatile *)&gpDisplaySession))
            co_UserProcessDisplayConfigurationUpdate();
        co_IntDestroyPendingDesktops(Session);
        if (co_MsqWaitForNewMessages(pti, NULL, 0, 0) == STATUS_USER_APC &&
            PsIsThreadTerminating(PsGetCurrentThread()))
        {
            break;
        }
    }
    co_UserEndDesktopThread(pti);

    UserLeave();
}

VOID
FASTCALL
IntReleaseInputDesktop(VOID)
{
    PDESKTOP pdesk = gpdeskInputDesktop;

    ASSERT(UserIsEnteredExclusive());
    if (pdesk == NULL)
        return;
    gpdeskInputDesktop = NULL;
    if (pdesk->rpwinstaParent->ActiveDesktop == pdesk)
        pdesk->rpwinstaParent->ActiveDesktop = NULL;
    IntWakeDesktopDestroy(pdesk);
    ObDereferenceObject(pdesk);
}

HDC FASTCALL
UserGetDesktopDC(ULONG DcType, BOOL bAltDc, BOOL ValidatehWnd)
{
    PWND DesktopObject = 0;
    HDC DesktopHDC = 0;

    /* This can be called from GDI/DX, so acquire the USER lock */
    UserEnterExclusive();

    if (DcType == DCTYPE_DIRECT)
    {
        DesktopObject = UserGetDesktopWindow();
        DesktopHDC = (HDC)UserGetWindowDC(DesktopObject);
    }
    else
    {
        PMONITOR pMonitor = UserGetPrimaryMonitor();
        DesktopHDC = IntGdiCreateDisplayDC(pMonitor->hDev, DcType, bAltDc);
    }

    UserLeave();

    return DesktopHDC;
}

VOID APIENTRY
UserRedrawDesktop(VOID)
{
    PWND Window = NULL;
    PREGION Rgn;

    Window = UserGetDesktopWindow();
    Rgn = IntSysCreateRectpRgnIndirect(&Window->rcWindow);

    IntInvalidateWindows(Window,
                         Rgn,
                         RDW_FRAME | RDW_ERASE |
                         RDW_INVALIDATE | RDW_ALLCHILDREN);

    REGION_Delete(Rgn);

    IntCompositionDamageWindow(Window);
}

VOID
NTAPI
InbvNotifyDisplayOwnershipChange(
    _In_ BOOLEAN DisplayOwned);

VOID FASTCALL
UserReleaseBootDisplay(VOID)
{
    static BOOLEAN Released = FALSE;
    MSG Msg;

    if (Released)
        return;
    Released = TRUE;

    if (InbvCheckDisplayOwnership())
        InbvNotifyDisplayOwnershipChange(FALSE);
    SpiSetBootScreenWallpaper();
    UserRedrawDesktop();

    Msg.message = WM_MOUSEMOVE;
    Msg.wParam = UserGetMouseButtonsState();
    Msg.lParam = MAKELPARAM(gpsi->ptCursor.x, gpsi->ptCursor.y);
    Msg.pt = gpsi->ptCursor;
    co_MsqInsertMouseMessage(&Msg, 0, 0, FALSE);
}


NTSTATUS FASTCALL
co_IntShowDesktop(PDESKTOP Desktop, ULONG Width, ULONG Height, BOOL bRedraw)
{
    PWND pwnd = Desktop->pDeskInfo->spwnd;
    UINT flags = SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW;
    ASSERT(pwnd);

    if (!bRedraw)
        flags |= SWP_NOREDRAW;

    co_WinPosSetWindowPos(pwnd, NULL, gpsi->aiSysMet[SM_XVIRTUALSCREEN], gpsi->aiSysMet[SM_YVIRTUALSCREEN],
                          Width, Height, flags);

    if (bRedraw)
        co_UserRedrawWindow( pwnd, NULL, 0, RDW_UPDATENOW | RDW_ALLCHILDREN | RDW_INVALIDATE );

    return STATUS_SUCCESS;
}

NTSTATUS FASTCALL
IntHideDesktop(PDESKTOP Desktop)
{
    PWND DesktopWnd;

    DesktopWnd = UserGetWindowObject(Desktop->DesktopWindow);
    if (! DesktopWnd)
    {
        return ERROR_INVALID_WINDOW_HANDLE;
    }
    IntUpdatePaintCountVisibility(DesktopWnd, FALSE);
    DesktopWnd->style &= ~WS_VISIBLE;

    return STATUS_SUCCESS;
}

static
HWND* FASTCALL
UserBuildShellHookHwndList(PDESKTOP Desktop)
{
    ULONG entries=0;
    PLIST_ENTRY ListEntry;
    PSHELL_HOOK_WINDOW Current;
    HWND* list;

    /* FIXME: If we save nb elements in desktop, we don't have to loop to find nb entries */
    ListEntry = Desktop->ShellHookWindows.Flink;
    while (ListEntry != &Desktop->ShellHookWindows)
    {
        ListEntry = ListEntry->Flink;
        entries++;
    }

    if (!entries) return NULL;

    list = ExAllocatePoolWithTag(PagedPool, sizeof(HWND) * (entries + 1), USERTAG_WINDOWLIST); /* alloc one extra for nullterm */
    if (list)
    {
        HWND* cursor = list;

        ListEntry = Desktop->ShellHookWindows.Flink;
        while (ListEntry != &Desktop->ShellHookWindows)
        {
            Current = CONTAINING_RECORD(ListEntry, SHELL_HOOK_WINDOW, ListEntry);
            ListEntry = ListEntry->Flink;
            *cursor++ = Current->hWnd;
        }

        *cursor = NULL; /* Nullterm list */
    }

    return list;
}

BOOL co_IntGetShellMinRect(HWND hWnd, RECTL *prc)
{
    PDESKTOP Desktop = IntGetActiveDesktop();
    HWND *HwndList, *cursor;
    BOOL Found = FALSE;

    if (Desktop == NULL)
        return FALSE;

    HwndList = UserBuildShellHookHwndList(Desktop);
    if (HwndList == NULL)
        return FALSE;

    for (cursor = HwndList; *cursor != NULL && !Found; cursor++)
    {
        ULONG_PTR Result = 0;
        RECTL rc = {0, 0, 0, 0};

        if (!co_IntSendMessageTimeout(*cursor, WM_KLUDGEMINRECT,
                                      (WPARAM)hWnd, (LPARAM)&rc,
                                      SMTO_ABORTIFHUNG, 200, &Result))
            continue;
        if (Result == 0 || rc.right <= rc.left || rc.bottom <= rc.top ||
            rc.right - rc.left > 4096 || rc.bottom - rc.top > 4096 ||
            rc.left < -32000 || rc.top < -32000)
            continue;
        *prc = rc;
        Found = TRUE;
    }

    ExFreePoolWithTag(HwndList, USERTAG_WINDOWLIST);
    return Found;
}

/*
 * Send the Message to the windows registered for ShellHook
 * notifications. The lParam contents depend on the Message. See
 * MSDN for more details (RegisterShellHookWindow)
 */
VOID co_IntShellHookNotify(WPARAM Message, WPARAM wParam, LPARAM lParam)
{
    PDESKTOP Desktop = IntGetActiveDesktop();
    PWND Window;
    HWND* HwndList;

    if (Message != HSHELL_APPCOMMAND && Message != HSHELL_LANGUAGE && wParam != 0 &&
        (Window = ValidateHwndNoErr((HWND)wParam)) != NULL && Window->head.rpdesk != NULL)
    {
        Desktop = Window->head.rpdesk;
    }

    if (!gpsi->uiShellMsg)
    {
        gpsi->uiShellMsg = IntAddAtom(L"SHELLHOOK");

        TRACE("MsgType = %x\n", gpsi->uiShellMsg);
        if (!gpsi->uiShellMsg)
            ERR("LastError: %x\n", EngGetLastError());
    }

    if (!Desktop)
    {
        TRACE("IntShellHookNotify: No desktop!\n");
        return;
    }

    // Allow other devices have a shot at foreground.
    if (Message == HSHELL_APPCOMMAND) ptiLastInput = NULL;

    // FIXME: System Tray Support.

    HwndList = UserBuildShellHookHwndList(Desktop);
    if (HwndList)
    {
        HWND* cursor = HwndList;
        LPARAM shellhookparam = (Message == HSHELL_LANGUAGE || Message == HSHELL_APPCOMMAND)
                                ? lParam : (LPARAM)wParam;

        for (; *cursor; cursor++)
        {
            TRACE("Sending notify\n");
            UserPostMessage(*cursor,
                            gpsi->uiShellMsg,
                            Message,
                            shellhookparam);
/*            co_IntPostOrSendMessage(*cursor,
                                    gpsi->uiShellMsg,
                                    Message,
                                    shellhookparam);*/
        }

        ExFreePoolWithTag(HwndList, USERTAG_WINDOWLIST);
    }

    if (ISITHOOKED(WH_SHELL) && Message != HSHELL_FULLSCREENENTER && Message != HSHELL_FULLSCREENEXIT)
    {
        co_HOOK_CallHooks(WH_SHELL, Message, wParam, lParam);
    }
}

/*
 * Add the window to the ShellHookWindows list. The windows
 * on that list get notifications that are important to shell
 * type applications.
 *
 * TODO: Validate the window? I'm not sure if sending these messages to
 * an unsuspecting application that is not your own is a nice thing to do.
 */
BOOL IntRegisterShellHookWindow(HWND hWnd)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    PDESKTOP Desktop = pti->rpdesk;
    PSHELL_HOOK_WINDOW Entry;

    TRACE("IntRegisterShellHookWindow\n");

    /* First deregister the window, so we can be sure it's never twice in the
     * list.
     */
    IntDeRegisterShellHookWindow(hWnd);

    Entry = ExAllocatePoolWithTag(PagedPool,
                                  sizeof(SHELL_HOOK_WINDOW),
                                  TAG_WINSTA);

    if (!Entry)
        return FALSE;

    Entry->hWnd = hWnd;

    InsertTailList(&Desktop->ShellHookWindows, &Entry->ListEntry);

    return TRUE;
}

/*
 * Remove the window from the ShellHookWindows list. The windows
 * on that list get notifications that are important to shell
 * type applications.
 */
BOOL IntDeRegisterShellHookWindow(HWND hWnd)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    PWND Window = UserGetObjectNoErr(gHandleTable, hWnd, TYPE_WINDOW);
    PDESKTOP Desktop = Window ? Window->head.rpdesk : (pti ? pti->rpdesk : NULL);
    PLIST_ENTRY ListEntry;
    PSHELL_HOOK_WINDOW Current;

    // FIXME: This probably shouldn't happen, but it does
    if (Desktop == NULL)
    {
        Desktop = IntGetActiveDesktop();
        if (Desktop == NULL)
            return FALSE;
    }

    ListEntry = Desktop->ShellHookWindows.Flink;
    while (ListEntry != &Desktop->ShellHookWindows)
    {
        Current = CONTAINING_RECORD(ListEntry, SHELL_HOOK_WINDOW, ListEntry);
        ListEntry = ListEntry->Flink;
        if (Current->hWnd == hWnd)
        {
            RemoveEntryList(&Current->ListEntry);
            ExFreePoolWithTag(Current, TAG_WINSTA);
            return TRUE;
        }
    }

    return FALSE;
}

static VOID
IntFreeDesktopHeap(IN OUT PDESKTOP Desktop)
{
    if (Desktop->pheapDesktop != NULL)
    {
        UserForgetHeapSection(Desktop->pheapDesktop);
        MmUnmapViewInSessionSpace(Desktop->pheapDesktop);
        Desktop->pheapDesktop = NULL;
    }

    if (Desktop->hsectionDesktop != NULL)
    {
        ObDereferenceObject(Desktop->hsectionDesktop);
        Desktop->hsectionDesktop = NULL;
    }
}

/* Each monitor size gets its own scaled copy of the wallpaper */
#define SCALED_WALLPAPER_CACHE 4

typedef struct _SCALED_WALLPAPER
{
    HBITMAP hbm;
    HANDLE hbmSource;
    RECTL rcSource;
    SIZEL sizl;
    PPDEVOBJ ppdev;
} SCALED_WALLPAPER;

static SCALED_WALLPAPER gScaledWallpaper[SCALED_WALLPAPER_CACHE];
static ULONG giScaledWallpaperNext;

static VOID
IntFreeScaledWallpaperEntry(
    _Inout_ SCALED_WALLPAPER *Entry)
{
    if (Entry->hbm == NULL)
        return;
    GreSetObjectOwner(Entry->hbm, GDI_OBJ_HMGR_POWNED);
    GreDeleteObject(Entry->hbm);
    Entry->hbm = NULL;
}

static VOID
IntFreeScaledWallpaper(VOID)
{
    ULONG i;

    for (i = 0; i < SCALED_WALLPAPER_CACHE; i++)
        IntFreeScaledWallpaperEntry(&gScaledWallpaper[i]);
}

static HBITMAP
IntCreateScaledWallpaperBitmap(
    _In_ PPDEVOBJ ppdev,
    _In_ INT cx,
    _In_ INT cy)
{
    HBITMAP hbm;
    PSURFACE psurf;
    PPALETTE ppal;

    hbm = GreCreateBitmap(cx, cy, 1, ppdev->gdiinfo.cBitsPixel, NULL);
    if (hbm == NULL)
        return NULL;
    psurf = SURFACE_ShareLockSurface(hbm);
    if (psurf == NULL)
    {
        GreDeleteObject(hbm);
        return NULL;
    }
    ppal = PALETTE_ShareLockPalette(ppdev->devinfo.hpalDefault);
    if (ppal != NULL)
    {
        SURFACE_vSetPalette(psurf, ppal);
        PALETTE_ShareUnlockPalette(ppal);
    }
    psurf->flags = API_BITMAP;
    psurf->SurfObj.hdev = (HDEV)ppdev;
    SURFACE_ShareUnlockSurface(psurf);
    return hbm;
}

static BOOL
IntDrawScaledWallpaper(
    _In_ HDC hDC,
    _In_ HDC hWallpaperDC,
    _In_ INT x,
    _In_ INT y,
    _In_ INT cx,
    _In_ INT cy,
    _In_ INT xSrc,
    _In_ INT ySrc,
    _In_ INT cxSrc,
    _In_ INT cySrc)
{
    SCALED_WALLPAPER *Entry;
    HDC hScaledDC;
    HBITMAP hOldBitmap;
    PPDEVOBJ ppdev;
    PDC pdc;
    BOOL Ret;
    ULONG i;

    if (!UserIsEnteredExclusive() || cx <= 0 || cy <= 0)
        return NtGdiStretchBlt(hDC, x, y, cx, cy, hWallpaperDC, xSrc, ySrc, cxSrc, cySrc, SRCCOPY, CLR_INVALID);

    pdc = DC_LockDc(hDC);
    if (pdc == NULL)
        return FALSE;
    ppdev = pdc->ppdev;
    DC_UnlockDc(pdc);

    Entry = NULL;
    for (i = 0; i < SCALED_WALLPAPER_CACHE && Entry == NULL; i++)
    {
        if (gScaledWallpaper[i].hbm != NULL && gScaledWallpaper[i].ppdev == ppdev &&
            gScaledWallpaper[i].hbmSource == gspv.hbmWallpaper &&
            gScaledWallpaper[i].sizl.cx == cx && gScaledWallpaper[i].sizl.cy == cy &&
            gScaledWallpaper[i].rcSource.left == xSrc && gScaledWallpaper[i].rcSource.top == ySrc &&
            gScaledWallpaper[i].rcSource.right == xSrc + cxSrc && gScaledWallpaper[i].rcSource.bottom == ySrc + cySrc)
        {
            Entry = &gScaledWallpaper[i];
        }
    }

    hScaledDC = NtGdiCreateCompatibleDC(hDC);
    if (hScaledDC == NULL)
        return NtGdiStretchBlt(hDC, x, y, cx, cy, hWallpaperDC, xSrc, ySrc, cxSrc, cySrc, SRCCOPY, CLR_INVALID);

    if (Entry == NULL)
    {
        HBITMAP hbmScaled = IntCreateScaledWallpaperBitmap(ppdev, cx, cy);

        hOldBitmap = hbmScaled ? NtGdiSelectBitmap(hScaledDC, hbmScaled) : NULL;
        if (hOldBitmap != NULL)
        {
            GreSetStretchBltMode(hScaledDC, HALFTONE);
            if (NtGdiStretchBlt(hScaledDC, 0, 0, cx, cy, hWallpaperDC, xSrc, ySrc, cxSrc, cySrc, SRCCOPY, CLR_INVALID))
            {
                NtGdiSelectBitmap(hScaledDC, hOldBitmap);
                GreSetObjectOwner(hbmScaled, GDI_OBJ_HMGR_PUBLIC);
                Entry = &gScaledWallpaper[giScaledWallpaperNext];
                giScaledWallpaperNext = (giScaledWallpaperNext + 1) % SCALED_WALLPAPER_CACHE;
                IntFreeScaledWallpaperEntry(Entry);
                Entry->hbm = hbmScaled;
                Entry->hbmSource = gspv.hbmWallpaper;
                Entry->rcSource.left = xSrc;
                Entry->rcSource.top = ySrc;
                Entry->rcSource.right = xSrc + cxSrc;
                Entry->rcSource.bottom = ySrc + cySrc;
                Entry->sizl.cx = cx;
                Entry->sizl.cy = cy;
                Entry->ppdev = ppdev;
                hbmScaled = NULL;
            }
            else
            {
                NtGdiSelectBitmap(hScaledDC, hOldBitmap);
            }
        }
        if (hbmScaled != NULL)
            GreDeleteObject(hbmScaled);
    }

    hOldBitmap = Entry != NULL ? NtGdiSelectBitmap(hScaledDC, Entry->hbm) : NULL;
    if (hOldBitmap != NULL)
    {
        Ret = NtGdiBitBlt(hDC, x, y, cx, cy, hScaledDC, 0, 0, SRCCOPY, CLR_INVALID, 0);
        NtGdiSelectBitmap(hScaledDC, hOldBitmap);
    }
    else
    {
        Ret = NtGdiStretchBlt(hDC, x, y, cx, cy, hWallpaperDC, xSrc, ySrc, cxSrc, cySrc, SRCCOPY, CLR_INVALID);
    }
    NtGdiDeleteObjectApp(hScaledDC);
    return Ret;
}

/* Paints the wallpaper on one monitor, laid out for that monitor's size */
static BOOL
IntPaintWallpaper(
    _In_ HDC hDC,
    _In_ const RECTL *prclMonitor,
    _In_ const RECTL *prclClip,
    _In_ HBRUSH DesktopBrush)
{
    SIZE sz;
    RECTL Rect;
    int x, y;
    int scaledWidth = 0, scaledHeight = 0;
    int wallpaperX = 0, wallpaperY = 0, wallpaperWidth = 0, wallpaperHeight = 0;
    HDC hWallpaperDC;
    HBRUSH PreviousBrush;
    HBITMAP hOldBitmap;
    INT OldStretchMode = 0;
    BOOL RestoreStretchMode = FALSE;

    if (!RECTL_bIntersectRect(&Rect, prclMonitor, prclClip))
        return FALSE;
    sz.cx = prclMonitor->right - prclMonitor->left;
    sz.cy = prclMonitor->bottom - prclMonitor->top;

    if (gspv.WallpaperMode == wmFit ||
        gspv.WallpaperMode == wmFill)
    {
        int scaleNum, scaleDen;

        // Precision improvement over ((sz.cx / gspv.cxWallpaper) > (sz.cy / gspv.cyWallpaper))
        if ((sz.cx * gspv.cyWallpaper) > (sz.cy * gspv.cxWallpaper))
        {
            scaleNum = gspv.WallpaperMode == wmFit ? sz.cy : sz.cx;
            scaleDen = gspv.WallpaperMode == wmFit ? gspv.cyWallpaper : gspv.cxWallpaper;
        }
        else
        {
            scaleNum = gspv.WallpaperMode == wmFit ? sz.cx : sz.cy;
            scaleDen = gspv.WallpaperMode == wmFit ? gspv.cxWallpaper : gspv.cyWallpaper;
        }

        scaledWidth = EngMulDiv(gspv.cxWallpaper, scaleNum, scaleDen);
        scaledHeight = EngMulDiv(gspv.cyWallpaper, scaleNum, scaleDen);

        if (gspv.WallpaperMode == wmFill)
        {
            wallpaperX = (((scaledWidth - sz.cx) * gspv.cxWallpaper) / (2 * scaledWidth));
            wallpaperY = (((scaledHeight - sz.cy) * gspv.cyWallpaper) / (2 * scaledHeight));

            wallpaperWidth = (sz.cx * gspv.cxWallpaper) / scaledWidth;
            wallpaperHeight = (sz.cy * gspv.cyWallpaper) / scaledHeight;
        }
    }

    if (gspv.WallpaperMode == wmStretch ||
        gspv.WallpaperMode == wmTile ||
        gspv.WallpaperMode == wmFill)
    {
        x = 0;
        y = 0;
    }
    else if (gspv.WallpaperMode == wmFit)
    {
        x = (sz.cx - scaledWidth) / 2;
        y = (sz.cy - scaledHeight) / 2;
    }
    else
    {
        /* Find the upper left corner, can be negative if the bitmap is bigger than the screen */
        x = (sz.cx / 2) - (gspv.cxWallpaper / 2);
        y = (sz.cy / 2) - (gspv.cyWallpaper / 2);
    }

    hWallpaperDC = NtGdiCreateCompatibleDC(hDC);
    if (hWallpaperDC == NULL)
        return FALSE;

    /* Fill in the area that the bitmap is not going to cover */
    if (x > 0 || y > 0)
    {
        /* FIXME: Clip out the bitmap
           can be replaced with "NtGdiPatBlt(hDC, x, y, gspv.cxWallpaper, gspv.cyWallpaper, PATCOPY | DSTINVERT);"
           once we support DSTINVERT */
        PreviousBrush = NtGdiSelectBrush(hDC, DesktopBrush);
        NtGdiPatBlt(hDC, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, PATCOPY);
        NtGdiSelectBrush(hDC, PreviousBrush);
    }
    x += prclMonitor->left;
    y += prclMonitor->top;

    if (gspv.WallpaperMode == wmStretch ||
        gspv.WallpaperMode == wmFit ||
        gspv.WallpaperMode == wmFill)
    {
        OldStretchMode = GreSetStretchBltMode(hDC, HALFTONE);
        RestoreStretchMode = TRUE;
    }
    hOldBitmap = NtGdiSelectBitmap(hWallpaperDC, gspv.hbmWallpaper);

    if (gspv.WallpaperMode == wmStretch)
    {
        IntDrawScaledWallpaper(hDC, hWallpaperDC, x, y, sz.cx, sz.cy, 0, 0, gspv.cxWallpaper, gspv.cyWallpaper);
    }
    else if (gspv.WallpaperMode == wmTile)
    {
        /* Paint the bitmap across the monitor then down */
        for (y = prclMonitor->top; y < Rect.bottom; y += gspv.cyWallpaper)
        {
            for (x = prclMonitor->left; x < Rect.right; x += gspv.cxWallpaper)
            {
                NtGdiBitBlt(hDC, x, y, gspv.cxWallpaper, gspv.cyWallpaper, hWallpaperDC, 0, 0, SRCCOPY,
                            CLR_INVALID, 0);
            }
        }
    }
    else if (gspv.WallpaperMode == wmFit)
    {
        IntDrawScaledWallpaper(hDC, hWallpaperDC, x, y, scaledWidth, scaledHeight, 0, 0, gspv.cxWallpaper,
                               gspv.cyWallpaper);
    }
    else if (gspv.WallpaperMode == wmFill)
    {
        IntDrawScaledWallpaper(hDC, hWallpaperDC, x, y, sz.cx, sz.cy, wallpaperX, wallpaperY, wallpaperWidth,
                               wallpaperHeight);
    }
    else
    {
        NtGdiBitBlt(hDC, x, y, gspv.cxWallpaper, gspv.cyWallpaper, hWallpaperDC, 0, 0, SRCCOPY, CLR_INVALID, 0);
    }
    if (RestoreStretchMode)
        GreSetStretchBltMode(hDC, OldStretchMode);
    NtGdiSelectBitmap(hWallpaperDC, hOldBitmap);
    NtGdiDeleteObjectApp(hWallpaperDC);
    return TRUE;
}

static BOOL
IntPaintDesktopContent(HDC hDC)
{
    static WCHAR s_wszSafeMode[] = L"Safe Mode"; // FIXME: Localize!
#ifdef REMOTE_ASSISTANCE
    static WCHAR s_wszAssistance[64];
#endif

    RECTL Rect;
    HBRUSH DesktopBrush, PreviousBrush;
    HWND hWndDesktop;
    BOOL doPatBlt = TRUE;
    PWND WndDesktop;
    BOOLEAN InSafeMode;

    if (GdiGetClipBox(hDC, &Rect) == ERROR)
        return FALSE;

    hWndDesktop = IntGetDesktopWindow(); // rpdesk->DesktopWindow;

    WndDesktop = UserGetWindowObject(hWndDesktop); // rpdesk->pDeskInfo->spwnd;
    if (!WndDesktop)
        return FALSE;

    /* Retrieve the current SafeMode state */
    InSafeMode = (UserGetSystemMetrics(SM_CLEANBOOT) != 0); // gpsi->aiSysMet[SM_CLEANBOOT];

    if (!InSafeMode)
    {
        DesktopBrush = (HBRUSH)WndDesktop->pcls->hbrBackground;
        if (DesktopBrush && DesktopBrush <= (HBRUSH)(COLOR_MENUBAR + 1))
            DesktopBrush = IntGetSysColorBrush(HandleToUlong(DesktopBrush) - 1);

        if ((gspv.hbmWallpaper == NULL ||
             (gspv.WallpaperMode != wmStretch &&
              gspv.WallpaperMode != wmFit &&
              gspv.WallpaperMode != wmFill)) &&
            UserIsEnteredExclusive())
        {
            IntFreeScaledWallpaper();
        }

        /*
         * Paint desktop background, on each monitor of its own
         */
        if (gspv.hbmWallpaper != NULL)
        {
            RECTL rcMonitors[16];
            UINT cMonitors;
            UINT i;

            cMonitors = min(UserGetMonitorRects(rcMonitors, RTL_NUMBER_OF(rcMonitors)), RTL_NUMBER_OF(rcMonitors));
            if (cMonitors == 0)
            {
                rcMonitors[0] = WndDesktop->rcWindow;
                cMonitors = 1;
            }
            for (i = 0; i < cMonitors; i++)
            {
                if (IntPaintWallpaper(hDC, &rcMonitors[i], &Rect, DesktopBrush))
                    doPatBlt = FALSE;
            }
        }
    }
    else
    {
        /* Black desktop background in Safe Mode */
        DesktopBrush = StockObjects[BLACK_BRUSH];
    }

    /* Background is set to none, clear the screen */
    if (doPatBlt)
    {
        PreviousBrush = NtGdiSelectBrush(hDC, DesktopBrush);
        NtGdiPatBlt(hDC, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, PATCOPY);
        NtGdiSelectBrush(hDC, PreviousBrush);
    }

    /*
     * Display the system version on the desktop background
     */
#ifdef REMOTE_ASSISTANCE
    /* TODO: a key that appears after the desktop was painted shows at the next paint, nothing asks for one */
    if (!*s_wszAssistance && KD_DEBUGGER_ENABLED)
        IntQueryNetworkAssistanceKey(s_wszAssistance, ARRAYSIZE(s_wszAssistance));
#endif

#ifdef REMOTE_ASSISTANCE
    if (InSafeMode || g_AlwaysDisplayVersion || g_PaintDesktopVersion || *s_wszAssistance)
#else
    if (InSafeMode || g_AlwaysDisplayVersion || g_PaintDesktopVersion)
#endif
    {
        NTSTATUS Status;
        static WCHAR wszzVersion[1024] = L"\0";

        /* Only used in normal mode */
        static POLYTEXTW VerStrs[4] = {{0},{0},{0},{0}};
        INT i = 0;
        SIZE_T len;

        HFONT hFont1 = NULL, hFont2 = NULL, hOldFont = NULL;
        COLORREF crText, color_old;
        UINT align_old;
        INT mode_old;
        PDC pdc;

        if (!UserSystemParametersInfo(SPI_GETWORKAREA, 0, &Rect, 0))
        {
            Rect.left = Rect.top = 0;
            Rect.right  = UserGetSystemMetrics(SM_CXSCREEN);
            Rect.bottom = UserGetSystemMetrics(SM_CYSCREEN);
        }
        else
        {
            RECTL_vOffsetRect(&Rect, -Rect.left, -Rect.top);
        }

        /*
         * Set up the fonts (otherwise use default ones)
         */

        /* Font for the principal version string */
        hFont1 = GreCreateFontIndirectW(&gspv.ncm.lfCaptionFont);
        /* Font for the secondary version strings */
        hFont2 = GreCreateFontIndirectW(&gspv.ncm.lfMenuFont);

        if (hFont1)
            hOldFont = NtGdiSelectFont(hDC, hFont1);

        if (gspv.hbmWallpaper == NULL)
        {
            /* Retrieve the brush fill colour */
            // TODO: The following code constitutes "GreGetBrushColor".
            PreviousBrush = NtGdiSelectBrush(hDC, DesktopBrush);
            pdc = DC_LockDc(hDC);
            if (pdc)
            {
                crText = pdc->eboFill.ulRGBColor;
                DC_UnlockDc(pdc);
            }
            else
            {
                crText = RGB(0, 0, 0);
            }
            NtGdiSelectBrush(hDC, PreviousBrush);

            /* Adjust text colour according to the brush */
            if (GetRValue(crText) + GetGValue(crText) + GetBValue(crText) > 128 * 3)
                crText = RGB(0, 0, 0);
            else
                crText = RGB(255, 255, 255);
        }
        else
        {
            /* Always use white when the text is displayed on top of a wallpaper */
            crText = RGB(255, 255, 255);
        }

        color_old = IntGdiSetTextColor(hDC, crText);
        align_old = IntGdiSetTextAlign(hDC, TA_RIGHT);
        mode_old  = IntGdiSetBkMode(hDC, TRANSPARENT);

        /* Display the system version information */
        if (!*wszzVersion)
        {
            Status = GetSystemVersionString(wszzVersion,
                                            ARRAYSIZE(wszzVersion),
                                            InSafeMode);
            if (!InSafeMode && NT_SUCCESS(Status) && *wszzVersion)
            {
                PWCHAR pstr = wszzVersion;
                for (i = 0; (i < ARRAYSIZE(VerStrs) - 1) && *pstr; ++i)
                {
                    VerStrs[i].n = lstrlenW(pstr);
                    VerStrs[i].lpstr = pstr;
                    pstr += (VerStrs[i].n + 1);
                }
#ifdef REMOTE_ASSISTANCE
                if (*s_wszAssistance)
                {
                    VerStrs[i].n = lstrlenW(s_wszAssistance);
                    VerStrs[i].lpstr = s_wszAssistance;
                }
#endif
            }
        }
        else
        {
            Status = STATUS_SUCCESS;
        }
        if (NT_SUCCESS(Status) && *wszzVersion)
        {
            if (!InSafeMode)
            {
                SIZE Size = {0, 0};
                LONG TotalHeight = 0;

                /* Normal Mode: multiple version information text separated by newlines */
                IntGdiSetTextAlign(hDC, TA_RIGHT | TA_BOTTOM);

                /* Compute the heights of the strings */
                if (hFont1) NtGdiSelectFont(hDC, hFont1);
                for (i = 0; i < ARRAYSIZE(VerStrs); ++i)
                {
                    if (!VerStrs[i].lpstr || !*VerStrs[i].lpstr || (VerStrs[i].n == 0))
                        break;

                    GreGetTextExtentW(hDC, VerStrs[i].lpstr, VerStrs[i].n, &Size, 1);
                    VerStrs[i].y = Size.cy; // Store the string height
                    TotalHeight += Size.cy;

                    /* While the first string was using hFont1, all the others use hFont2 */
                    if (hFont2) NtGdiSelectFont(hDC, hFont2);
                }
                /* The total height must not exceed the screen height */
                TotalHeight = min(TotalHeight, Rect.bottom);

                /* Display the strings */
                if (hFont1) NtGdiSelectFont(hDC, hFont1);
                for (i = 0; i < ARRAYSIZE(VerStrs); ++i)
                {
                    if (!VerStrs[i].lpstr || !*VerStrs[i].lpstr || (VerStrs[i].n == 0))
                        break;

                    TotalHeight -= VerStrs[i].y;
                    GreExtTextOutW(hDC,
                                   Rect.right - 5,
                                   Rect.bottom - TotalHeight - 5,
                                   0, NULL,
                                   VerStrs[i].lpstr,
                                   VerStrs[i].n,
                                   NULL, 0);

                    /* While the first string was using hFont1, all the others use hFont2 */
                    if (hFont2) NtGdiSelectFont(hDC, hFont2);
                }
            }
            else
            {
                if (hFont1) NtGdiSelectFont(hDC, hFont1);

                /* Safe Mode: single version information text in top center */
                len = wcslen(wszzVersion);

                IntGdiSetTextAlign(hDC, TA_CENTER | TA_TOP);
                GreExtTextOutW(hDC, (Rect.right + Rect.left)/2, Rect.top + 3, 0, NULL, wszzVersion, len, NULL, 0);
#ifdef REMOTE_ASSISTANCE
                if (*s_wszAssistance)
                {
                    SIZE Size = {0, 0};

                    GreGetTextExtentW(hDC, wszzVersion, (INT)len, &Size, 1);
                    GreExtTextOutW(hDC, (Rect.right + Rect.left)/2, Rect.top + 3 + Size.cy, 0, NULL,
                                   s_wszAssistance, lstrlenW(s_wszAssistance), NULL, 0);
                }
#endif
            }
        }

        if (InSafeMode)
        {
            if (hFont1) NtGdiSelectFont(hDC, hFont1);

            /* Print Safe Mode text in corners */
            len = wcslen(s_wszSafeMode);

            IntGdiSetTextAlign(hDC, TA_LEFT | TA_TOP);
            GreExtTextOutW(hDC, Rect.left, Rect.top + 3, 0, NULL, s_wszSafeMode, len, NULL, 0);
            IntGdiSetTextAlign(hDC, TA_RIGHT | TA_TOP);
            GreExtTextOutW(hDC, Rect.right, Rect.top + 3, 0, NULL, s_wszSafeMode, len, NULL, 0);
            IntGdiSetTextAlign(hDC, TA_LEFT | TA_BOTTOM);
            GreExtTextOutW(hDC, Rect.left, Rect.bottom - 5, 0, NULL, s_wszSafeMode, len, NULL, 0);
            IntGdiSetTextAlign(hDC, TA_RIGHT | TA_BOTTOM);
            GreExtTextOutW(hDC, Rect.right, Rect.bottom - 5, 0, NULL, s_wszSafeMode, len, NULL, 0);
        }

        IntGdiSetBkMode(hDC, mode_old);
        IntGdiSetTextAlign(hDC, align_old);
        IntGdiSetTextColor(hDC, color_old);

        if (hFont2)
            GreDeleteObject(hFont2);

        if (hFont1)
        {
            NtGdiSelectFont(hDC, hOldFont);
            GreDeleteObject(hFont1);
        }
    }

    return TRUE;
}

BOOL FASTCALL
IntPaintDesktop(HDC hDC)
{
    RECTL Rect;
    PDC Dc;
    HDC BufferDc;
    HBITMAP Bitmap, OldBitmap;
    BOOL BufferDisplay, Result;
    INT ClipType;
    FLONG TransformFlags;

    ClipType = GdiGetClipBox(hDC, &Rect);
    if (ClipType == ERROR)
        return FALSE;
    if (ClipType == NULLREGION)
        return TRUE;

    Dc = DC_LockDc(hDC);
    if (!Dc)
        return FALSE;
    TransformFlags = DC_pmxWorldToDevice(Dc)->flAccel;
    BufferDisplay = Dc->dctype == DCTYPE_DIRECT &&
                    (TransformFlags & (XFORM_SCALE | XFORM_UNITY)) == (XFORM_SCALE | XFORM_UNITY);
    DC_UnlockDc(Dc);

    /* Memory DCs are already buffered. Preserve the caller's mapping for
     * scaled or rotated DCs; ordinary desktop DCs only translate pixels. */
    if (!BufferDisplay)
        return IntPaintDesktopContent(hDC);

    BufferDc = NtGdiCreateCompatibleDC(hDC);
    if (!BufferDc)
        return IntPaintDesktopContent(hDC);

    Bitmap = NtGdiCreateCompatibleBitmap(hDC, Rect.right - Rect.left, Rect.bottom - Rect.top);
    OldBitmap = Bitmap ? NtGdiSelectBitmap(BufferDc, Bitmap) : NULL;
    if (!OldBitmap)
    {
        if (Bitmap)
            GreDeleteObject(Bitmap);
        IntGdiDeleteDC(BufferDc, FALSE);
        return IntPaintDesktopContent(hDC);
    }

    /* Wallpaper erasure and the individual watermark glyphs must not reach
     * scan-out separately. Render the complete damaged area before copying
     * it to the display, retaining the destination's exact clipping region. */
    GreSetViewportOrgEx(BufferDc, -Rect.left, -Rect.top, NULL);
    Result = IntPaintDesktopContent(BufferDc);
    if (Result)
        Result = NtGdiBitBlt(hDC, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, BufferDc, Rect.left, Rect.top, SRCCOPY, 0, 0);

    NtGdiSelectBitmap(BufferDc, OldBitmap);
    GreDeleteObject(Bitmap);
    IntGdiDeleteDC(BufferDc, FALSE);
    return Result;
}

static NTSTATUS
UserInitializeDesktop(PDESKTOP pdesk, PUNICODE_STRING DesktopName, PWINSTATION_OBJECT pwinsta)
{
    static const UNICODE_STRING WinlogonDesktop = RTL_CONSTANT_STRING(L"Winlogon");
    PVOID DesktopHeapSystemBase = NULL;
    ULONG_PTR HeapSize;
    SIZE_T DesktopInfoSize;
    ULONG i;

    TRACE("UserInitializeDesktop desktop 0x%p with name %wZ\n", pdesk, DesktopName);

    /* Set desktop size, based on whether the WinSta is interactive or not */
    if (pwinsta == UserGetInputWindowStation(PsGetCurrentProcess()))
    {
        /* Check if the Desktop is named "Winlogon" */
        if (RtlEqualUnicodeString(DesktopName, &WinlogonDesktop, TRUE))
        {
            HeapSize = gdwWinlogonSectionSize * 1024;
        }
        else
        {
            HeapSize = gdwDesktopSectionSize * 1024;
        }
    }
    else
    {
        HeapSize = gdwNOIOSectionSize * 1024;
    }

    ObReferenceObject(pwinsta);
    pdesk->rpwinstaParent = pwinsta;
    ExMarkWin32Resource(pdesk, DESKTOP_RESOURCE_PARENT);

    /* Create the desktop heap */
    pdesk->hsectionDesktop = NULL;
    pdesk->pheapDesktop = UserCreateHeap(&pdesk->hsectionDesktop,
                                         &DesktopHeapSystemBase,
                                         HeapSize);
    if (pdesk->pheapDesktop == NULL)
    {
        ERR("Failed to create desktop heap!\n");
        return STATUS_NO_MEMORY;
    }
    pdesk->ulHeapSize = HeapSize;
    ExMarkWin32Resource(pdesk, DESKTOP_RESOURCE_HEAP);

    /* Create DESKTOPINFO */
    DesktopInfoSize = sizeof(DESKTOPINFO) + DesktopName->Length + sizeof(WCHAR);
    if (!UserTestStationHook(L"LiberNTDesktopInfoFail", pdesk->dwSessionId))
    {
        pdesk->pDeskInfo = RtlAllocateHeap(pdesk->pheapDesktop,
                                           HEAP_NO_SERIALIZE | HEAP_ZERO_MEMORY,
                                           DesktopInfoSize);
    }
    if (pdesk->pDeskInfo == NULL)
    {
        ERR("Failed to create the DESKTOP structure!\n");
        return STATUS_NO_MEMORY;
    }
    ExMarkWin32Resource(pdesk, DESKTOP_RESOURCE_INFO);

    /* Initialize the DESKTOPINFO */
    pdesk->pDeskInfo->pvDesktopBase = DesktopHeapSystemBase;
    pdesk->pDeskInfo->pvDesktopLimit = (PVOID)((ULONG_PTR)DesktopHeapSystemBase + HeapSize);
    RtlCopyMemory(pdesk->pDeskInfo->szDesktopName,
                  DesktopName->Buffer,
                  DesktopName->Length + sizeof(WCHAR));
    for (i = 0; i < NB_HOOKS; i++)
    {
        InitializeListHead(&pdesk->pDeskInfo->aphkStart[i]);
    }

    InitializeListHead(&pdesk->ShellHookWindows);
    InitializeListHead(&pdesk->PtiList);

    /* A desktop is linked only once it is complete: the name lookup reads every linked desktop's info */
    ASSERT(UserIsEnteredExclusive());
    InsertTailList(&pwinsta->DesktopListHead, &pdesk->ListEntry);
    ExMarkWin32Resource(pdesk, DESKTOP_RESOURCE_LINK);

    return STATUS_SUCCESS;
}

/* SYSCALLS *******************************************************************/

/*
 * NtUserCreateDesktop
 *
 * Creates a new desktop.
 *
 * Parameters
 *    poaAttribs
 *       Object Attributes.
 *
 *    lpszDesktopDevice
 *       Name of the device.
 *
 *    pDeviceMode
 *       Device Mode.
 *
 *    dwFlags
 *       Interaction flags.
 *
 *    dwDesiredAccess
 *       Requested type of access.
 *
 *
 * Return Value
 *    If the function succeeds, the return value is a handle to the newly
 *    created desktop. If the specified desktop already exists, the function
 *    succeeds and returns a handle to the existing desktop. When you are
 *    finished using the handle, call the CloseDesktop function to close it.
 *    If the function fails, the return value is NULL.
 *
 * Status
 *    @implemented
 */


static
VOID
IntRollbackDesktopConstruction(
    _Inout_ PDESKTOP Desktop)
{
    ASSERT(UserIsEnteredExclusive());
    /* The partly built desktop leaves the station and hands its roots to the destroy queue before it is marked failed */
    if (!(Desktop->dwDTFlags & DF_DYING))
        IntRetireDesktopLocked(Desktop);
    ExSetWin32ObjectLife(Desktop, ExWin32LifeFailed);
}

NTSTATUS
FASTCALL
IntCreateDesktop(
    OUT HDESK* phDesktop,
    IN POBJECT_ATTRIBUTES ObjectAttributes,
    IN KPROCESSOR_MODE AccessMode,
    IN PUNICODE_STRING lpszDesktopDevice OPTIONAL,
    IN LPDEVMODEW lpdmw OPTIONAL,
    IN DWORD dwFlags,
    IN ACCESS_MASK dwDesiredAccess)
{
    NTSTATUS Status;
    PDESKTOP pdesk = NULL;
    HDESK hDesk = NULL;
    DESKTOP_CREATE_CONTEXT Context;
    UNICODE_STRING ClassName;
    LARGE_STRING WindowName;
    BOOL NoHooks = FALSE;
    PWND pWnd = NULL;
    CREATESTRUCTW Cs;
    PTHREADINFO ptiCurrent;
    PCLS pcls;

    TRACE("Enter IntCreateDesktop\n");

    RtlZeroMemory(&Context, sizeof(Context));

    ASSERT(UserIsEnteredExclusive());

    ASSERT(phDesktop);
    *phDesktop = NULL;

    ptiCurrent = PsGetCurrentThreadWin32Thread();
    ASSERT(ptiCurrent);

    /* Turn off hooks when calling any CreateWindowEx from inside win32k */
    NoHooks = (ptiCurrent->TIF_flags & TIF_DISABLEHOOKS);
    ptiCurrent->TIF_flags |= TIF_DISABLEHOOKS;
    ptiCurrent->pClientInfo->dwTIFlags = ptiCurrent->TIF_flags;

    IntTestReleaseRetainedDesktop();

    /* The desktop and message windows belong to the session's desktop thread, which starts with WinSta0 */
    if (UserGetDesktopThread() == NULL)
    {
        Status = STATUS_RETRY;
        goto Quit;
    }

    /*
     * Try to open already existing desktop
     */
    Status = ObOpenObjectByName(ObjectAttributes,
                                ExDesktopObjectType,
                                AccessMode,
                                NULL,
                                dwDesiredAccess,
                                (PVOID)&Context,
                                (PHANDLE)&hDesk);
    pdesk = Context.Desktop;
    ASSERT((pdesk != NULL) == Context.Created);
    if (!NT_SUCCESS(Status))
    {
        ERR("ObOpenObjectByName failed to open/create desktop\n");
        hDesk = NULL;
        goto Quit;
    }

    /* In case the object was not created (eg if it existed), return now */
    if (!Context.Created)
    {
        TRACE("IntCreateDesktop opened desktop %p\n", ObjectAttributes->ObjectName);
        Status = STATUS_SUCCESS;
        goto Quit;
    }
    IntTestDesktopConstructPause(pdesk);

    if (UserGetDesktopThread() == NULL ||
        UserFindSession(pdesk->dwSessionId) == NULL ||
        UserFindSession(pdesk->dwSessionId)->DesktopCleanup != USER_DESKTOP_CLEANUP_NONE)
    {
        ERR("No desktop thread owns the windows of new desktop %p\n", pdesk);
        Status = STATUS_UNSUCCESSFUL;
        goto Quit;
    }

    /* Get the desktop window class. The thread desktop does not belong to any desktop
     * so the classes created there (including the desktop class) are allocated in the shared heap
     * It would cause problems if we used a class that belongs to the caller
     */
    ClassName.Buffer = WC_DESKTOP;
    ClassName.Length = 0;
    pcls = IntGetAndReferenceClass(&ClassName, 0, TRUE);
    if (pcls == NULL)
    {
        ASSERT(FALSE);
        Status = STATUS_UNSUCCESSFUL;
        goto Quit;
    }

    RtlZeroMemory(&WindowName, sizeof(WindowName));
    RtlZeroMemory(&Cs, sizeof(Cs));
    Cs.x = UserGetSystemMetrics(SM_XVIRTUALSCREEN),
    Cs.y = UserGetSystemMetrics(SM_YVIRTUALSCREEN),
    Cs.cx = UserGetSystemMetrics(SM_CXVIRTUALSCREEN),
    Cs.cy = UserGetSystemMetrics(SM_CYVIRTUALSCREEN),
    Cs.style = WS_POPUP|WS_CLIPSIBLINGS|WS_CLIPCHILDREN;
    Cs.hInstance = hModClient; // hModuleWin; // Server side winproc!
    Cs.lpszName = (LPCWSTR) &WindowName;
    Cs.lpszClass = (LPCWSTR) &ClassName;

    /* Use IntCreateWindow instead of co_UserCreateWindowEx because the later expects a thread with a desktop */
    pWnd = IntCreateWindow(&Cs, &WindowName, pcls, NULL, NULL, NULL, pdesk, WINVER);
    if (pWnd == NULL)
    {
        ERR("Failed to create desktop window for the new desktop\n");
        Status = STATUS_UNSUCCESSFUL;
        goto Quit;
    }
    pWnd->fnid = FNID_DESKTOP;
    RECTL_vSetRect(&pWnd->rcWindow, Cs.x, Cs.y, Cs.x + Cs.cx, Cs.y + Cs.cy);
    pWnd->rcClient = pWnd->rcWindow;

    /* Assign the desktop window to the desktop */
    ASSERT(UserIsEnteredExclusive());
    pdesk->DesktopWindow = UserHMGetHandle(pWnd);
    pdesk->pDeskInfo->spwnd = pWnd;
    ExMarkWin32Resource(pdesk, DESKTOP_RESOURCE_WINDOW);

#if DBG
    if (_wcsnicmp(pdesk->pDeskInfo->szDesktopName, L"LntDeskLife", 11) == 0 &&
        UserTestStationHook(L"LiberNTDesktopRootFail", pdesk->dwSessionId))
    {
        Status = STATUS_UNSUCCESSFUL;
        goto Quit;
    }
#endif

    ClassName.Buffer = MAKEINTATOM(gpsi->atomSysClass[ICLS_HWNDMESSAGE]);
    ClassName.Length = 0;
    pcls = IntGetAndReferenceClass(&ClassName, 0, TRUE);
    if (pcls == NULL)
    {
        ASSERT(FALSE);
        Status = STATUS_UNSUCCESSFUL;
        goto Quit;
    }

    RtlZeroMemory(&WindowName, sizeof(WindowName));
    RtlZeroMemory(&Cs, sizeof(Cs));
    Cs.cx = Cs.cy = 100;
    Cs.style = WS_POPUP|WS_CLIPSIBLINGS|WS_CLIPCHILDREN;
    Cs.hInstance = hModClient; // hModuleWin; // Server side winproc!
    Cs.lpszName = (LPCWSTR)&WindowName;
    Cs.lpszClass = (LPCWSTR)&ClassName;
    if (UserTestStationHook(L"LiberNTDesktopMessageFail", pdesk->dwSessionId))
        pWnd = NULL;
    else
        pWnd = IntCreateWindow(&Cs, &WindowName, pcls, NULL, NULL, NULL, pdesk, WINVER);
    if (pWnd == NULL)
    {
        ERR("Failed to create message window for the new desktop\n");
        Status = STATUS_UNSUCCESSFUL;
        goto Quit;
    }
    pWnd->fnid = FNID_MESSAGEWND;
    RECTL_vSetRect(&pWnd->rcWindow, 0, 0, Cs.cx, Cs.cy);
    pWnd->rcClient = pWnd->rcWindow;

    /* Assign the message window to the desktop */
    ASSERT(UserIsEnteredExclusive());
    pdesk->spwndMessage = pWnd;
    ExMarkWin32Resource(pdesk, DESKTOP_RESOURCE_MESSAGE);

    /* Now...
       if !(WinStaObject->Flags & WSF_NOIO) is (not set) for desktop input output mode (see wiki)
       Create Tooltip. Saved in DesktopObject->spwndTooltip.
       Tooltip dwExStyle: WS_EX_TOOLWINDOW|WS_EX_TOPMOST
       hWndParent are spwndMessage. Use hModuleWin for server side winproc!
       The rest is same as message window.
       https://learn.microsoft.com/en-us/windows/win32/controls/tooltip-controls
    */
    ExSetWin32ObjectLife(pdesk, ExWin32LifeReady);
    Status = STATUS_SUCCESS;

Quit:
    if (pdesk != NULL && !NT_SUCCESS(Status))
        IntRollbackDesktopConstruction(pdesk);
    if (!NT_SUCCESS(Status) && hDesk != NULL)
    {
        ObCloseHandle(hDesk, AccessMode);
        hDesk = NULL;
    }
    if (pdesk != NULL)
    {
        ObDereferenceObject(pdesk);
    }
#if DBG
    if (Context.Pin.Registry != NULL)
    {
        ULONG PinSession = Context.Pin.Registry->SessionId;

        UserTestStationSignal(L"LiberNTDesktopPinAdmitted", PinSession, TRUE);
        ExReleaseWin32Pin(&Context.Pin);
        if (Context.Pin.Registry == NULL)
            UserTestStationSignal(L"LiberNTDesktopPinReleased", PinSession, TRUE);
    }
#endif
    ExReleaseWin32Pin(&Context.Pin);
    if (!NoHooks)
    {
        ptiCurrent->TIF_flags &= ~TIF_DISABLEHOOKS;
        ptiCurrent->pClientInfo->dwTIFlags = ptiCurrent->TIF_flags;
    }

    TRACE("Leave IntCreateDesktop, Status 0x%08lx\n", Status);

    if (NT_SUCCESS(Status))
        *phDesktop = hDesk;
    else
        SetLastNtError(Status);
    return Status;
}

VOID
IntSetDesktopHandleProtection(
    _In_ HDESK hDesktop,
    _In_ BOOLEAN ProtectFromClose)
{
    OBJECT_HANDLE_INFORMATION HandleInfo;
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION HandleFlags;
    PVOID Object;

    if (!NT_SUCCESS(ObReferenceObjectByHandle(hDesktop, 0, ExDesktopObjectType, UserMode, &Object, &HandleInfo)))
        return;
    ObDereferenceObject(Object);

    HandleFlags.Inherit = (HandleInfo.HandleAttributes & OBJ_INHERIT) != 0;
    HandleFlags.ProtectFromClose = ProtectFromClose;
    ObSetHandleAttributes(hDesktop, &HandleFlags, KernelMode);
}

HDESK APIENTRY
NtUserCreateDesktop(
    POBJECT_ATTRIBUTES ObjectAttributes,
    PUNICODE_STRING lpszDesktopDevice,
    LPDEVMODEW lpdmw,
    DWORD dwFlags,
    ACCESS_MASK dwDesiredAccess)
{
    NTSTATUS Status;
    HDESK hDesk;
    HDESK Ret = NULL;

    TRACE("Enter NtUserCreateDesktop\n");
    UserEnterExclusive();

    if (IntIsJobUiLimited(JOB_OBJECT_UILIMIT_DESKTOP))
    {
        UserLeave();
        EngSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    Status = IntCreateDesktop(&hDesk,
                              ObjectAttributes,
                              UserMode,
                              lpszDesktopDevice,
                              lpdmw,
                              dwFlags,
                              dwDesiredAccess);
    if (!NT_SUCCESS(Status))
    {
        ERR("IntCreateDesktop failed, Status 0x%08lx\n", Status);
        // SetLastNtError(Status);
        goto Exit; // Return NULL
    }

    IntSetDesktopHandleProtection(hDesk, TRUE);
    Ret = hDesk;

Exit:
    TRACE("Leave NtUserCreateDesktop, ret=0x%p\n", Ret);
    UserLeave();
    return Ret;
}

/*
 * NtUserOpenDesktop
 *
 * Opens an existing desktop.
 *
 * Parameters
 *    lpszDesktopName
 *       Name of the existing desktop.
 *
 *    dwFlags
 *       Interaction flags.
 *
 *    dwDesiredAccess
 *       Requested type of access.
 *
 * Return Value
 *    Handle to the desktop or zero on failure.
 *
 * Status
 *    @implemented
 */

HDESK APIENTRY
NtUserOpenDesktop(
    POBJECT_ATTRIBUTES ObjectAttributes,
    DWORD dwFlags,
    ACCESS_MASK dwDesiredAccess)
{
    NTSTATUS Status;
    HDESK Desktop;

    dwDesiredAccess |= DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS;

    Status = ObOpenObjectByName(
                 ObjectAttributes,
                 ExDesktopObjectType,
                 UserMode,
                 NULL,
                 dwDesiredAccess,
                 NULL,
                 (HANDLE*)&Desktop);

    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to open desktop\n");
        SetLastNtError(Status);
        return NULL;
    }

    TRACE("Opened desktop with handle 0x%p\n", Desktop);

    IntSetDesktopHandleProtection(Desktop, TRUE);
    return Desktop;
}

HDESK UserOpenInputDesktop(DWORD dwFlags,
                           BOOL fInherit,
                           ACCESS_MASK dwDesiredAccess)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    NTSTATUS Status;
    ULONG HandleAttributes = 0;
    HDESK hdesk = NULL;

    if (!gpdeskInputDesktop)
    {
        return NULL;
    }

    if (pti->ppi->prpwinsta != UserGetDisplayInputWindowStation())
    {
        ERR("Tried to open input desktop from non interactive winsta!\n");
        EngSetLastError(ERROR_INVALID_FUNCTION);
        return NULL;
    }

    if (fInherit) HandleAttributes = OBJ_INHERIT;
    dwDesiredAccess |= DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS;

    /* Create a new handle to the object */
    Status = ObOpenObjectByPointer(
                 gpdeskInputDesktop,
                 HandleAttributes,
                 NULL,
                 dwDesiredAccess,
                 ExDesktopObjectType,
                 UserMode,
                 (PHANDLE)&hdesk);

    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to open input desktop object\n");
        SetLastNtError(Status);
    }

    return hdesk;
}

/*
 * NtUserOpenInputDesktop
 *
 * Opens the input (interactive) desktop.
 *
 * Parameters
 *    dwFlags
 *       Interaction flags.
 *
 *    fInherit
 *       Inheritance option.
 *
 *    dwDesiredAccess
 *       Requested type of access.
 *
 * Return Value
 *    Handle to the input desktop or zero on failure.
 *
 * Status
 *    @implemented
 */

HDESK APIENTRY
NtUserOpenInputDesktop(
    DWORD dwFlags,
    BOOL fInherit,
    ACCESS_MASK dwDesiredAccess)
{
    HDESK hdesk;

    UserEnterExclusive();
    TRACE("Enter NtUserOpenInputDesktop gpdeskInputDesktop 0x%p\n", gpdeskInputDesktop);

    hdesk = UserOpenInputDesktop(dwFlags, fInherit, dwDesiredAccess);
    if (hdesk)
        IntSetDesktopHandleProtection(hdesk, TRUE);

    TRACE("NtUserOpenInputDesktop returning 0x%p\n", hdesk);
    UserLeave();
    return hdesk;
}

/*
 * NtUserCloseDesktop
 *
 * Closes a desktop handle.
 *
 * Parameters
 *    hDesktop
 *       Handle to the desktop.
 *
 * Return Value
 *   Status
 *
 * Remarks
 *   The desktop handle can be created with NtUserCreateDesktop or
 *   NtUserOpenDesktop. This function will fail if any thread in the calling
 *   process is using the specified desktop handle or if the handle refers
 *   to the initial desktop of the calling process.
 *
 * Status
 *    @implemented
 */

BOOL APIENTRY
NtUserCloseDesktop(HDESK hDesktop)
{
    PDESKTOP pdesk;
    NTSTATUS Status;
    BOOL Ret = FALSE;

    TRACE("NtUserCloseDesktop(0x%p) called\n", hDesktop);
    UserEnterExclusive();

    if (IntIsDesktopHandleInUse(gptiCurrent->ppi, hDesktop))
    {
        ERR("Attempted to close thread desktop\n");
        EngSetLastError(ERROR_BUSY);
        goto Exit; // Return FALSE
    }

    Status = IntValidateDesktopHandle(hDesktop, UserMode, 0, &pdesk);
    if (!NT_SUCCESS(Status))
    {
        ERR("Validation of desktop handle 0x%p failed\n", hDesktop);
        goto Exit; // Return FALSE
    }

    ObDereferenceObject(pdesk);

    IntSetDesktopHandleProtection(hDesktop, FALSE);
    Status = ObCloseHandle(hDesktop, UserMode);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to close desktop handle 0x%p\n", hDesktop);
        SetLastNtError(Status);
        goto Exit; // Return FALSE
    }

    Ret = TRUE;

Exit:
    TRACE("Leave NtUserCloseDesktop, ret=%i\n", Ret);
    UserLeave();
    return Ret;
}

/*
 * NtUserPaintDesktop
 *
 * The NtUserPaintDesktop function fills the clipping region in the
 * specified device context with the desktop pattern or wallpaper. The
 * function is provided primarily for shell desktops.
 *
 * Parameters
 *    hDC
 *       Handle to the device context.
 *
 * Status
 *    @implemented
 */

BOOL APIENTRY
NtUserPaintDesktop(HDC hDC)
{
    BOOL Ret;

    UserEnterExclusive();
    TRACE("Enter NtUserPaintDesktop\n");

    Ret = IntPaintDesktop(hDC);

    TRACE("Leave NtUserPaintDesktop, ret=%i\n", Ret);
    UserLeave();
    return Ret;
}

/*
 * NtUserResolveDesktop
 *
 * The NtUserResolveDesktop function attempts to retrieve valid handles to
 * a desktop and a window station suitable for the specified process.
 * The specified desktop path string is used only as a hint for the resolution.
 *
 * See the description of IntResolveDesktop for more details.
 *
 * Parameters
 *    ProcessHandle
 *       Handle to a user process.
 *
 *    DesktopPath
 *       The desktop path string used as a hint for desktop resolution.
 *
 *    bInherit
 *       Whether or not the returned handles are inheritable.
 *
 *    phWinSta
 *       Pointer to a window station handle.
 *
 * Return Value
 *    Handle to the desktop (direct return value) and
 *    handle to the associated window station (by pointer).
 *    NULL in case of failure.
 *
 * Remarks
 *    Callable by CSRSS only.
 *
 * Status
 *    @implemented
 */

HDESK
NTAPI
NtUserResolveDesktop(
    IN HANDLE ProcessHandle,
    IN PUNICODE_STRING DesktopPath,
    IN BOOL bInherit,
    OUT HWINSTA* phWinSta)
{
    NTSTATUS Status;
    PEPROCESS Process;
    HWINSTA hWinSta = NULL;
    HDESK hDesktop  = NULL;
    UNICODE_STRING CapturedDesktopPath;

    /* Allow only the Console Server to perform this operation (via CSRSS) */
    if (!UserIsCsrProcess(PsGetCurrentProcess()))
        return NULL;

    /* Get the process object the user handle was referencing */
    Status = ObReferenceObjectByHandle(ProcessHandle,
                                       PROCESS_QUERY_INFORMATION,
                                       *PsProcessType,
                                       UserMode,
                                       (PVOID*)&Process,
                                       NULL);
    if (!NT_SUCCESS(Status))
        return NULL;

    UserEnterExclusive();

    _SEH2_TRY
    {
        /* Probe the handle pointer */
        // ProbeForWriteHandle
        ProbeForWrite(phWinSta, sizeof(HWINSTA), sizeof(HWINSTA));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
        _SEH2_YIELD(goto Quit);
    }
    _SEH2_END;

    /* Capture the user desktop path string */
    Status = ProbeAndCaptureUnicodeString(&CapturedDesktopPath,
                                          UserMode,
                                          DesktopPath);
    if (!NT_SUCCESS(Status))
        goto Quit;

    /* Call the internal function */
    Status = IntResolveDesktop(Process,
                               &CapturedDesktopPath,
                               bInherit,
                               &hWinSta,
                               &hDesktop);
    if (!NT_SUCCESS(Status))
    {
        ERR("IntResolveDesktop failed, Status 0x%08lx\n", Status);
        hWinSta  = NULL;
        hDesktop = NULL;
    }

    _SEH2_TRY
    {
        /* Return the window station handle */
        *phWinSta = hWinSta;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();

        /* We failed, close the opened desktop and window station */
        if (hDesktop) ObCloseHandle(hDesktop, UserMode);
        hDesktop = NULL;
        if (hWinSta) ObCloseHandle(hWinSta, UserMode);
    }
    _SEH2_END;

    /* Free the captured string */
    ReleaseCapturedUnicodeString(&CapturedDesktopPath, UserMode);

Quit:
    UserLeave();

    /* Dereference the process object */
    ObDereferenceObject(Process);

    /* Return the desktop handle */
    return hDesktop;
}

/*
 * NtUserSwitchDesktop
 *
 * Sets the current input (interactive) desktop.
 *
 * Parameters
 *    hDesktop
 *       Handle to desktop.
 *
 * Return Value
 *    Status
 *
 * Status
 *    @unimplemented
 */

BOOL APIENTRY
NtUserSwitchDesktop(HDESK hdesk)
{
    PDESKTOP pdesk;
    PDESKTOP pdeskPrevious;
    NTSTATUS Status;
    BOOL bRedrawDesktop;
    BOOL Ret = FALSE;
    EX_WIN32_PIN UsePin = { 0 };

    UserEnterExclusive();
    TRACE("Enter NtUserSwitchDesktop(0x%p)\n", hdesk);

    if (IntIsJobUiLimited(JOB_OBJECT_UILIMIT_DESKTOP))
    {
        UserLeave();
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Status = IntValidateDesktopHandle(hdesk, UserMode, 0, &pdesk);
    if (!NT_SUCCESS(Status))
    {
        ERR("Validation of desktop handle 0x%p failed\n", hdesk);
        goto Exit; // Return FALSE
    }

    Status = ExAdmitWin32ObjectUse(pdesk, &UsePin);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(pdesk);
        SetLastNtError(Status);
        goto Exit; // Return FALSE
    }

    if (PsGetCurrentProcessSessionId() != pdesk->dwSessionId)
    {
        ObDereferenceObject(pdesk);
        ERR("NtUserSwitchDesktop called for a desktop of a different session\n");
        goto Exit; // Return FALSE
    }

    if (!IntDesktopAcceptsThreads(pdesk))
    {
        ObDereferenceObject(pdesk);
        ERR("NtUserSwitchDesktop called for desktop %p, which no longer accepts input\n", pdesk);
        SetLastNtError(STATUS_ACCESS_DENIED);
        goto Exit; // Return FALSE
    }

    if (pdesk->rpwinstaParent != UserGetDisplayInputWindowStation())
    {
        ObDereferenceObject(pdesk);
        ERR("Switching desktop 0x%p denied because desktop doesn't belong to the interactive winsta!\n", hdesk);
        goto Exit; // Return FALSE
    }

    if (pdesk == gpdeskInputDesktop)
    {
        ObDereferenceObject(pdesk);
        WARN("NtUserSwitchDesktop called for active desktop\n");
        Ret = TRUE;
        goto Exit;
    }

    /*
     * Don't allow applications switch the desktop if it's locked, unless the caller
     * is the logon application itself
     */
    if ((pdesk->rpwinstaParent->Flags & WSS_LOCKED) &&
        !UserIsLogonProcess(PsGetCurrentProcessId()))
    {
        ObDereferenceObject(pdesk);
        ERR("Switching desktop 0x%p denied because the window station is locked!\n", hdesk);
        goto Exit; // Return FALSE
    }

    /* FIXME: Fail if the process is associated with a secured
              desktop such as Winlogon or Screen-Saver */
    /* FIXME: Connect to input device */

    TRACE("Switching from desktop 0x%p to 0x%p\n", gpdeskInputDesktop, pdesk);

    bRedrawDesktop = FALSE;
    pdeskPrevious = gpdeskInputDesktop;

    /* The first time SwitchDesktop is called, gpdeskInputDesktop is NULL */
    if (gpdeskInputDesktop != NULL)
    {
        if (gpdeskInputDesktop->pDeskInfo && gpdeskInputDesktop->pDeskInfo->spwnd &&
            (gpdeskInputDesktop->pDeskInfo->spwnd->style & WS_VISIBLE) == WS_VISIBLE)
            bRedrawDesktop = TRUE;

        /* Hide the previous desktop window */
        IntHideDesktop(gpdeskInputDesktop);
    }

    /* Set the active desktop in the desktop's window station. */
    pdesk->rpwinstaParent->ActiveDesktop = pdesk;

    /* Set the global state. */
    gpdeskInputDesktop = pdesk;
    IntSetInputDesktopForeground(pdesk);
    IntGetSysCursorInfo()->bClipped = FALSE;

    /* Show the new desktop window */
    co_IntShowDesktop(pdesk, UserGetSystemMetrics(SM_CXVIRTUALSCREEN), UserGetSystemMetrics(SM_CYVIRTUALSCREEN), bRedrawDesktop);
    UserNotifyDesktopDisplayChange(pdesk);

    if (!gpmdev)
        co_IntGraphicsCheck(TRUE);

    // TODO: Request hard-error popups to be respawned to the new desktop.

    /* Notify waiters that a desktop has been switched on the
     * interactive window station: pulse the legacy (NT 3.5+)
     * event and send the desktop-switch notification (Vista+) */
    KePulseEvent(gpDisplaySession->DesktopSwitchEvent, EVENT_INCREMENT, FALSE);
    IntNotifyWinEvent(EVENT_SYSTEM_DESKTOPSWITCH, NULL, OBJID_WINDOW, CHILDID_SELF, 0);

    TRACE("SwitchDesktop gpdeskInputDesktop 0x%p\n", gpdeskInputDesktop);
    if (pdeskPrevious != NULL)
    {
        if (pdeskPrevious != pdesk)
            IntWakeDesktopDestroy(pdeskPrevious);
        ObDereferenceObject(pdeskPrevious);
    }

    Ret = TRUE;

Exit:
    TRACE("Leave NtUserSwitchDesktop, ret=%i\n", Ret);
    ExReleaseWin32Pin(&UsePin);
    UserLeave();
    return Ret;
}

/*
 * NtUserGetThreadDesktop
 *
 * Status
 *    @implemented
 */

HDESK APIENTRY
NtUserGetThreadDesktop(DWORD dwThreadId, HDESK hConsoleDesktop)
{
    HDESK hDesk;
    NTSTATUS Status;
    PTHREADINFO pti;
    PEPROCESS Process;
    PDESKTOP DesktopObject;
    OBJECT_HANDLE_INFORMATION HandleInformation;

    UserEnterShared();
    TRACE("Enter NtUserGetThreadDesktop\n");

    if (!dwThreadId)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        hDesk = NULL;
        goto Quit;
    }

    /* Validate the Win32 thread and retrieve its information */
    pti = IntTID2PTI(UlongToHandle(dwThreadId));
    if (pti)
    {
        /* Get the desktop handle of the thread */
        hDesk = pti->hdesk;
        Process = pti->ppi->peProcess;
    }
    else if (hConsoleDesktop)
    {
        /*
         * The thread may belong to a console, so attempt to use the provided
         * console desktop handle as a fallback. Otherwise this means that the
         * thread is either not Win32 or invalid.
         */
        PUSER_SESSION Session = UserGetCurrentSession();

        hDesk = hConsoleDesktop;
        Process = Session ? Session->CsrProcess : NULL;
    }
    else
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        hDesk = NULL;
        goto Quit;
    }

    if (!hDesk)
    {
        ERR("Desktop information of thread 0x%x broken!?\n", dwThreadId);
        goto Quit;
    }

    if (Process == PsGetCurrentProcess())
    {
        /*
         * Just return the handle, since we queried the desktop handle
         * of a thread running in the same context.
         */
        goto Quit;
    }

    /*
     * We could just use the cached rpdesk instead of looking up the handle,
     * but it may actually be safer to validate the desktop and get a temporary
     * reference to it so that it does not disappear under us (e.g. when the
     * desktop is being destroyed) during the operation.
     */
    /*
     * Switch into the context of the thread we are trying to get
     * the desktop from, so we can use the handle.
     */
    KeAttachProcess(&Process->Pcb);
    Status = ObReferenceObjectByHandle(hDesk,
                                       0,
                                       ExDesktopObjectType,
                                       UserMode,
                                       (PVOID*)&DesktopObject,
                                       &HandleInformation);
    KeDetachProcess();

    if (NT_SUCCESS(Status))
    {
        /*
         * Lookup our handle table if we can find a handle to the desktop object.
         * If not, create one.
         * QUESTION: Do we really need to create a handle in case it doesn't exist??
         */
        hDesk = IntGetDesktopObjectHandle(DesktopObject);

        /* All done, we got a valid handle to the desktop */
        ObDereferenceObject(DesktopObject);
    }
    else
    {
        /* The handle could not be found, there is nothing to get... */
        hDesk = NULL;
    }

    if (!hDesk)
    {
        ERR("Could not retrieve or access desktop for thread 0x%x\n", dwThreadId);
        EngSetLastError(ERROR_ACCESS_DENIED);
    }

Quit:
    TRACE("Leave NtUserGetThreadDesktop, hDesk = 0x%p\n", hDesk);
    UserLeave();
    return hDesk;
}

static NTSTATUS
IntUnmapDesktopView(IN PDESKTOP pdesk)
{
    PPROCESSINFO ppi;
    PW32HEAP_USER_MAPPING HeapMapping, *PrevLink;
    NTSTATUS Status = STATUS_SUCCESS;

    TRACE("IntUnmapDesktopView called for desktop object %p\n", pdesk);

    ppi = PsGetCurrentProcessWin32Process();

    /*
     * Unmap if we're the last thread using the desktop.
     * Start the search at the next mapping: skip the first entry
     * as it must be the global user heap mapping.
     */
    PrevLink = &ppi->HeapMappings.Next;
    HeapMapping = *PrevLink;
    while (HeapMapping != NULL)
    {
        if (HeapMapping->KernelMapping == (PVOID)pdesk->pheapDesktop)
        {
            ASSERT(HeapMapping->Desktop == pdesk);
            ASSERT(HeapMapping->Count != 0);
            if (--HeapMapping->Count == 0)
            {
                *PrevLink = HeapMapping->Next;

                TRACE("ppi 0x%p unmapped heap of desktop 0x%p\n", ppi, pdesk);
                Status = MmUnmapViewOfSection(PsGetCurrentProcess(),
                                              HeapMapping->UserMapping);

                ObDereferenceObject(pdesk);

                UserHeapFree(HeapMapping);
                break;
            }
        }

        PrevLink = &HeapMapping->Next;
        HeapMapping = HeapMapping->Next;
    }

    return Status;
}

VOID
IntUnmapProcessDesktopViews(
    _Inout_ PPROCESSINFO ppi)
{
    PW32HEAP_USER_MAPPING HeapMapping, Next;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(ppi == PsGetCurrentProcessWin32Process());

    HeapMapping = ppi->HeapMappings.Next;
    ppi->HeapMappings.Next = NULL;
    while (HeapMapping != NULL)
    {
        Next = HeapMapping->Next;
        ASSERT(HeapMapping->Desktop != NULL);
        ASSERT(HeapMapping->Count != 0);
        ASSERT(HeapMapping->KernelMapping == (PVOID)HeapMapping->Desktop->pheapDesktop);

        TRACE("ppi 0x%p releases heap of desktop 0x%p at exit\n", ppi, HeapMapping->Desktop);
        MmUnmapViewOfSection(PsGetCurrentProcess(), HeapMapping->UserMapping);
        ObDereferenceObject(HeapMapping->Desktop);
        UserHeapFree(HeapMapping);
        HeapMapping = Next;
    }
}

static NTSTATUS
IntMapDesktopView(IN PDESKTOP pdesk)
{
    PPROCESSINFO ppi;
    PW32HEAP_USER_MAPPING HeapMapping, *PrevLink;
    PVOID UserBase = NULL;
    SIZE_T ViewSize = 0;
    LARGE_INTEGER Offset;
    NTSTATUS Status;

    TRACE("IntMapDesktopView called for desktop object 0x%p\n", pdesk);

    ppi = PsGetCurrentProcessWin32Process();

    /*
     * Find out if another thread already mapped the desktop heap.
     * Start the search at the next mapping: skip the first entry
     * as it must be the global user heap mapping.
     */
    PrevLink = &ppi->HeapMappings.Next;
    HeapMapping = *PrevLink;
    while (HeapMapping != NULL)
    {
        if (HeapMapping->KernelMapping == (PVOID)pdesk->pheapDesktop)
        {
            HeapMapping->Count++;
            return STATUS_SUCCESS;
        }

        PrevLink = &HeapMapping->Next;
        HeapMapping = HeapMapping->Next;
    }

    /* We're the first, map the heap */
    Offset.QuadPart = 0;
    Status = MmMapViewOfSection(pdesk->hsectionDesktop,
                                PsGetCurrentProcess(),
                                &UserBase,
                                0,
                                0,
                                &Offset,
                                &ViewSize,
                                ViewUnmap,
                                SEC_NO_CHANGE,
                                PAGE_READONLY);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to map desktop\n");
        return Status;
    }

    TRACE("ppi 0x%p mapped heap of desktop 0x%p\n", ppi, pdesk);

    /* Add the mapping */
    HeapMapping = UserHeapAlloc(sizeof(*HeapMapping));
    if (HeapMapping == NULL)
    {
        MmUnmapViewOfSection(PsGetCurrentProcess(), UserBase);
        ERR("UserHeapAlloc() failed!\n");
        return STATUS_NO_MEMORY;
    }

    HeapMapping->Next = NULL;
    HeapMapping->KernelMapping = (PVOID)pdesk->pheapDesktop;
    HeapMapping->UserMapping = UserBase;
    HeapMapping->Limit = ViewSize;
    HeapMapping->Count = 1;
    HeapMapping->Desktop = pdesk;
    *PrevLink = HeapMapping;

    ObReferenceObject(pdesk);

    return STATUS_SUCCESS;
}

BOOL
IntSetThreadDesktop(IN HDESK hDesktop,
                    IN BOOL FreeOnFailure)
{
    PDESKTOP pdesk = NULL, pdeskOld;
    PTHREADINFO pti;
    NTSTATUS Status;
    PCLIENTTHREADINFO pctiOld, pctiNew = NULL;
    PCLIENTINFO pci;

    ASSERT(NtCurrentTeb());

    TRACE("IntSetThreadDesktop hDesktop:0x%p, FOF:%i\n",hDesktop, FreeOnFailure);

    pti = PsGetCurrentThreadWin32Thread();
    pci = pti->pClientInfo;

    /* If the caller gave us a desktop, ensure it is valid */
    if (hDesktop != NULL)
    {
        /* Validate the new desktop. */
        Status = IntValidateDesktopHandle(hDesktop, UserMode, 0, &pdesk);
        if (!NT_SUCCESS(Status))
        {
            ERR("Validation of desktop handle 0x%p failed\n", hDesktop);
            return FALSE;
        }

        Status = IntAdmitAssociation(pdesk, pti->ppi->peProcess);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(pdesk);
            SetLastNtError(Status);
            return FALSE;
        }

        if (pti->rpdesk == pdesk)
        {
            pti->hdesk = hDesktop;
            ObDereferenceObject(pdesk);
            return TRUE;
        }

        if (!IntDesktopAcceptsThreads(pdesk))
        {
            ERR("Desktop %p no longer accepts threads\n", pdesk);
            ObDereferenceObject(pdesk);
            SetLastNtError(STATUS_ACCESS_DENIED);
            return FALSE;
        }
    }

    /* Make sure that we don't own any window in the current desktop */
    if (!IsListEmpty(&pti->WindowListHead))
    {
        if (pdesk)
            ObDereferenceObject(pdesk);
        WARN("Attempted to change thread desktop although the thread has windows!\n");
        EngSetLastError(ERROR_BUSY);
        return FALSE;
    }

    /* Desktop is being re-set so clear out foreground. */
    if (pti->rpdesk != pdesk && pti->MessageQueue == gpqForeground)
    {
        // Like above, there shouldn't be any windows, hooks or anything active on this threads desktop!
        IntSetFocusMessageQueue(NULL);
    }

    /* Before doing the switch, map the new desktop heap and allocate the new pcti */
    if (pdesk != NULL)
    {
        Status = IntMapDesktopView(pdesk);
        if (!NT_SUCCESS(Status))
        {
            ERR("Failed to map desktop heap!\n");
            ObDereferenceObject(pdesk);
            SetLastNtError(Status);
            return FALSE;
        }

        pctiNew = DesktopHeapAlloc(pdesk, sizeof(CLIENTTHREADINFO));
        if (pctiNew == NULL)
        {
            ERR("Failed to allocate new pcti\n");
            IntUnmapDesktopView(pdesk);
            ObDereferenceObject(pdesk);
            EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
    }

    /*
     * Processes, in particular Winlogon.exe, that manage window stations
     * (especially the interactive WinSta0 window station) and desktops,
     * may not be able to connect at startup to a window station and have
     * an associated desktop as well, if none exists on the system already.
     * Because creating a new window station does not affect the window station
     * associated to the process, and because neither by associating a window
     * station to the process nor creating a new desktop on it does associate
     * a startup desktop to that process, the process has to actually assigns
     * one of its threads to a desktop so that it gets automatically an assigned
     * startup desktop.
     *
     * This is what actually happens for Winlogon.exe, which is started without
     * any window station and desktop. By creating the first (and therefore
     * interactive) WinSta0 window station, then assigning WinSta0 to itself
     * and creating the Default desktop on it, and then assigning this desktop
     * to its main thread, Winlogon.exe basically does the similar steps that
     * would have been done automatically at its startup if there were already
     * an existing WinSta0 window station and Default desktop.
     *
     * Of course all this must not be done if we are a SYSTEM or CSRSS thread.
     */
    // if (pti->ppi->peProcess != gpepCSRSS)
    if (!(pti->TIF_flags & (TIF_SYSTEMTHREAD | TIF_CSRSSTHREAD)) &&
        pti->ppi->rpdeskStartup == NULL && hDesktop != NULL)
    {
        TRACE("Assigning the initial startup desktop to process %p '%s'\n",
            pti->ppi->peProcess, pti->ppi->peProcess->ImageFileName);

        ObReferenceObject(pdesk);
        pti->ppi->hdeskStartup = hDesktop;
        pti->ppi->rpdeskStartup = pdesk;
    }

    /* free all classes or move them to the shared heap */
    if (pti->rpdesk != NULL)
    {
        if (!IntCheckProcessDesktopClasses(pti->rpdesk, FreeOnFailure))
        {
            ERR("Failed to move process classes to shared heap!\n");
            if (pdesk)
            {
                DesktopHeapFree(pdesk, pctiNew);
                IntUnmapDesktopView(pdesk);
                ObDereferenceObject(pdesk);
            }
            return FALSE;
        }
    }

    pdeskOld = pti->rpdesk;
    if (pti->pcti != &pti->cti)
        pctiOld = pti->pcti;
    else
        pctiOld = NULL;

    /* do the switch */
    if (pdesk != NULL)
    {
        pti->rpdesk = pdesk;
        pti->hdesk = hDesktop;
        pti->pDeskInfo = pti->rpdesk->pDeskInfo;
        pti->pcti = pctiNew;

        pci->ulClientDelta = DesktopHeapGetUserDelta();
        pci->pDeskInfo = (PVOID)((ULONG_PTR)pti->pDeskInfo - pci->ulClientDelta);
        pci->pClientThreadInfo = (PVOID)((ULONG_PTR)pti->pcti - pci->ulClientDelta);

        /* initialize the new pcti */
        if (pctiOld != NULL)
        {
            RtlCopyMemory(pctiNew, pctiOld, sizeof(CLIENTTHREADINFO));
        }
        else
        {
            RtlZeroMemory(pctiNew, sizeof(CLIENTTHREADINFO));
            pctiNew->timeLastRead = EngGetTickCount32();
            pci->fsHooks = pti->fsHooks;
            pci->dwTIFlags = pti->TIF_flags;
        }
    }
    else
    {
        pti->rpdesk = NULL;
        pti->hdesk = NULL;
        pti->pDeskInfo = NULL;
        pti->pcti = &pti->cti; // Always point inside so there will be no crash when posting or sending msg's!
        pci->ulClientDelta = 0;
        pci->pDeskInfo = NULL;
        pci->pClientThreadInfo = NULL;
    }

    /* clean up the old desktop */
    if (pdeskOld != NULL)
    {
        RemoveEntryList(&pti->PtiLink);
        if (IsListEmpty(&pdeskOld->PtiList))
            IntWakeDesktopDestroy(pdeskOld);
        if (pctiOld) DesktopHeapFree(pdeskOld, pctiOld);
        IntUnmapDesktopView(pdeskOld);
        ObDereferenceObject(pdeskOld);
    }

    if (pdesk)
    {
        InsertTailList(&pdesk->PtiList, &pti->PtiLink);
    }

    TRACE("IntSetThreadDesktop: pti 0x%p ppi 0x%p switched from object 0x%p to 0x%p\n", pti, pti->ppi, pdeskOld, pdesk);

    return TRUE;
}

/*
 * NtUserSetThreadDesktop
 *
 * Status
 *    @implemented
 */

BOOL APIENTRY
NtUserSetThreadDesktop(HDESK hDesktop)
{
    BOOL ret = FALSE;

    UserEnterExclusive();

    // FIXME: IntSetThreadDesktop validates the desktop handle, it should happen
    // here too and set the NT error level. Q. Is it necessary to have the validation
    // in IntSetThreadDesktop? Is it needed there too?
    if (hDesktop || (!hDesktop && UserIsCsrProcess(PsGetCurrentProcess())))
        ret = IntSetThreadDesktop(hDesktop, FALSE);

    UserLeave();

    return ret;
}

/* EOF */
