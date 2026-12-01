/*
 *  COPYRIGHT:        See COPYING in the top level directory
 *  PROJECT:          ReactOS Win32k subsystem
 *  PURPOSE:          Window stations
 *  FILE:             win32ss/user/ntuser/winsta.c
 *  PROGRAMER:        Casper S. Hornstrup (chorns@users.sourceforge.net)
 *  TODO:             The process window station is created on
 *                    the first USER32/GDI32 call not related
 *                    to window station/desktop handling
 */

#include <win32k.h>
#include <internal/exwin32reg.h>
DBG_DEFAULT_CHANNEL(UserWinsta);

/* GLOBALS *******************************************************************/

/*
 * The currently active window station. This is the
 * only one interactive window station on the system.
 */

/* Winlogon SAS window */
ULONG gulRemoteSessionId = MAXULONG;

/* Full path to WindowStations directory */

typedef struct _SESSION_NOTIFICATION
{
    LIST_ENTRY Entry;
    PWND Window;
    ULONG Flags;
    ULONG References;
} SESSION_NOTIFICATION, *PSESSION_NOTIFICATION;

static LIST_ENTRY SessionNotificationList = { &SessionNotificationList, &SessionNotificationList };

static PSESSION_NOTIFICATION
IntFindSessionNotification(PWND Window)
{
    PLIST_ENTRY Entry;

    NT_ASSERT(UserIsEnteredExclusive());
    for (Entry = SessionNotificationList.Flink; Entry != &SessionNotificationList; Entry = Entry->Flink)
    {
        PSESSION_NOTIFICATION Notification = CONTAINING_RECORD(Entry, SESSION_NOTIFICATION, Entry);

        if (Notification->Window == Window)
            return Notification;
    }
    return NULL;
}

BOOL FASTCALL
IntRegisterSessionNotification(PWND Window, ULONG Flags)
{
    PSESSION_NOTIFICATION Notification;

    if (Flags > 1)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Notification = IntFindSessionNotification(Window);
    if (Notification)
    {
        if (Notification->References == MAXULONG)
        {
            EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        ++Notification->References;
        return TRUE;
    }

    Notification = ExAllocatePoolWithTag(PagedPool, sizeof(*Notification), TAG_WINSTA);
    if (!Notification)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    /* The USER lock protects this pointer; UserFreeWindow removes the entry. */
    Notification->Window = Window;
    Notification->Flags = Flags;
    Notification->References = 1;
    InsertTailList(&SessionNotificationList, &Notification->Entry);
    return TRUE;
}

BOOL FASTCALL
IntUnregisterSessionNotification(PWND Window, BOOL Destroying)
{
    PSESSION_NOTIFICATION Notification = IntFindSessionNotification(Window);

    if (!Notification)
    {
        if (!Destroying)
            EngSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    if (!Destroying && --Notification->References)
        return TRUE;

    RemoveEntryList(&Notification->Entry);
    ExFreePoolWithTag(Notification, TAG_WINSTA);
    return TRUE;
}

BOOL FASTCALL
IntNotifySessionChange(ULONG Event, ULONG SessionId)
{
    PLIST_ENTRY Entry;

    NT_ASSERT(UserIsEnteredExclusive());
    if (!UserIsLogonProcess(PsGetCurrentProcessId()) ||
        SessionId != PsGetProcessSessionId(PsGetCurrentProcess()))
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (Event < WTS_CONSOLE_CONNECT || Event > WTS_SESSION_TERMINATE)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    switch (Event)
    {
        case WTS_CONSOLE_CONNECT:
            gulRemoteSessionId = MAXULONG;
            RtlSetActiveConsoleId(SessionId);
            break;
        case WTS_CONSOLE_DISCONNECT:
            if (RtlGetActiveConsoleId() == SessionId)
                RtlSetActiveConsoleId(MAXULONG);
            break;
        case WTS_REMOTE_CONNECT:
            gulRemoteSessionId = SessionId;
            break;
    }

    for (Entry = SessionNotificationList.Flink; Entry != &SessionNotificationList; Entry = Entry->Flink)
    {
        PSESSION_NOTIFICATION Notification = CONTAINING_RECORD(Entry, SESSION_NOTIFICATION, Entry);
        PWND Window = Notification->Window;

        if ((Window->state & WNDS_DESTROYED) || (Window->head.pti->TIF_flags & TIF_INCLEANUP))
            continue;
        if (Notification->Flags || PsGetProcessSessionId(Window->head.pti->ppi->peProcess) == SessionId)
            UserSendNotifyMessage(UserHMGetHandle(Window), WM_WTSSESSION_CHANGE, Event, SessionId);
    }
    return TRUE;
}

/* INITIALIZATION FUNCTIONS ****************************************************/

CODE_SEG("INIT")
NTSTATUS
NTAPI
InitWindowStationImpl(VOID)
{
    GENERIC_MAPPING IntWindowStationMapping = { WINSTA_READ,
                                                WINSTA_WRITE,
                                                WINSTA_EXECUTE,
                                                WINSTA_ACCESS_ALL};

    /* Set Winsta Object Attributes */
#ifdef _WIN64
    ExWindowStationObjectType->TypeInfo.DefaultNonPagedPoolCharge = 272;
#else
    ExWindowStationObjectType->TypeInfo.DefaultNonPagedPoolCharge = sizeof(WINSTATION_OBJECT);
#endif
    ExWindowStationObjectType->TypeInfo.GenericMapping = IntWindowStationMapping;
    ExWindowStationObjectType->TypeInfo.ValidAccessMask = WINSTA_ACCESS_ALL;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
UserCreateWinstaDirectory(VOID)
{
    NTSTATUS Status;
    ULONG SessionId;
    OBJECT_ATTRIBUTES ObjectAttributes;
    WCHAR wstrWindowStationsDir[MAX_PATH];
    PSECURITY_DESCRIPTOR DirectorySd;
    PUSER_SESSION Session = UserGetCurrentSession();

    if (!Session)
        return STATUS_UNSUCCESSFUL;

    /* Create the WindowStations directory and cache its path for later use */
    SessionId = Session->SessionId;
    if (SessionId == 0)
    {
        if (!RtlCreateUnicodeString(&Session->WinStaDirName, WINSTA_OBJ_DIR))
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        Status = RtlStringCbPrintfW(wstrWindowStationsDir,
                                    sizeof(wstrWindowStationsDir),
                                    L"%ws\\%lu%ws",
                                    SESSION_DIR,
                                    SessionId,
                                    WINSTA_OBJ_DIR);
        if (!NT_SUCCESS(Status))
            return Status;

        if (!RtlCreateUnicodeString(&Session->WinStaDirName, wstrWindowStationsDir))
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = IntCreateWinstaDirectorySecurity(&DirectorySd);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&ObjectAttributes,
                               &Session->WinStaDirName,
                               OBJ_KERNEL_HANDLE,
                               NULL,
                               DirectorySd);
    Status = ZwCreateDirectoryObject(&Session->WinStaDir, DIRECTORY_CREATE_OBJECT, &ObjectAttributes);
    IntFreeSecurityBuffer(DirectorySd);
    if (!NT_SUCCESS(Status))
        ERR("Could not create %wZ directory (Status 0x%X)\n", &Session->WinStaDirName, Status);
    else
        TRACE("Created directory %wZ for session %lu\n", &Session->WinStaDirName, SessionId);

    return Status;
}

/* OBJECT CALLBACKS ***********************************************************/

static VOID
IntCloseCsrssHandle(
    _Inout_ PUSER_SESSION Session,
    _Inout_ PHANDLE Handle)
{
    PEPROCESS CsrProcess = Session->CsrProcess;
    KAPC_STATE ApcState;

    if (*Handle == NULL)
        return;
    ASSERT(CsrProcess);
    if (!Session->Ending && CsrProcess && NT_SUCCESS(PsAcquireProcessExitSynchronization(CsrProcess)))
    {
        KeStackAttachProcess(&CsrProcess->Pcb, &ApcState);
        ObCloseHandle(*Handle, UserMode);
        KeUnstackDetachProcess(&ApcState);
        PsReleaseProcessExitSynchronization(CsrProcess);
    }
    *Handle = NULL;
}

static NTSTATUS
IntOpenCsrssHandle(
    _Inout_ PUSER_SESSION Session,
    _In_ PVOID Object,
    _In_ POBJECT_TYPE ObjectType,
    _Out_ PHANDLE Handle)
{
    PEPROCESS CsrProcess = Session->CsrProcess;
    KAPC_STATE ApcState;
    NTSTATUS Status;

    *Handle = NULL;
    if (!CsrProcess || !NT_SUCCESS(PsAcquireProcessExitSynchronization(CsrProcess)))
        return STATUS_RETRY;
    KeStackAttachProcess(&CsrProcess->Pcb, &ApcState);
    Status = ObOpenObjectByPointer(Object, 0, NULL, 0, ObjectType, KernelMode, Handle);
    KeUnstackDetachProcess(&ApcState);
    PsReleaseProcessExitSynchronization(CsrProcess);
    return Status;
}

static VOID
IntReleaseDesktopSwitchEvent(
    _Inout_ PUSER_SESSION Session,
    _In_ BOOLEAN Signal)
{
    if (!Session->DesktopSwitchEvent)
    {
        ASSERT(Session->DesktopSwitchEventHandle == NULL);
        return;
    }

    if (Signal)
        KeSetEvent(Session->DesktopSwitchEvent, EVENT_INCREMENT, FALSE);
    ObDereferenceObject(Session->DesktopSwitchEvent);
    Session->DesktopSwitchEvent = NULL;
    IntCloseCsrssHandle(Session, &Session->DesktopSwitchEventHandle);
}

VOID FASTCALL
IntDetachInteractiveState(
    _Inout_ PUSER_SESSION Session,
    _In_ BOOLEAN End,
    _Inout_ PUSER_INTERACTIVE_RELEASE Release)
{
    PWINSTATION_OBJECT WinSta = Session->InputWindowStation;
    PDESKTOP Desktop = gpdeskInputDesktop;

    ASSERT(UserIsEnteredExclusive());
    if (End)
        Session->InteractiveEnded = TRUE;
    if (WinSta == NULL)
    {
        ASSERT(Session->DesktopSwitchEvent == NULL && Session->DesktopSwitchEventHandle == NULL);
        ASSERT(Session->InputWindowStationHandle == NULL);
        return;
    }

    ASSERT(!(WinSta->Flags & WSS_NOIO));
    ASSERT(WinSta->dwSessionId == Session->SessionId);
    ASSERT(Release->Station == NULL && Release->InputDesktop == NULL);

    if (Desktop != NULL && Desktop->rpwinstaParent == WinSta)
    {
        IntHideDesktop(Desktop);
        if (gpqForeground != NULL && gpqForeground == Desktop->ActiveMessageQueue)
            gpqForeground = NULL;
        if (gptiForeground != NULL && gptiForeground->rpdesk == Desktop)
            IntSetForegroundThread(NULL);
        gpdeskInputDesktop = NULL;
        IntWakeDesktopDestroy(Desktop);
        Release->InputDesktop = Desktop;
    }
    WinSta->ActiveDesktop = NULL;
    Session->SasWindow = NULL;
    WinSta->Flags |= WSS_NOIO;
    Session->InputWindowStation = NULL;
    IntReleaseDesktopSwitchEvent(Session, End);
    KeSetEvent(&Session->DesktopThreadStarted, IO_NO_INCREMENT, FALSE);
    IntCloseCsrssHandle(Session, &Session->InputWindowStationHandle);
    Release->Station = WinSta;

    ASSERT(Session->InputWindowStation == NULL && Session->DesktopSwitchEvent == NULL);
    ASSERT(gpdeskInputDesktop == NULL || gpdeskInputDesktop->rpwinstaParent != WinSta);
}

VOID FASTCALL
UserReleaseInteractive(
    _Inout_ PUSER_INTERACTIVE_RELEASE Release)
{
    ASSERT(!UserIsEntered());
    if (Release->InputDesktop != NULL)
        ObDereferenceObject(Release->InputDesktop);
    if (Release->Station != NULL)
    {
        ASSERT(Release->Station->Flags & WSS_NOIO);
        ObDereferenceObject(Release->Station);
    }
    Release->InputDesktop = NULL;
    Release->Station = NULL;
}

#if DBG
BOOLEAN FASTCALL
UserTestStationHook(
    _In_ PCWSTR Prefix,
    _In_ ULONG SessionId)
{
    return UserTestStationSignal(Prefix, SessionId, FALSE);
}

BOOLEAN FASTCALL
UserTestStationSignal(
    _In_ PCWSTR Prefix,
    _In_ ULONG SessionId,
    _In_ BOOLEAN Signal)
{
    WCHAR Buffer[96];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Event;

    if (!NT_SUCCESS(RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\BaseNamedObjects\\%ls-%lu", Prefix, SessionId)))
        return FALSE;
    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenEvent(&Event, SYNCHRONIZE | EVENT_MODIFY_STATE, &Attributes)))
        return FALSE;
    if (Signal)
        ZwSetEvent(Event, NULL);
    ZwClose(Event);
    return TRUE;
}

PVOID gDbgRetireSurvivor;

BOOLEAN FASTCALL
UserTestGlobalHook(
    _In_ PCWSTR Name)
{
    WCHAR Buffer[96];
    UNICODE_STRING String;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Event;

    if (!NT_SUCCESS(RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\BaseNamedObjects\\%ls", Name)))
        return FALSE;
    RtlInitUnicodeString(&String, Buffer);
    InitializeObjectAttributes(&Attributes, &String, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenEvent(&Event, SYNCHRONIZE, &Attributes)))
        return FALSE;
    ZwClose(Event);
    return TRUE;
}

VOID FASTCALL
UserTestSignalGlobal(
    _In_ PCWSTR Name)
{
    WCHAR Buffer[96];
    UNICODE_STRING String;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Event;

    if (!NT_SUCCESS(RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\BaseNamedObjects\\%ls", Name)))
        return;
    RtlInitUnicodeString(&String, Buffer);
    InitializeObjectAttributes(&Attributes, &String, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenEvent(&Event, EVENT_MODIFY_STATE, &Attributes)))
        return;
    ZwSetEvent(Event, NULL);
    ZwClose(Event);
}

static PKEVENT
UserTestStationEvent(
    _In_ PCWSTR Prefix,
    _In_ PCWSTR Suffix,
    _In_ ULONG SessionId,
    _In_ ACCESS_MASK Access)
{
    WCHAR Buffer[96];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Handle;
    PKEVENT Event = NULL;

    if (!NT_SUCCESS(RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\BaseNamedObjects\\%ls%ls-%lu", Prefix, Suffix, SessionId)))
        return NULL;
    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenEvent(&Handle, Access, &Attributes)))
        return NULL;
    if (!NT_SUCCESS(ObReferenceObjectByHandle(Handle, Access, *ExEventObjectType, KernelMode, (PVOID*)&Event, NULL)))
        Event = NULL;
    ZwClose(Handle);
    return Event;
}

BOOLEAN FASTCALL
UserTestStationPausePrepare(
    _In_ PCWSTR Prefix,
    _In_ ULONG SessionId,
    _Out_ PUSER_TEST_PAUSE Pause)
{
    Pause->Arrived = NULL;
    Pause->Release = UserTestStationEvent(Prefix, L"Release", SessionId, SYNCHRONIZE);
    if (Pause->Release == NULL)
        return FALSE;
    Pause->Arrived = UserTestStationEvent(Prefix, L"Arrived", SessionId, EVENT_MODIFY_STATE);
    if (Pause->Arrived == NULL)
    {
        ObDereferenceObject(Pause->Release);
        Pause->Release = NULL;
        return FALSE;
    }
    return TRUE;
}

VOID FASTCALL
UserTestStationPauseWait(
    _In_ PUSER_TEST_PAUSE Pause)
{
    LARGE_INTEGER Timeout;

    ASSERT(Pause->Arrived != NULL && Pause->Release != NULL);
    KeSetEvent(Pause->Arrived, IO_NO_INCREMENT, FALSE);
    Timeout.QuadPart = -600000000LL;
    KeWaitForSingleObject(Pause->Release, Executive, KernelMode, FALSE, &Timeout);
}

VOID FASTCALL
UserTestStationPauseClose(
    _Inout_ PUSER_TEST_PAUSE Pause)
{
    if (Pause->Arrived != NULL)
        ObDereferenceObject(Pause->Arrived);
    if (Pause->Release != NULL)
        ObDereferenceObject(Pause->Release);
    Pause->Arrived = NULL;
    Pause->Release = NULL;
}

VOID FASTCALL
UserTestStationPause(
    _In_ PCWSTR Prefix,
    _In_ ULONG SessionId)
{
    USER_TEST_PAUSE Pause;

    if (!UserTestStationPausePrepare(Prefix, SessionId, &Pause))
        return;
    UserTestStationPauseWait(&Pause);
    UserTestStationPauseClose(&Pause);
}
#endif

/* A gate principal is compared by identity, so it stays referenced while the gate names it */
static VOID
IntSetGatePrincipal(
    _Inout_ PEPROCESS *Slot,
    _In_opt_ PEPROCESS Process,
    _Inout_ PEPROCESS *Dropped)
{
    ASSERT(*Dropped == NULL);
    if (Process != NULL)
        ObReferenceObject(Process);
    *Dropped = *Slot;
    *Slot = Process;
}

static VOID
IntDropGatePrincipals(
    _In_opt_ PEPROCESS First,
    _In_opt_ PEPROCESS Second)
{
    if (First != NULL)
        ObDereferenceObject(First);
    if (Second != NULL)
        ObDereferenceObject(Second);
}

static VOID
IntSettleInteractiveStartup(
    _Inout_ PUSER_SESSION Session)
{
    ASSERT(Session->StationAdmissionLock.Owner == KeGetCurrentThread());
    if (Session->StartingStation == NULL)
    {
        ASSERT(Session->StartingCreator == NULL);
        KeSetEvent(&Session->InteractiveStartupIdle, IO_NO_INCREMENT, FALSE);
    }
}

static BOOLEAN
IntMustAwaitInteractiveStartup(
    _In_ PUSER_SESSION Session,
    _In_ PEPROCESS Process,
    _Out_ PULONGLONG Deadline)
{
    PPROCESSINFO ppi = PsGetProcessWin32Process(Process);
    BOOLEAN Wait;

    ASSERT(UserIsEnteredExclusive());
    *Deadline = 0;
    if (ppi != NULL && ppi->hdeskStartup != NULL)
        return FALSE;
    KeAcquireGuardedMutex(&Session->StationAdmissionLock);
    ASSERT(Session->StartingStation == NULL || !KeReadStateEvent(&Session->InteractiveStartupIdle));
    Wait = Session->StartingStation != NULL && Process != Session->StartingCreator && Process != Session->CsrProcess;
    if (Wait)
        *Deadline = Session->StartingSince + USER_INTERACTIVE_STARTUP_BUDGET;
    KeReleaseGuardedMutex(&Session->StationAdmissionLock);
    return Wait;
}

NTSTATUS FASTCALL
UserWaitForInteractiveStartup(
    _In_ PEPROCESS Process)
{
    PUSER_SESSION Session;
    LARGE_INTEGER Timeout;
    ULONGLONG Deadline, Now;
    BOOLEAN Announced = FALSE;
    NTSTATUS Status;

    ASSERT(UserIsEnteredExclusive());
    if (PsIsSystemProcess(Process))
        return STATUS_SUCCESS;
    Session = UserGetProcessSession(Process);
    if (Session == NULL)
        return STATUS_SUCCESS;

    while (IntMustAwaitInteractiveStartup(Session, Process, &Deadline))
    {
        if (!Announced)
        {
            if (UserTestStationHook(L"LiberNTStationSkipHandoff", Session->SessionId))
                return STATUS_SUCCESS;
            UserTestStationSignal(L"LiberNTStationHandoffWait", Session->SessionId, TRUE);
            Announced = TRUE;
        }
        Now = KeQueryInterruptTime();
        if (Now >= Deadline)
            return STATUS_RETRY;
        Timeout.QuadPart = -(LONGLONG)(Deadline - Now);
        UserLeave();
        Status = KeWaitForSingleObject(&Session->InteractiveStartupIdle, UserRequest, UserMode, FALSE, &Timeout);
        UserEnterExclusive();
        if (PsIsThreadTerminating(PsGetCurrentThread()))
            return STATUS_THREAD_IS_TERMINATING;
        ASSERT(Status == STATUS_SUCCESS || Status == STATUS_TIMEOUT || Status == STATUS_USER_APC ||
               Status == STATUS_KERNEL_APC);
    }
    return STATUS_SUCCESS;
}

#if DBG
VOID FASTCALL
UserTestStationEntryPause(
    _In_ PEPROCESS Process)
{
    PUSER_SESSION Session;
    USER_TEST_PAUSE Pause;

    ASSERT(!UserIsEntered());
    if (PsIsSystemProcess(Process))
        return;
    Session = UserGetProcessSession(Process);
    if (Session == NULL || Process == Session->CsrProcess)
        return;
    if (!UserTestStationPausePrepare(L"LiberNTStationPauseEntry", Session->SessionId, &Pause))
        return;
    if (!KeReadStateEvent(Pause.Arrived))
        UserTestStationPauseWait(&Pause);
    UserTestStationPauseClose(&Pause);
}
#endif

VOID
NTAPI
IntRetireStationResources(
    _In_ PVOID Body)
{
    PWINSTATION_OBJECT WinSta = Body;

    ExSetWin32StationGate(WinSta, ExWin32GateDying);
    ASSERT(WinSta->Flags & WSS_NOIO);
    WinSta->Flags |= WSS_DYING;

    UserEmptyClipboardData(WinSta);

    if (ExQueryWin32Resources(WinSta) & WINSTATION_RESOURCE_ATOMS)
    {
        RtlDestroyAtomTable(WinSta->AtomTable);
        WinSta->AtomTable = NULL;
        ExClearWin32Resource(WinSta, WINSTATION_RESOURCE_ATOMS);
    }

    UserAssignmentUnlock((PVOID*)&WinSta->spklList);
    ASSERT(ExQueryWin32Resources(WinSta) == 0);
}

NTSTATUS
NTAPI
IntWinStaObjectDelete(
    _In_ PVOID Parameters)
{
    PWIN32_DELETEMETHOD_PARAMETERS DeleteParameters = Parameters;
    PWINSTATION_OBJECT WinSta = (PWINSTATION_OBJECT)DeleteParameters->Object;

    TRACE("Deleting window station 0x%p\n", WinSta);

    IntRetireStationResources(WinSta);
    return STATUS_SUCCESS;
}

static NTSTATUS
IntAdmitStationGate(
    _In_ PWINSTATION_OBJECT WinSta,
    _In_opt_ PEPROCESS Process)
{
    NTSTATUS Status;
#if DBG
    USER_TEST_PAUSE DecisionPause;
    EX_WIN32_GATE_PHASE Phase = ExQueryWin32StationGate(WinSta);
    BOOLEAN Gating = (Phase == ExWin32GateClassifying || Phase == ExWin32GateStarting);
    BOOLEAN DecisionSeam;

    if (Gating)
        UserTestStationPause(L"LiberNTStationPauseGate", WinSta->dwSessionId);
    DecisionSeam = Gating &&
        UserTestStationPausePrepare(L"LiberNTStationPauseDecision", WinSta->dwSessionId, &DecisionPause);
#endif
    Status = ExCheckWin32StationGate(WinSta, Process);
#if DBG
    if (DecisionSeam)
    {
        UserTestStationPauseWait(&DecisionPause);
        UserTestStationPauseClose(&DecisionPause);
    }
#endif
    if (!NT_SUCCESS(Status))
        UserTestStationPause(L"LiberNTStationPauseDeny", WinSta->dwSessionId);
    return Status;
}

NTSTATUS
NTAPI
IntWinStaObjectParse(
    _In_ PVOID Parameters)
{
    PWIN32_PARSEMETHOD_PARAMETERS ParseParameters = Parameters;
    PUNICODE_STRING RemainingName = ParseParameters->RemainingName;
    NTSTATUS Status;

    /* Assume we don't find anything */
    *ParseParameters->Object = NULL;

    if (!NT_SUCCESS(IntAdmitStationGate(ParseParameters->ParseObject, PsGetThreadProcess(PsGetCurrentThread()))))
        return STATUS_ACCESS_DENIED;

    /* Check for an empty name */
    if (!RemainingName->Length)
    {
        /* Make sure this is a window station, can't parse a desktop now */
        if (ParseParameters->ObjectType != ExWindowStationObjectType)
        {
            /* Fail */
            return STATUS_OBJECT_TYPE_MISMATCH;
        }

        Status = IntCheckParsedObjectAccess(ParseParameters->ParseObject,
                                            ExWindowStationObjectType,
                                            ParseParameters->AccessState,
                                            ParseParameters->AccessMode);
        if (!NT_SUCCESS(Status))
            return Status;

        *ParseParameters->Object = ParseParameters->ParseObject;
        return STATUS_SUCCESS;
    }

    /* Check for leading slash */
    if (RemainingName->Buffer[0] == OBJ_NAME_PATH_SEPARATOR)
    {
        /* Skip it */
        RemainingName->Buffer++;
        RemainingName->Length -= sizeof(WCHAR);
        RemainingName->MaximumLength -= sizeof(WCHAR);
    }

    /* Check if there is still a slash */
    if (wcschr(RemainingName->Buffer, OBJ_NAME_PATH_SEPARATOR))
    {
        /* In this case, fail */
        return STATUS_OBJECT_PATH_INVALID;
    }

    /*
     * Check if we are parsing a desktop.
     */
    if (ParseParameters->ObjectType == ExDesktopObjectType)
    {
        /* Then call the desktop parse routine */
        return IntDesktopObjectParse(ParseParameters->ParseObject,
                                     ParseParameters->ObjectType,
                                     ParseParameters->AccessState,
                                     ParseParameters->AccessMode,
                                     ParseParameters->Attributes,
                                     ParseParameters->CompleteName,
                                     RemainingName,
                                     ParseParameters->Context,
                                     ParseParameters->SecurityQos,
                                     ParseParameters->Object);
    }

    /* Should hopefully never get here */
    return STATUS_OBJECT_TYPE_MISMATCH;
}

NTSTATUS
NTAPI
IntWinStaOkToClose(
    _In_ PVOID Parameters)
{
    PWIN32_OKAYTOCLOSEMETHOD_PARAMETERS OkToCloseParameters = Parameters;
    PPROCESSINFO ppi;

    ppi = PsGetCurrentProcessWin32Process();

    if (ppi && (OkToCloseParameters->Handle == ppi->hwinsta))
    {
        return STATUS_ACCESS_DENIED;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IntWinStaObjectOpen(
    _In_ PVOID Parameters)
{
    PWIN32_OPENMETHOD_PARAMETERS OpenParameters = Parameters;
    PWINSTATION_OBJECT WinSta = OpenParameters->Object;

    if (OpenParameters->OpenReason != ObCreateHandle &&
        !NT_SUCCESS(IntAdmitStationGate(WinSta, OpenParameters->Process)))
    {
        return STATUS_ACCESS_DENIED;
    }

    if ((*OpenParameters->GrantedAccess & 0xFFFF) &&
        OpenParameters->Process &&
        !PsIsSystemProcess(OpenParameters->Process) &&
        (PsGetProcessSessionIdEx(OpenParameters->Process) != WinSta->dwSessionId))
    {
        return STATUS_ACCESS_DENIED;
    }

    return STATUS_SUCCESS;
}

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * IntValidateWindowStationHandle
 *
 * Validates the window station handle.
 *
 * Remarks
 *    If the function succeeds, the handle remains referenced. If the
 *    fucntion fails, last error is set.
 */

NTSTATUS FASTCALL
IntValidateWindowStationHandle(
    HWINSTA WindowStation,
    KPROCESSOR_MODE AccessMode,
    ACCESS_MASK DesiredAccess,
    PWINSTATION_OBJECT *Object,
    POBJECT_HANDLE_INFORMATION pObjectHandleInfo)
{
    NTSTATUS Status;

    if (WindowStation == NULL)
    {
        ERR("Invalid window station handle\n");
        SetLastNtError(STATUS_INVALID_HANDLE);
        return STATUS_INVALID_HANDLE;
    }

    Status = ObReferenceObjectByHandle(WindowStation,
                                       DesiredAccess,
                                       ExWindowStationObjectType,
                                       AccessMode,
                                       (PVOID*)Object,
                                       pObjectHandleInfo);

    if (!NT_SUCCESS(Status))
        SetLastNtError(Status);

    return Status;
}

BOOL FASTCALL
co_IntInitializeDesktopGraphics(VOID)
{
    TEXTMETRICW tmw;
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"DISPLAY");
    PDESKTOP pdesk;
    LONG lRet;

    EngpUpdateGraphicsDeviceList();
    lRet = PDEVOBJ_lChangeDisplaySettings(NULL, NULL, NULL, &gpmdev, TRUE);
    if (lRet != DISP_CHANGE_SUCCESSFUL && !gbBaseVideo)
    {
        ERR("Failed to initialize graphics, switching to base video\n");
        gbBaseVideo = TRUE;
        EngpUpdateGraphicsDeviceList();
        lRet = PDEVOBJ_lChangeDisplaySettings(NULL, NULL, NULL, &gpmdev, TRUE);
        gbBaseVideo = FALSE;
        EngpUpdateGraphicsDeviceList();
    }
    if (lRet != DISP_CHANGE_SUCCESSFUL)
    {
        ERR("PDEVOBJ_lChangeDisplaySettings() failed.\n");
        return FALSE;
    }

    ScreenDeviceContext = IntGdiCreateDC(&DriverName, NULL, NULL, NULL, FALSE);
    if (NULL == ScreenDeviceContext)
    {
        IntDestroyPrimarySurface();
        return FALSE;
    }
    GreSetDCOwner(ScreenDeviceContext, GDI_OBJ_HMGR_PUBLIC);

    if (!IntCreatePrimarySurface())
    {
        return FALSE;
    }

    hSystemBM = NtGdiCreateCompatibleDC(ScreenDeviceContext);

    NtGdiSelectFont(hSystemBM, NtGdiGetStockObject(SYSTEM_FONT));
    GreSetDCOwner(hSystemBM, GDI_OBJ_HMGR_PUBLIC);

    /* Update the system metrics */
    InitMetrics();

    /* Set new size of the monitor */
    UserUpdateMonitorSize((HDEV)gpmdev->ppdevGlobal);

    /* Update the SERVERINFO: InitMetrics gave the primary display's size and the whole desktop's */
    if (gpmdev->cDev == 1)
    {
        gpsi->aiSysMet[SM_CXSCREEN] = gpmdev->ppdevGlobal->gdiinfo.ulHorzRes;
        gpsi->aiSysMet[SM_CYSCREEN] = gpmdev->ppdevGlobal->gdiinfo.ulVertRes;
    }

    /* A desktop made before the display existed still has the 640x480 InitMetrics gave it */
    pdesk = IntGetActiveDesktop();
    if (pdesk != NULL)
        co_IntShowDesktop(pdesk, gpsi->aiSysMet[SM_CXVIRTUALSCREEN], gpsi->aiSysMet[SM_CYVIRTUALSCREEN], FALSE);

    gpsi->Planes        = NtGdiGetDeviceCaps(ScreenDeviceContext, PLANES);
    gpsi->BitsPixel     = NtGdiGetDeviceCaps(ScreenDeviceContext, BITSPIXEL);
    gpsi->BitCount      = gpsi->Planes * gpsi->BitsPixel;
    gpsi->dmLogPixels   = NtGdiGetDeviceCaps(ScreenDeviceContext, LOGPIXELSY);
    if (NtGdiGetDeviceCaps(ScreenDeviceContext, RASTERCAPS) & RC_PALETTE)
    {
        gpsi->PUSIFlags |= PUSIF_PALETTEDISPLAY;
    }
    else
    {
        gpsi->PUSIFlags &= ~PUSIF_PALETTEDISPLAY;
    }
    // Font is realized and this dc was previously set to internal DC_ATTR.
    gpsi->cxSysFontChar = IntGetCharDimensions(hSystemBM, &tmw, (DWORD*)&gpsi->cySysFontChar);
    gpsi->tmSysFont     = tmw;

    /* Put the pointer in the center of the screen */
    gpsi->ptCursor.x = gpsi->aiSysMet[SM_CXSCREEN] / 2;
    gpsi->ptCursor.y = gpsi->aiSysMet[SM_CYSCREEN] / 2;

    /* Attach the monitors, the primary display's first */
    if (gpmdev->cDev == 1)
    {
        UserAttachMonitor((HDEV)gpmdev->ppdevGlobal);
    }
    else
    {
        PPDEVOBJ ppdevPrimary = MultiPrimaryDisplay(gpmdev);
        ULONG i;

        UserAttachMonitor((HDEV)ppdevPrimary);
        for (i = 0; i < gpmdev->cDev; i++)
        {
            if (gpmdev->dev[i].ppdev != ppdevPrimary)
                UserAttachMonitor((HDEV)gpmdev->dev[i].ppdev);
        }
    }

    /* Setup the cursor */
    co_IntLoadDefaultCursors();

    /* Setup the icons */
    co_IntSetWndIcons();

    /* Setup Menu */
    MenuInit();

    /* Show the desktop */
    pdesk = IntGetActiveDesktop();
    if (pdesk != NULL)
        co_IntShowDesktop(pdesk, gpsi->aiSysMet[SM_CXVIRTUALSCREEN], gpsi->aiSysMet[SM_CYVIRTUALSCREEN], TRUE);

    /* HACK: display wallpaper on all secondary displays */
    {
        PGRAPHICS_DEVICE pGraphicsDevice;
        UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"DISPLAY");
        UNICODE_STRING DisplayName;
        HDC hdc;
        ULONG iDevNum;

        for (iDevNum = 1; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, iDevNum)) != NULL; iDevNum++)
        {
            RtlInitUnicodeString(&DisplayName, pGraphicsDevice->szWinDeviceName);
            hdc = IntGdiCreateDC(&DriverName, &DisplayName, NULL, NULL, FALSE);
            IntPaintDesktop(hdc);
        }
    }

    return TRUE;
}

VOID FASTCALL
IntEndDesktopGraphics(VOID)
{
    PDESKTOP pdesk;

    if (NULL != ScreenDeviceContext)
    {  // No need to allocate a new dcattr.
        GreSetDCOwner(ScreenDeviceContext, GDI_OBJ_HMGR_POWNED);
        GreDeleteObject(ScreenDeviceContext);
        ScreenDeviceContext = NULL;
    }
    pdesk = IntGetActiveDesktop();
    if (pdesk != NULL)
        IntHideDesktop(pdesk);
    IntDestroyPrimarySurface();
}

HDC FASTCALL
IntGetScreenDC(VOID)
{
    return ScreenDeviceContext;
}

/* NonInteractiveError is what a window station without input gets, or ERROR_SUCCESS where Windows 11 serves it like the interactive one */
BOOL FASTCALL
CheckWinstaAttributeAccess(ACCESS_MASK DesiredAccess, DWORD NonInteractiveError)
{
    PPROCESSINFO ppi = PsGetCurrentProcessWin32Process();

    ASSERT(ppi != NULL);
    ASSERT(NonInteractiveError == ERROR_SUCCESS ||
           NonInteractiveError == ERROR_ACCESS_DENIED ||
           NonInteractiveError == ERROR_REQUIRES_INTERACTIVE_WINDOWSTATION);

    if (UserIsLogonProcess(PsGetCurrentProcessId()))
        return TRUE;

    if (NonInteractiveError != ERROR_SUCCESS && !(ppi->W32PF_flags & W32PF_IOWINSTA))
    {
        TRACE("Refused on a window station without input, error %lu\n", NonInteractiveError);
        EngSetLastError(NonInteractiveError);
        return FALSE;
    }
    if (!RtlAreAllAccessesGranted(ppi->amwinsta, DesiredAccess))
    {
        TRACE("Window station access 0x%lx not granted in 0x%lx\n", DesiredAccess, ppi->amwinsta);
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

PWINSTATION_OBJECT FASTCALL
IntGetProcessWindowStation(HWINSTA *phWinSta OPTIONAL)
{
    PPROCESSINFO ppi = GetW32ProcessInfo();

    ASSERT(UserIsEntered());
    if (phWinSta)
        *phWinSta = ppi->hwinsta;
    return ppi->prpwinsta;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/**
 * @brief
 * Creates the global per-session `\BaseNamedObjects\WinSta0_DesktopSwitch` event.
 **/
static NTSTATUS
IntCreateDesktopSwitchEvent(PUSER_SESSION Session)
{
    NTSTATUS Status;
    ULONG SessionId;
    HANDLE BnoHandle, EventHandle;
    OBJECT_ATTRIBUTES ObjectAttributes;
    SECURITY_DESCRIPTOR EventSd;
    UNICODE_STRING Name;
    WCHAR BnoBuffer[50];

    /* We must not be called more than once */
    NT_VERIFY(!Session->DesktopSwitchEvent);
    if (Session->DesktopSwitchEvent)
        return STATUS_OBJECT_NAME_COLLISION;

    /* Open the per-session BaseNamedObjects directory */
    SessionId = Session->SessionId;
    if (SessionId)
    {
        RtlStringCbPrintfW(BnoBuffer, sizeof(BnoBuffer),
                           L"\\Sessions\\%lu\\BaseNamedObjects",
                           /*SESSION_DIR,*/ SessionId);
        RtlInitUnicodeString(&Name, BnoBuffer);
    }
    else
    {
        RtlInitUnicodeString(&Name, L"\\BaseNamedObjects");
    }
    InitializeObjectAttributes(&ObjectAttributes,
                               &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwOpenDirectoryObject(&BnoHandle,
                                   DIRECTORY_CREATE_OBJECT,
                                   &ObjectAttributes);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to open '%wZ', Status 0x%08lx\n", &Name, Status);
        return Status;
    }

    /* Build a security descriptor for SYNCHRONIZE world-access for the event */
    // TODO: Modularize together with some functions in security.c
    {
    PACL Dacl;
    ULONG DaclSize;

    /* Initialize the absolute security descriptor */
    Status = RtlCreateSecurityDescriptor(&EventSd, SECURITY_DESCRIPTOR_REVISION);
    if (!NT_VERIFY(NT_SUCCESS(Status)))
    {
        ERR("Failed to initialize absolute SD, Status 0x%08lx\n", Status);
        goto Quit;
    }

    DaclSize = sizeof(ACL) +
               FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + RtlLengthSid(SeExports->SeWorldSid);

    /* Allocate memory for the DACL */
    Dacl = ExAllocatePoolWithTag(/*PagedPoolSession*/ PagedPool, DaclSize, USERTAG_SECURITY);
    if (!Dacl)
    {
        ERR("Failed to allocate memory for service DACL!\n");
        Status = STATUS_NO_MEMORY;
        goto Quit;
    }

    /* Now create the DACL */
    Status = RtlCreateAcl(Dacl, DaclSize, ACL_REVISION);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to create service DACL, Status 0x%08lx\n", Status);
        ExFreePoolWithTag(Dacl, USERTAG_SECURITY);
        goto Quit;
    }

    /* Everyone has the right to synchronize with the desktop switch event */
    Status = RtlAddAccessAllowedAceEx(Dacl, ACL_REVISION, 0,
                                      SYNCHRONIZE, SeExports->SeWorldSid);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to set up window station ACE for authenticated user, Status 0x%08lx\n", Status);
        ExFreePoolWithTag(Dacl, USERTAG_SECURITY);
        goto Quit;
    }

    /* Set the DACL for the absolute SD */
    Status = RtlSetDaclSecurityDescriptor(&EventSd, TRUE, Dacl, FALSE);
    if (!NT_VERIFY(NT_SUCCESS(Status)))
    {
        ERR("Failed to set up DACL for absolute SD, Status 0x%08lx\n", Status);
        ExFreePoolWithTag(Dacl, USERTAG_SECURITY);
        goto Quit;
    }

    /* No need for a SACL */
    Status = RtlSetSaclSecurityDescriptor(&EventSd, FALSE, NULL, FALSE);
    NT_VERIFY(NT_SUCCESS(Status));

    /* This descriptor is ownerless */
    Status = RtlSetOwnerSecurityDescriptor(&EventSd, NULL, FALSE);
    NT_VERIFY(NT_SUCCESS(Status));

    /* This descriptor has no primary group */
    Status = RtlSetGroupSecurityDescriptor(&EventSd, NULL, FALSE);
    NT_VERIFY(NT_SUCCESS(Status));
    }

    /* Create or open the named event in the BNO directory */
    RtlInitUnicodeString(&Name, L"WinSta0_DesktopSwitch");

    /*
     * Create and obtain a user-mode handle to the switch event in the CSRSS
     * process, so as to make it its owner and ensure the event name persists.
     * Then, retrieve a pointer to the underlying event object.
     *
     * (*ALTERNATIVELY*, we could instead:
     * create and obtain a kernel-mode handle to the event, and retrieve a
     * pointer to the underlying event object. Only then, duplicate the handle
     * into the CSRSS process to ensure the event name persists.)
     */
    if (!Session->CsrProcess || !NT_SUCCESS(PsAcquireProcessExitSynchronization(Session->CsrProcess)))
    {
        Status = STATUS_RETRY;
    }
    else
    {
    KAPC_STATE ApcState;

    KeStackAttachProcess(&Session->CsrProcess->Pcb, &ApcState);
    InitializeObjectAttributes(&ObjectAttributes,
                               &Name,
                               /* No OBJ_KERNEL_HANDLE: directly create a user-mode handle */
                               OBJ_OPENIF,
                               BnoHandle,
                               &EventSd);
    Status = ZwCreateEvent(&EventHandle,
                           EVENT_ALL_ACCESS,
                           &ObjectAttributes,
                           NotificationEvent,
                           FALSE);
    if (!NT_SUCCESS(Status))
    {
        ERR("Event '%wZ' creation failed, Status 0x%08lx\n", &Name, Status);
    }
    else
    {
        /* Reference the object and keep it global */
        Status = ObReferenceObjectByHandle(EventHandle,
                                           EVENT_ALL_ACCESS,
                                           *ExEventObjectType,
                                           UserMode, // We use a user-mode handle
                                           (PVOID*)&Session->DesktopSwitchEvent,
                                           NULL);
        if (NT_SUCCESS(Status))
        {
            /* We succeeded, keep the handle around to ensure the object name persists */
            Session->DesktopSwitchEventHandle = EventHandle;
            /*
             * *ALTERNATIVELY*, we would duplicate the handle in the CSRSS process:
             *
             * KAPC_STATE ApcState;
             * KeStackAttachProcess(&gpepCSRSS->Pcb, &ApcState);
             * Status = ObOpenObjectByPointer(gpDesktopSwitchEvent,
             *                                0,
             *                                NULL,
             *                                EVENT_ALL_ACCESS,
             *                                NULL,
             *                                KernelMode,
             *                                &ghDesktopSwitchEvent);
             * KeUnstackDetachProcess(&ApcState);
             *
             * then close the original kernel handle:
             * ObCloseHandle(EventHandle, KernelMode);
             */
        }
        else
        {
            /* We failed, close the handle */
            ERR("Failed to reference the event object, Status 0x%08lx\n", Status);
            ObCloseHandle(EventHandle, UserMode);
        }
    }
    KeUnstackDetachProcess(&ApcState);
    PsReleaseProcessExitSynchronization(Session->CsrProcess);
    }

    /* We are done with the SD DACL */
    ExFreePoolWithTag(EventSd.Dacl, USERTAG_SECURITY);
Quit:
    /* We don't need the BNO handle anymore */
    ObCloseHandle(BnoHandle, KernelMode);

    return Status;
}

/*
 * NtUserCreateWindowStation
 *
 * Creates a new window station.
 *
 * Parameters
 *    lpszWindowStationName
 *       Pointer to a null-terminated string specifying the name of the
 *       window station to be created. Window station names are
 *       case-insensitive and cannot contain backslash characters (\).
 *       Only members of the Administrators group are allowed to specify a
 *       name.
 *
 *    dwDesiredAccess
 *       Requested type of access
 *
 *    lpSecurity
 *       Security descriptor
 *
 *    Unknown3, Unknown4, Unknown5, Unknown6
 *       Unused
 *
 * Return Value
 *    If the function succeeds, the return value is a handle to the newly
 *    created window station. If the specified window station already
 *    exists, the function succeeds and returns a handle to the existing
 *    window station. If the function fails, the return value is NULL.
 *
 * Status
 *    @implemented
 */

static NTSTATUS
IntClassifyCanonicalName(
    _In_ PUSER_SESSION Session,
    _In_ PWINSTATION_OBJECT WindowStation,
    _Out_ PBOOLEAN Canonical)
{
    static const UNICODE_STRING Leaf = RTL_CONSTANT_STRING(L"\\WinSta0");
    POBJECT_NAME_INFORMATION NameInfo;
    UNICODE_STRING Expected;
    ULONG Length = 0;
    NTSTATUS Status;

    *Canonical = FALSE;
    if (UserTestStationHook(L"LiberNTStationFailClassify", Session->SessionId))
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Session->WinStaDirName.Length == 0)
        return STATUS_SUCCESS;

    NameInfo = ExAllocatePoolWithTag(PagedPool, 512, TAG_WINSTA);
    if (NameInfo == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Expected.MaximumLength = Session->WinStaDirName.Length + Leaf.Length;
    Expected.Length = 0;
    Expected.Buffer = ExAllocatePoolWithTag(PagedPool, Expected.MaximumLength, TAG_WINSTA);
    if (Expected.Buffer == NULL)
    {
        ExFreePoolWithTag(NameInfo, TAG_WINSTA);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = ObQueryNameString(WindowStation, NameInfo, 512, &Length);
    if (NT_SUCCESS(Status))
    {
        RtlAppendUnicodeStringToString(&Expected, &Session->WinStaDirName);
        RtlAppendUnicodeStringToString(&Expected, &Leaf);
        *Canonical = RtlEqualUnicodeString(&NameInfo->Name, &Expected, TRUE);
    }
    ExFreePoolWithTag(Expected.Buffer, TAG_WINSTA);
    ExFreePoolWithTag(NameInfo, TAG_WINSTA);
    return Status;
}

static NTSTATUS
IntStartInteractiveWindowStation(
    _Inout_ PUSER_SESSION Session,
    _In_ PWINSTATION_OBJECT WindowStation)
{
    ASSERT(UserIsEnteredExclusive());

    if (Session->DesktopThread == NULL && !(Session->PendingSystemThreads & ST_DESKTOP_THREAD) &&
        !UserCreateSystemThread(ST_DESKTOP_THREAD))
    {
        return STATUS_RETRY;
    }

    while (Session->InputWindowStation == WindowStation && Session->DesktopThread == NULL)
    {
        UserLeaveCo();
        KeWaitForSingleObject(&Session->DesktopThreadStarted,
                              UserRequest,
                              UserMode,
                              FALSE,
                              NULL);
        UserEnterCo();
    }
    if (Session->InputWindowStation != WindowStation)
        return Session->InteractiveEnded ? STATUS_ACCESS_DENIED : STATUS_RETRY;

    ASSERT(!(Session->PendingSystemThreads & ST_DESKTOP_THREAD));
    if (Session == gpDisplaySession && ptiRawInput == NULL && !(Session->PendingSystemThreads & ST_RIT) &&
        !UserCreateSystemThread(ST_RIT))
    {
        return STATUS_RETRY;
    }
    if (Session->InputWindowStation != WindowStation)
        return Session->InteractiveEnded ? STATUS_ACCESS_DENIED : STATUS_RETRY;

    return STATUS_SUCCESS;
}

static NTSTATUS
IntPublishInteractiveWindowStation(
    _Inout_ PUSER_SESSION Session,
    _In_ PWINSTATION_OBJECT WindowStation,
    _Inout_ PUSER_INTERACTIVE_RELEASE Release)
{
    NTSTATUS Status;
    HANDLE StationHandle;
    PEPROCESS DroppedStarting = NULL;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(WindowStation->Flags & WSS_NOIO);

    if (Session->LogonPid == NULL || Session->LogonPid != PsGetCurrentProcessId() ||
        Session->InputWindowStation != NULL)
    {
        return STATUS_ACCESS_DENIED;
    }

    ASSERT(Session->InputWindowStationHandle == NULL);
    Status = IntOpenCsrssHandle(Session, WindowStation, ExWindowStationObjectType, &StationHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IntCreateDesktopSwitchEvent(Session);
    if (!NT_SUCCESS(Status))
    {
        ASSERT(Session->DesktopSwitchEvent == NULL && Session->DesktopSwitchEventHandle == NULL);
        IntCloseCsrssHandle(Session, &StationHandle);
        return Status;
    }

    ObReferenceObject(WindowStation);
    WindowStation->Flags &= ~WSS_NOIO;
    Session->InputWindowStation = WindowStation;
    Session->InputWindowStationHandle = StationHandle;
#if DBG
    if (UserTestGlobalHook(L"LiberNTWin32RetireKeepStation"))
    {
        ObReferenceObject(WindowStation);
        if (InterlockedCompareExchangePointer(&gDbgRetireSurvivor, WindowStation, NULL) != NULL)
            ObDereferenceObject(WindowStation);
    }
#endif
    TRACE("Initializing input window station\n");

    if (Session == gpDisplaySession)
        InitCursorImpl();

    ExSetWin32StationGate(WindowStation, ExWin32GateStarting);
    KeAcquireGuardedMutex(&Session->StationAdmissionLock);
    IntSetGatePrincipal(&Session->StartingCreator, PsGetCurrentProcess(), &DroppedStarting);
    Session->StartingStation = WindowStation;
    Session->StartingSince = KeQueryInterruptTime();
    KeClearEvent(&Session->InteractiveStartupIdle);
    KeReleaseGuardedMutex(&Session->StationAdmissionLock);
    IntDropGatePrincipals(DroppedStarting, NULL);

#if DBG
    UserLeaveCo();
    UserTestStationPause(L"LiberNTStationPauseStartup", Session->SessionId);
    UserEnterCo();
#endif

    Status = Session->InputWindowStation == WindowStation ?
             IntStartInteractiveWindowStation(Session, WindowStation) :
             (Session->InteractiveEnded ? STATUS_ACCESS_DENIED : STATUS_RETRY);
    if (!NT_SUCCESS(Status) && Session->InputWindowStation == WindowStation)
        IntDetachInteractiveState(Session, FALSE, Release);
    return Status;
}

static
NTSTATUS
FASTCALL
IntCreateRecordedWindowStation(
    OUT HWINSTA* phWinSta,
    IN POBJECT_ATTRIBUTES ObjectAttributes,
    IN KPROCESSOR_MODE AccessMode,
    IN KPROCESSOR_MODE OwnerMode,
    IN ACCESS_MASK dwDesiredAccess,
    PUSER_INTERACTIVE_RELEASE Release,
    IN OUT PEX_WIN32_RECORD *Record)
{
    NTSTATUS Status;
    HWINSTA hWinSta;
    PWINSTATION_OBJECT WindowStation;
    PUSER_SESSION Session = UserGetCurrentSession();
    BOOLEAN DefaultSecurity, Canonical = FALSE;
    PEPROCESS DroppedStarting = NULL;

    TRACE("IntCreateWindowStation called\n");

    ASSERT(phWinSta);
    *phWinSta = NULL;

    Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (!UserTestStationHook(L"LiberNTStationSkipPreOpen", PsGetCurrentProcessSessionId()))
    {
        Status = ObOpenObjectByName(ObjectAttributes,
                                    ExWindowStationObjectType,
                                    AccessMode,
                                    NULL,
                                    dwDesiredAccess,
                                    NULL,
                                    (PVOID*)&hWinSta);
    }
    if (NT_SUCCESS(Status))
    {
        TRACE("IntCreateWindowStation opened window station '%wZ'\n",
              ObjectAttributes->ObjectName);
        *phWinSta = hWinSta;
        return Status;
    }

    /*
     * No existing window station found, try to create a new one.
     */

    _SEH2_TRY
    {
        DefaultSecurity = (ObjectAttributes->SecurityDescriptor == NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    /* Create the window station object */
    Status = ObCreateObject(AccessMode,
                            ExWindowStationObjectType,
                            ObjectAttributes,
                            OwnerMode,
                            NULL,
                            sizeof(WINSTATION_OBJECT),
                            0,
                            0,
                            (PVOID*)&WindowStation);
    if (!NT_SUCCESS(Status))
    {
        ERR("ObCreateObject failed for window station '%wZ', Status 0x%08lx\n",
            ObjectAttributes->ObjectName, Status);
        SetLastNtError(Status);
        return Status;
    }
    RtlZeroMemory(WindowStation, sizeof(WINSTATION_OBJECT));
    WindowStation->Flags = WSS_NOIO;

    /* Assign the session ID to the window station */
    WindowStation->dwSessionId = PsGetCurrentProcessSessionId(); // gSessionId

    /* Initialize the window station */
    InitializeListHead(&WindowStation->DesktopListHead);
    /* A registry that closed since the record was prepared refuses the bind */
    Status = ExBindWin32Record(*Record, WindowStation);
    ASSERT(Status == STATUS_SUCCESS || Status == STATUS_PROCESS_IS_TERMINATING);
    *Record = NULL;
    if (!NT_SUCCESS(Status))
    {
        ExSetWin32ObjectLife(WindowStation, ExWin32LifeFailed);
        ObDereferenceObject(WindowStation);
        SetLastNtError(Status);
        return Status;
    }
    if (UserTestStationHook(L"LiberNTStationAtomFail", WindowStation->dwSessionId))
        Status = STATUS_NO_MEMORY;
    else
        Status = RtlCreateAtomTable(37, &WindowStation->AtomTable);
    if (!NT_SUCCESS(Status))
    {
        ERR("RtlCreateAtomTable failed for window station '%wZ', Status 0x%08lx\n",
            ObjectAttributes->ObjectName, Status);
        ExSetWin32ObjectLife(WindowStation, ExWin32LifeFailed);
        ObDereferenceObject(WindowStation);
        SetLastNtError(Status);
        return Status;
    }
    ExMarkWin32Resource(WindowStation, WINSTATION_RESOURCE_ATOMS);

    ASSERT(ExQueryWin32StationGate(WindowStation) == ExWin32GateClassifying);
    ObReferenceObject(WindowStation);
    Status = ObInsertObject(WindowStation,
                            NULL,
                            dwDesiredAccess,
                            0,
                            NULL,
                            (PVOID*)&hWinSta);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        ExSetWin32ObjectLife(WindowStation, ExWin32LifeFailed);
        ObDereferenceObject(WindowStation);
        if (!NT_SUCCESS(Status))
        {
            ERR("ObInsertObject failed for window station, Status 0x%08lx\n", Status);
            SetLastNtError(Status);
            return Status;
        }
        *phWinSta = hWinSta;
        SetLastNtError(STATUS_SUCCESS);
        return STATUS_SUCCESS;
    }

    if (DefaultSecurity && Session && Session->WinStaDir)
    {
        Status = IntInheritWinstaSecurity(WindowStation, Session->WinStaDir);
        if (!NT_SUCCESS(Status))
            ERR("Failed to give window station %p its inherited security, Status 0x%08lx\n", ObjectAttributes->ObjectName, Status);
    }

    // FIXME! TODO: Add this new window station to a linked list

    Status = STATUS_SUCCESS;
    if (Session != NULL)
    {
        UserTestStationSignal(L"LiberNTStationHooksPresent", Session->SessionId, TRUE);
        UserTestStationPause(L"LiberNTStationPauseClassify", Session->SessionId);
        Status = IntClassifyCanonicalName(Session, WindowStation, &Canonical);
        if (NT_SUCCESS(Status) && Canonical && !Session->Ending && !Session->InteractiveEnded)
            Status = IntPublishInteractiveWindowStation(Session, WindowStation, Release);
    }
    if (!NT_SUCCESS(Status))
        WindowStation->Flags |= WSS_DYING;
    ExSetWin32ObjectLife(WindowStation, NT_SUCCESS(Status) ? ExWin32LifeReady : ExWin32LifeFailed);
    if (Session != NULL)
    {
        KeAcquireGuardedMutex(&Session->StationAdmissionLock);
        if (Session->StartingStation == WindowStation)
        {
            Session->StartingStation = NULL;
            IntSetGatePrincipal(&Session->StartingCreator, NULL, &DroppedStarting);
        }
        IntSettleInteractiveStartup(Session);
        KeReleaseGuardedMutex(&Session->StationAdmissionLock);
        IntDropGatePrincipals(DroppedStarting, NULL);
        DroppedStarting = NULL;
    }
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(hWinSta, AccessMode);
        ObDereferenceObject(WindowStation);
        SetLastNtError(Status);
        return Status;
    }

    TRACE("IntCreateWindowStation created window station '%wZ' object 0x%p handle 0x%p\n",
          ObjectAttributes->ObjectName, WindowStation, hWinSta);

    ObDereferenceObject(WindowStation);
    *phWinSta = hWinSta;
    SetLastNtError(STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

NTSTATUS
FASTCALL
IntCreateWindowStation(
    OUT HWINSTA* phWinSta,
    IN POBJECT_ATTRIBUTES ObjectAttributes,
    IN KPROCESSOR_MODE AccessMode,
    IN KPROCESSOR_MODE OwnerMode,
    IN ACCESS_MASK dwDesiredAccess,
    DWORD Unknown2,
    DWORD Unknown3,
    DWORD Unknown4,
    DWORD Unknown5,
    DWORD Unknown6,
    PUSER_INTERACTIVE_RELEASE Release)
{
    PEX_WIN32_RECORD Record;
    EX_WIN32_PIN Pin;
    NTSTATUS Status;

    ASSERT(phWinSta);
    *phWinSta = NULL;
    Status = ExPrepareWin32SessionRecord(ExWin32WindowStation, &Record, &Pin);
    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return Status;
    }
    Status = IntCreateRecordedWindowStation(phWinSta, ObjectAttributes, AccessMode, OwnerMode, dwDesiredAccess,
                                            Release, &Record);
    if (Record != NULL)
        ExReleasePreparedWin32Record(Record);
    ExReleaseWin32Pin(&Pin);
    return Status;
}

static VOID
FreeUserModeWindowStationName(
    IN OUT PUNICODE_STRING WindowStationName,
    IN PUNICODE_STRING TebStaticUnicodeString,
    IN OUT POBJECT_ATTRIBUTES UserModeObjectAttributes OPTIONAL,
    IN POBJECT_ATTRIBUTES LocalObjectAttributes OPTIONAL)
{
    SIZE_T MemSize = 0;

    /* Try to restore the user's UserModeObjectAttributes */
    if (UserModeObjectAttributes && LocalObjectAttributes)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserModeObjectAttributes, sizeof(OBJECT_ATTRIBUTES), sizeof(ULONG));
            *UserModeObjectAttributes = *LocalObjectAttributes;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            NOTHING;
        }
        _SEH2_END;
    }

    /* Free the user-mode memory */
    if (WindowStationName && (WindowStationName != TebStaticUnicodeString))
    {
        ZwFreeVirtualMemory(ZwCurrentProcess(),
                            (PVOID*)&WindowStationName,
                            &MemSize,
                            MEM_RELEASE);
    }
}

static NTSTATUS
BuildUserModeWindowStationName(
    IN OUT POBJECT_ATTRIBUTES UserModeObjectAttributes,
    IN OUT POBJECT_ATTRIBUTES LocalObjectAttributes,
    OUT PUNICODE_STRING* WindowStationName,
    OUT PUNICODE_STRING* TebStaticUnicodeString)
{
    NTSTATUS Status;
    SIZE_T MemSize;

    LUID CallerLuid;
    PTEB Teb;
    USHORT StrSize;
    PWCHAR NameBuffer;
    PWCHAR Destination;
    USHORT MaximumLength;
    USHORT NameLength;

    *WindowStationName = NULL;
    *TebStaticUnicodeString = NULL;

    /* Retrieve the current process LUID */
    Status = GetProcessLuid(NULL, NULL, &CallerLuid);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to retrieve the caller LUID, Status 0x%08lx\n", Status);
        return Status;
    }

    /* Compute the needed string size */
    MemSize = _scwprintf(L"%wZ\\Service-0x%x-%x$",
                         UserGetWinStaDirName(PsGetCurrentProcess()),
                         CallerLuid.HighPart,
                         CallerLuid.LowPart);
    MemSize = MemSize * sizeof(WCHAR) + sizeof(UNICODE_NULL);
    if (MemSize > MAXUSHORT)
    {
        ERR("Window station name length is too long.\n");
        return STATUS_NAME_TOO_LONG;
    }
    StrSize = (USHORT)MemSize;

    NameBuffer = ExAllocatePoolWithTag(PagedPool, StrSize, TAG_STRING);
    if (!NameBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    /* Build a valid window station name from the LUID */
    Status = RtlStringCbPrintfW(NameBuffer,
                                StrSize,
                                L"%wZ\\Service-0x%x-%x$",
                                UserGetWinStaDirName(PsGetCurrentProcess()),
                                CallerLuid.HighPart,
                                CallerLuid.LowPart);
    if (!NT_SUCCESS(Status))
    {
        ERR("Impossible to build a valid window station name, Status 0x%08lx\n", Status);
        ExFreePoolWithTag(NameBuffer, TAG_STRING);
        return Status;
    }
    NameLength = (USHORT)(wcslen(NameBuffer) * sizeof(WCHAR));
    ASSERT(NameLength < StrSize);

    /*
     * Check whether it's short enough so that we can use the static buffer
     * in the TEB. Otherwise continue with virtual memory allocation.
     */
    Teb = NtCurrentTeb();
    if (Teb && (StrSize <= sizeof(Teb->StaticUnicodeBuffer)))
    {
        /* We can use the TEB's static unicode string */

        /* Remember the TEB's static unicode string address for later */
        *TebStaticUnicodeString = &Teb->StaticUnicodeString;

        *WindowStationName = *TebStaticUnicodeString;
        Destination = Teb->StaticUnicodeBuffer;
        MaximumLength = sizeof(Teb->StaticUnicodeBuffer);
    }
    else
    {
        /* The TEB's static unicode string is too small, allocate some user-mode virtual memory */
        MemSize += ALIGN_UP(sizeof(UNICODE_STRING), sizeof(PVOID));

        /* Allocate the memory in user-mode */
        Status = ZwAllocateVirtualMemory(ZwCurrentProcess(),
                                         (PVOID*)WindowStationName,
                                         0,
                                         &MemSize,
                                         MEM_COMMIT,
                                         PAGE_READWRITE);
        if (!NT_SUCCESS(Status))
        {
            ERR("ZwAllocateVirtualMemory() failed, Status 0x%08lx\n", Status);
            ExFreePoolWithTag(NameBuffer, TAG_STRING);
            return Status;
        }

        Destination = (PWCHAR)((ULONG_PTR)*WindowStationName +
                               ALIGN_UP(sizeof(UNICODE_STRING), sizeof(PVOID)));
        MaximumLength = StrSize;
    }

    _SEH2_TRY
    {
        ProbeForWrite(*WindowStationName, sizeof(UNICODE_STRING), sizeof(ULONG));
        ProbeForWrite(Destination, MaximumLength, sizeof(WCHAR));
        RtlCopyMemory(Destination, NameBuffer, NameLength + sizeof(UNICODE_NULL));
        (*WindowStationName)->Buffer = Destination;
        (*WindowStationName)->MaximumLength = MaximumLength;
        (*WindowStationName)->Length = NameLength;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ExFreePoolWithTag(NameBuffer, TAG_STRING);
    if (!NT_SUCCESS(Status))
        goto Quit;

    /* Try to update the user's UserModeObjectAttributes */
    _SEH2_TRY
    {
        ProbeForWrite(UserModeObjectAttributes, sizeof(OBJECT_ATTRIBUTES), sizeof(ULONG));
        *LocalObjectAttributes = *UserModeObjectAttributes;

        UserModeObjectAttributes->ObjectName = *WindowStationName;
        UserModeObjectAttributes->RootDirectory = NULL;

        Status = STATUS_SUCCESS;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

Quit:
    if (!NT_SUCCESS(Status))
    {
        /* Release the window station name */
        FreeUserModeWindowStationName(*WindowStationName,
                                      *TebStaticUnicodeString,
                                      NULL, NULL);
    }

    return Status;
}

HWINSTA
APIENTRY
NtUserCreateWindowStation(
    IN POBJECT_ATTRIBUTES ObjectAttributes,
    IN ACCESS_MASK dwDesiredAccess,
    DWORD Unknown2,
    DWORD Unknown3,
    DWORD Unknown4,
    DWORD Unknown5,
    DWORD Unknown6)
{
    NTSTATUS Status = STATUS_SUCCESS;
    HWINSTA hWinSta = NULL;
    USER_INTERACTIVE_RELEASE Release = { NULL, NULL };
    OBJECT_ATTRIBUTES LocalObjectAttributes;
    UNICODE_STRING CapturedName = { 0 };
    PUNICODE_STRING WindowStationName = NULL;
    PUNICODE_STRING TebStaticUnicodeString = NULL;
    KPROCESSOR_MODE OwnerMode = UserMode;

    TRACE("NtUserCreateWindowStation called\n");

    /* Capture the object attributes and the window station name */
    _SEH2_TRY
    {
        ProbeForRead(ObjectAttributes, sizeof(OBJECT_ATTRIBUTES), sizeof(ULONG));
        LocalObjectAttributes = *ObjectAttributes;
        if (LocalObjectAttributes.Length != sizeof(OBJECT_ATTRIBUTES))
        {
            ERR("Invalid ObjectAttributes length!\n");
            Status = STATUS_INVALID_PARAMETER;
            _SEH2_LEAVE;
        }

        if (LocalObjectAttributes.ObjectName)
        {
            CapturedName = ProbeForReadUnicodeString(LocalObjectAttributes.ObjectName);
            if (CapturedName.Buffer && CapturedName.Length)
                ProbeForRead(CapturedName.Buffer, CapturedName.Length, 1);
        }

        /*
         * Check whether the caller provided a window station name together
         * with a RootDirectory handle.
         *
         * If the caller did not provide a window station name, build a new one
         * based on the logon session identifier for the calling process.
         * The new name is allocated in user-mode, as the rest of ObjectAttributes
         * already is, so that the validation performed by the Object Manager
         * can be done adequately.
         */
        if ((LocalObjectAttributes.ObjectName == NULL ||
             CapturedName.Buffer == NULL ||
             CapturedName.Length == 0 ||
             CapturedName.Buffer[0] == UNICODE_NULL)
            /* &&
            LocalObjectAttributes.RootDirectory == NULL */)
        {
            /* No, build the new window station name */
            Status = BuildUserModeWindowStationName(ObjectAttributes,
                                                    &LocalObjectAttributes,
                                                    &WindowStationName,
                                                    &TebStaticUnicodeString);
            if (!NT_SUCCESS(Status))
            {
                ERR("BuildUserModeWindowStationName() failed, Status 0x%08lx\n", Status);
                _SEH2_LEAVE;
            }
            OwnerMode = KernelMode;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status =_SEH2_GetExceptionCode();
        ERR("ObjectAttributes capture failed, Status 0x%08lx\n", Status);
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return NULL;
    }

    UserEnterExclusive();

    /* Create the window station */
    Status = IntCreateWindowStation(&hWinSta,
                                    ObjectAttributes,
                                    UserMode,
                                    OwnerMode,
                                    dwDesiredAccess,
                                    Unknown2,
                                    Unknown3,
                                    Unknown4,
                                    Unknown5,
                                    Unknown6,
                                    &Release);
    UserLeave();
    UserReleaseInteractive(&Release);

    if (NT_SUCCESS(Status))
    {
        TRACE("NtUserCreateWindowStation created window station %p with handle 0x%p\n",
              LocalObjectAttributes.ObjectName, hWinSta);
    }
    else
    {
        ASSERT(hWinSta == NULL);
        ERR("NtUserCreateWindowStation failed to create window station %p, Status 0x%08lx\n",
            LocalObjectAttributes.ObjectName, Status);
    }

    /* Try to restore the user's ObjectAttributes and release the window station name */
    FreeUserModeWindowStationName(WindowStationName,
                                  TebStaticUnicodeString,
                                  (OwnerMode == KernelMode ? ObjectAttributes : NULL),
                                  &LocalObjectAttributes);

    if (!NT_SUCCESS(Status))
    {
        ASSERT(hWinSta == NULL);
        SetLastNtError(Status);
    }

    return hWinSta;
}

/*
 * NtUserOpenWindowStation
 *
 * Opens an existing window station.
 *
 * Parameters
 *    lpszWindowStationName
 *       Name of the existing window station.
 *
 *    dwDesiredAccess
 *       Requested type of access.
 *
 * Return Value
 *    If the function succeeds, the return value is the handle to the
 *    specified window station. If the function fails, the return value
 *    is NULL.
 *
 * Remarks
 *    The returned handle can be closed with NtUserCloseWindowStation.
 *
 * Status
 *    @implemented
 */

#if DBG
/* Makes a typed reference to the session's WinSta0 by name without a handle, from the caller's own context */
static VOID
IntTestStationNameReference(VOID)
{
    static const WCHAR Leaf[] = L"\\WinSta0";
    PUSER_SESSION Session = UserGetCurrentSession();
    ULONG SessionId = PsGetCurrentProcessSessionId();
    UNICODE_STRING Path;
    PVOID Object = NULL;
    NTSTATUS Status;

    if (Session == NULL || !UserTestStationHook(L"LiberNTStationNameRef", SessionId))
        return;
    if (Session->WinStaDirName.Length > MAXUSHORT - sizeof(Leaf))
        return;
    Path.Length = 0;
    Path.MaximumLength = Session->WinStaDirName.Length + sizeof(Leaf);
    Path.Buffer = ExAllocatePoolWithTag(PagedPool, Path.MaximumLength, TAG_WINSTA);
    if (Path.Buffer == NULL)
        return;
    Status = RtlAppendUnicodeStringToString(&Path, &Session->WinStaDirName);
    if (NT_SUCCESS(Status))
        Status = RtlAppendUnicodeToString(&Path, Leaf);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByName(&Path, OBJ_CASE_INSENSITIVE, NULL, 0, ExWindowStationObjectType, KernelMode,
                                         NULL, &Object);
    }
    ExFreePoolWithTag(Path.Buffer, TAG_WINSTA);
    if (NT_SUCCESS(Status))
        ObDereferenceObject(Object);
    UserTestStationSignal(NT_SUCCESS(Status) ? L"LiberNTStationNameRefGranted" :
                          Status == STATUS_ACCESS_DENIED ? L"LiberNTStationNameRefDenied" : L"LiberNTStationNameRefOther",
                          SessionId, TRUE);
}
#endif

HWINSTA
APIENTRY
NtUserOpenWindowStation(
    IN POBJECT_ATTRIBUTES ObjectAttributes,
    IN ACCESS_MASK dwDesiredAccess)
{
    NTSTATUS Status = STATUS_SUCCESS;
    HWINSTA hWinSta = NULL;
    OBJECT_ATTRIBUTES LocalObjectAttributes;
    UNICODE_STRING CapturedName = { 0 };
    PUNICODE_STRING WindowStationName = NULL;
    PUNICODE_STRING TebStaticUnicodeString = NULL;
    KPROCESSOR_MODE OwnerMode = UserMode;

    TRACE("NtUserOpenWindowStation called\n");

    /* Capture the object attributes and the window station name */
    _SEH2_TRY
    {
        ProbeForRead(ObjectAttributes, sizeof(OBJECT_ATTRIBUTES), sizeof(ULONG));
        LocalObjectAttributes = *ObjectAttributes;
        if (LocalObjectAttributes.Length != sizeof(OBJECT_ATTRIBUTES))
        {
            ERR("Invalid ObjectAttributes length!\n");
            Status = STATUS_INVALID_PARAMETER;
            _SEH2_LEAVE;
        }

        if (LocalObjectAttributes.ObjectName)
        {
            CapturedName = ProbeForReadUnicodeString(LocalObjectAttributes.ObjectName);
            if (CapturedName.Buffer && CapturedName.Length)
                ProbeForRead(CapturedName.Buffer, CapturedName.Length, 1);
        }

        /*
         * Check whether the caller did not provide a window station name,
         * or provided the special "Service-0x00000000-00000000$" name.
         *
         * NOTE: On Windows, the special "Service-0x00000000-00000000$" string
         * is used instead of an empty name (observed when API-monitoring
         * OpenWindowStation() called with an empty window station name).
         */
        if ((LocalObjectAttributes.ObjectName == NULL ||
             CapturedName.Buffer == NULL ||
             CapturedName.Length == 0 ||
             CapturedName.Buffer[0] == UNICODE_NULL)
            /* &&
            LocalObjectAttributes.RootDirectory == NULL */)
        {
            /* No, remember that for later */
            LocalObjectAttributes.ObjectName = NULL;
        }
        if (LocalObjectAttributes.ObjectName &&
            CapturedName.Length ==
                sizeof(L"Service-0x00000000-00000000$") - sizeof(UNICODE_NULL) &&
            _wcsnicmp(CapturedName.Buffer,
                      L"Service-0x00000000-00000000$",
                      CapturedName.Length / sizeof(WCHAR)) == 0)
        {
            /* No, remember that for later */
            LocalObjectAttributes.ObjectName = NULL;
        }

        /*
         * If the caller did not provide a window station name, build a new one
         * based on the logon session identifier for the calling process.
         * The new name is allocated in user-mode, as the rest of ObjectAttributes
         * already is, so that the validation performed by the Object Manager
         * can be done adequately.
         */
        if (!LocalObjectAttributes.ObjectName)
        {
            /* No, build the new window station name */
            Status = BuildUserModeWindowStationName(ObjectAttributes,
                                                    &LocalObjectAttributes,
                                                    &WindowStationName,
                                                    &TebStaticUnicodeString);
            if (!NT_SUCCESS(Status))
            {
                ERR("BuildUserModeWindowStationName() failed, Status 0x%08lx\n", Status);
                _SEH2_LEAVE;
            }
            OwnerMode = KernelMode;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status =_SEH2_GetExceptionCode();
        ERR("ObjectAttributes capture failed, Status 0x%08lx\n", Status);
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return NULL;
    }

#if DBG
    IntTestStationNameReference();
#endif

    /* Open the window station */
    Status = ObOpenObjectByName(ObjectAttributes,
                                ExWindowStationObjectType,
                                UserMode,
                                NULL,
                                dwDesiredAccess,
                                NULL,
                                (PVOID*)&hWinSta);
    if (NT_SUCCESS(Status))
    {
        TRACE("NtUserOpenWindowStation opened window station %p with handle 0x%p\n",
              LocalObjectAttributes.ObjectName, hWinSta);
    }
    else
    {
        ASSERT(hWinSta == NULL);
        ERR("NtUserOpenWindowStation failed to open window station %p, Status 0x%08lx\n",
            LocalObjectAttributes.ObjectName, Status);
    }

    /* Try to restore the user's ObjectAttributes and release the window station name */
    FreeUserModeWindowStationName(WindowStationName,
                                  TebStaticUnicodeString,
                                  (OwnerMode == KernelMode ? ObjectAttributes : NULL),
                                  &LocalObjectAttributes);

    if (!NT_SUCCESS(Status))
    {
        ASSERT(hWinSta == NULL);
        SetLastNtError(Status);
    }

    return hWinSta;
}

/*
 * NtUserCloseWindowStation
 *
 * Closes a window station handle.
 *
 * Parameters
 *    hWinSta
 *       Handle to the window station.
 *
 * Return Value
 *    Status
 *
 * Remarks
 *    The window station handle can be created with NtUserCreateWindowStation
 *    or NtUserOpenWindowStation. Attempts to close a handle to the window
 *    station assigned to the calling process will fail.
 *
 * Status
 *    @implemented
 */

BOOL
APIENTRY
NtUserCloseWindowStation(
    HWINSTA hWinSta)
{
    PWINSTATION_OBJECT Object;
    NTSTATUS Status;

    TRACE("NtUserCloseWindowStation called (%p)\n", hWinSta);

    if (hWinSta == UserGetProcessWindowStation())
    {
        ERR("Attempted to close process window station\n");
        return FALSE;
    }

    Status = IntValidateWindowStationHandle(hWinSta,
                                            UserMode,
                                            0,
                                            &Object,
                                            NULL);
    if (!NT_SUCCESS(Status))
    {
        ERR("Validation of window station handle (%p) failed\n", hWinSta);
        return FALSE;
    }

    ObDereferenceObject(Object);

    TRACE("Closing window station handle (%p)\n", hWinSta);

    Status = ObCloseHandle(hWinSta, UserMode);
    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return FALSE;
    }

    return TRUE;
}

/*
 * NtUserGetObjectInformation
 *
 * The NtUserGetObjectInformation function retrieves information about a
 * window station or desktop object.
 *
 * Parameters
 *    hObj
 *       Handle to the window station or desktop object for which to
 *       return information. This can be a handle of type HDESK or HWINSTA
 *       (for example, a handle returned by NtUserCreateWindowStation,
 *       NtUserOpenWindowStation, NtUserCreateDesktop, or NtUserOpenDesktop).
 *
 *    nIndex
 *       Specifies the object information to be retrieved.
 *
 *    pvInfo
 *       Pointer to a buffer to receive the object information.
 *
 *    nLength
 *       Specifies the size, in bytes, of the buffer pointed to by the
 *       pvInfo parameter.
 *
 *    lpnLengthNeeded
 *       Pointer to a variable receiving the number of bytes required to
 *       store the requested information. If this variable's value is
 *       greater than the value of the nLength parameter when the function
 *       returns, the function returns FALSE, and none of the information
 *       is copied to the pvInfo buffer. If the value of the variable pointed
 *       to by lpnLengthNeeded is less than or equal to the value of nLength,
 *       the entire information block is copied.
 *
 * Return Value
 *    If the function succeeds, the return value is nonzero. If the function
 *    fails, the return value is zero.
 *
 * Status
 *    @unimplemented
 */

BOOL APIENTRY
NtUserGetObjectInformation(
    HANDLE hObject,
    DWORD nIndex,
    PVOID pvInformation,
    DWORD nLength,
    PDWORD nLengthNeeded)
{
    NTSTATUS Status;
    PWINSTATION_OBJECT WinStaObject = NULL;
    PDESKTOP DesktopObject = NULL;
    POBJECT_HEADER ObjectHeader;
    POBJECT_HEADER_NAME_INFO NameInfo;
    OBJECT_HANDLE_INFORMATION HandleInfo;
    USEROBJECTFLAGS ObjectFlags;
    PUNICODE_STRING pStrNameU = NULL;
    PVOID pvData = NULL;
    SIZE_T nDataSize = 0;
    EX_WIN32_PIN UsePin = { 0 };

    _SEH2_TRY
    {
        if (nLengthNeeded)
            ProbeForWrite(nLengthNeeded, sizeof(*nLengthNeeded), 1);
        ProbeForWrite(pvInformation, nLength, 1);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        SetLastNtError(_SEH2_GetExceptionCode());
        return FALSE;
    }
    _SEH2_END;

    /* Try window station */
    TRACE("Trying to open window station 0x%p\n", hObject);
    Status = ObReferenceObjectByHandle(hObject,
                                       0,
                                       ExWindowStationObjectType,
                                       UserMode,
                                       (PVOID*)&WinStaObject,
                                       &HandleInfo);

    if (Status == STATUS_OBJECT_TYPE_MISMATCH)
    {
        /* Try desktop */
        TRACE("Trying to open desktop %p\n", hObject);
        WinStaObject = NULL;
        Status = ObReferenceObjectByHandle(hObject,
                                           0,
                                           ExDesktopObjectType,
                                           UserMode,
                                           (PVOID*)&DesktopObject,
                                           &HandleInfo);
    }

    if (!NT_SUCCESS(Status))
    {
        ERR("Failed: 0x%x\n", Status);
        goto Exit;
    }

    TRACE("WinSta or Desktop opened!\n");

    /* Get data */
    switch (nIndex)
    {
        case UOI_FLAGS:
        {
            ObjectFlags.fReserved = FALSE;
            ObjectFlags.fInherit = !!(HandleInfo.HandleAttributes & OBJ_INHERIT);

            ObjectFlags.dwFlags = 0;
            if (WinStaObject != NULL)
            {
                if (!(WinStaObject->Flags & WSS_NOIO))
                    ObjectFlags.dwFlags |= WSF_VISIBLE;
            }
            else if (DesktopObject != NULL)
            {
                FIXME("Setting DF_ALLOWOTHERACCOUNTHOOK is unimplemented.\n");
            }
            else
            {
                ERR("No associated WinStaObject nor DesktopObject!\n");
            }

            pvData = &ObjectFlags;
            nDataSize = sizeof(ObjectFlags);
            Status = STATUS_SUCCESS;
            break;
        }

        case UOI_NAME:
        {
            if (WinStaObject != NULL)
            {
                ObjectHeader = OBJECT_TO_OBJECT_HEADER(WinStaObject);
                NameInfo = OBJECT_HEADER_TO_NAME_INFO(ObjectHeader);

                if (NameInfo && (NameInfo->Name.Length > 0))
                {
                    /* Named window station */
                    pStrNameU = &NameInfo->Name;
                    nDataSize = pStrNameU->Length + sizeof(UNICODE_NULL);
                }
                else
                {
                    /* Unnamed window station (should never happen!) */
                    ASSERT(FALSE);
                    pStrNameU = NULL;
                    nDataSize = sizeof(UNICODE_NULL);
                }
                Status = STATUS_SUCCESS;
            }
            else if (DesktopObject != NULL)
            {
                if (ExQueryWin32ObjectLife(DesktopObject) != ExWin32LifeReady)
                {
                    Status = STATUS_ACCESS_DENIED;
                    break;
                }
                Status = ExAdmitWin32ObjectUse(DesktopObject, &UsePin);
                if (!NT_SUCCESS(Status))
                    break;
                pvData = DesktopObject->pDeskInfo->szDesktopName;
                nDataSize = (wcslen(DesktopObject->pDeskInfo->szDesktopName) + 1) * sizeof(WCHAR);
            }
            else
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            break;
        }

        case UOI_TYPE:
        {
            if (WinStaObject != NULL)
            {
                pStrNameU = &ObGetObjectType(WinStaObject)->Name;
                nDataSize = pStrNameU->Length + sizeof(UNICODE_NULL);
                Status = STATUS_SUCCESS;
            }
            else if (DesktopObject != NULL)
            {
                pStrNameU = &ObGetObjectType(DesktopObject)->Name;
                nDataSize = pStrNameU->Length + sizeof(UNICODE_NULL);
                Status = STATUS_SUCCESS;
            }
            else
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            break;
        }

        case UOI_USER_SID:
            Status = STATUS_NOT_IMPLEMENTED;
            ERR("UOI_USER_SID unimplemented!\n");
            break;

        default:
            Status = STATUS_INVALID_PARAMETER;
            break;
    }

Exit:
    if ((Status == STATUS_SUCCESS) && (nLength < nDataSize))
        Status = STATUS_BUFFER_TOO_SMALL;

    _SEH2_TRY
    {
        if (nLengthNeeded)
            *nLengthNeeded = nDataSize;

        /* Try to copy data to caller */
        if (Status == STATUS_SUCCESS && (nDataSize > 0))
        {
            TRACE("Trying to copy data to caller (len = %lu, len needed = %lu)\n", nLength, nDataSize);
            if (pvData)
            {
                /* Copy the data */
                RtlCopyMemory(pvInformation, pvData, nDataSize);
            }
            else if (pStrNameU)
            {
                /* Copy and NULL-terminate the string */
                RtlCopyMemory(pvInformation, pStrNameU->Buffer, pStrNameU->Length);
                ((PWCHAR)pvInformation)[pStrNameU->Length / sizeof(WCHAR)] = UNICODE_NULL;
            }
            else
            {
                /* Zero the memory */
                RtlZeroMemory(pvInformation, nDataSize);
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ExReleaseWin32Pin(&UsePin);

    /* Release objects */
    if (DesktopObject != NULL)
        ObDereferenceObject(DesktopObject);
    if (WinStaObject != NULL)
        ObDereferenceObject(WinStaObject);

    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return FALSE;
    }

    return TRUE;
}

/*
 * NtUserSetObjectInformation
 *
 * The NtUserSetObjectInformation function sets information about a
 * window station or desktop object.
 *
 * Parameters
 *    hObj
 *       Handle to the window station or desktop object for which to set
 *       object information. This value can be a handle of type HDESK or
 *       HWINSTA.
 *
 *    nIndex
 *       Specifies the object information to be set.
 *
 *    pvInfo
 *       Pointer to a buffer containing the object information.
 *
 *    nLength
 *       Specifies the size, in bytes, of the information contained in the
 *       buffer pointed to by pvInfo.
 *
 * Return Value
 *    If the function succeeds, the return value is nonzero. If the function
 *    fails the return value is zero.
 *
 * Status
 *    @unimplemented
 */

BOOL
APIENTRY
NtUserSetObjectInformation(
    HANDLE hObject,
    DWORD nIndex,
    PVOID pvInformation,
    DWORD nLength)
{
    NTSTATUS Status;
    PVOID Object;
    USEROBJECTFLAGS ObjectFlags = {0};
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION HandleFlags;

    if (nIndex != UOI_FLAGS || !pvInformation || nLength < sizeof(ObjectFlags))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    _SEH2_TRY
    {
        ProbeForRead(pvInformation, sizeof(ObjectFlags), 1);
        ObjectFlags = *(PUSEROBJECTFLAGS)pvInformation;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        SetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    Status = ObReferenceObjectByHandle(hObject, 0, ExWindowStationObjectType, UserMode, &Object, NULL);
    if (Status == STATUS_OBJECT_TYPE_MISMATCH)
        Status = ObReferenceObjectByHandle(hObject, 0, ExDesktopObjectType, UserMode, &Object, NULL);
    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return FALSE;
    }
    ObDereferenceObject(Object);

    Status = ZwQueryObject(hObject, ObjectHandleFlagInformation, &HandleFlags, sizeof(HandleFlags), NULL);
    if (NT_SUCCESS(Status))
    {
        HandleFlags.Inherit = !!ObjectFlags.fInherit;
        Status = ZwSetInformationObject(hObject, ObjectHandleFlagInformation, &HandleFlags, sizeof(HandleFlags));
    }
    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return FALSE;
    }

    return TRUE;
}


HWINSTA FASTCALL
UserGetProcessWindowStation(VOID)
{
    PPROCESSINFO ppi = PsGetCurrentProcessWin32Process();

    return ppi->hwinsta;
}


/*
 * NtUserGetProcessWindowStation
 *
 * Returns a handle to the current process window station.
 *
 * Return Value
 *    If the function succeeds, the return value is handle to the window
 *    station assigned to the current process. If the function fails, the
 *    return value is NULL.
 *
 * Status
 *    @implemented
 */

HWINSTA APIENTRY
NtUserGetProcessWindowStation(VOID)
{
    return UserGetProcessWindowStation();
}

BOOL FASTCALL
UserSetProcessWindowStation(HWINSTA hWindowStation)
{
    NTSTATUS Status;
    PPROCESSINFO ppi;
    OBJECT_HANDLE_INFORMATION ObjectHandleInfo;
    PWINSTATION_OBJECT NewWinSta = NULL, OldWinSta;
    HWINSTA hCacheWinSta;

    ppi = PsGetCurrentProcessWin32Process();

    /* Reference the new window station */
    if (hWindowStation != NULL)
    {
        Status = IntValidateWindowStationHandle(hWindowStation,
                                                UserMode,
                                                0,
                                                &NewWinSta,
                                                &ObjectHandleInfo);
        if (!NT_SUCCESS(Status))
        {
            TRACE("Validation of window station handle 0x%p failed\n", hWindowStation);
            SetLastNtError(Status);
            return FALSE;
        }
        ASSERT(ppi->peProcess == PsGetCurrentProcess());
        Status = IntAdmitAssociation(NewWinSta, ppi->peProcess);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(NewWinSta);
            SetLastNtError(Status);
            return FALSE;
        }
    }

    OldWinSta = ppi->prpwinsta;
    hCacheWinSta = PsGetProcessWin32WindowStation(ppi->peProcess);

    /* Dereference the previous window station */
    if (OldWinSta != NULL)
    {
        ObDereferenceObject(OldWinSta);
    }

    /*
     * FIXME: Don't allow changing the window station if there are threads that are attached to desktops and own GUI objects?
     */

    /* Close the cached EPROCESS window station handle if needed */
    if (hCacheWinSta != NULL)
    {
        /* Reference the window station */
        Status = ObReferenceObjectByHandle(hCacheWinSta,
                                           0,
                                           ExWindowStationObjectType,
                                           UserMode,
                                           (PVOID*)&OldWinSta,
                                           NULL);
        if (!NT_SUCCESS(Status))
        {
            ERR("Failed to reference the inherited window station, Status 0x%08lx\n", Status);
            /* We failed, reset the cache */
            hCacheWinSta = NULL;
            PsSetProcessWindowStation(ppi->peProcess, hCacheWinSta);
        }
        else
        {
            /*
             * Close the old handle and reset the cache only
             * if we are setting a different window station.
             */
            if (NewWinSta != OldWinSta)
            {
                ObCloseHandle(hCacheWinSta, UserMode);
                hCacheWinSta = NULL;
                PsSetProcessWindowStation(ppi->peProcess, hCacheWinSta);
            }

            /* Dereference the window station */
            ObDereferenceObject(OldWinSta);
        }
    }

    /* Duplicate and save a new cached EPROCESS window station handle */
    if ((hCacheWinSta == NULL) && (hWindowStation != NULL))
    {
        Status = ZwDuplicateObject(ZwCurrentProcess(),
                                   hWindowStation,
                                   ZwCurrentProcess(),
                                   (PHANDLE)&hCacheWinSta,
                                   0,
                                   0,
                                   DUPLICATE_SAME_ACCESS);
        if (!NT_SUCCESS(Status))
        {
            ERR("UserSetProcessWindowStation: Failed to duplicate the window station handle, Status 0x%08lx\n", Status);
        }
        else
        {
            PsSetProcessWindowStation(ppi->peProcess, hCacheWinSta);
        }
    }

    ppi->prpwinsta = NewWinSta;
    ppi->hwinsta = hWindowStation;
    ppi->amwinsta = hWindowStation != NULL ? ObjectHandleInfo.GrantedAccess : 0;
    TRACE("WS : Granted Access 0x%08lx\n",ppi->amwinsta);

    if (RtlAreAllAccessesGranted(ppi->amwinsta, WINSTA_READSCREEN))
    {
        ppi->W32PF_flags |= W32PF_READSCREENACCESSGRANTED;
    }
    else
    {
        ppi->W32PF_flags &= ~W32PF_READSCREENACCESSGRANTED;
    }

    if (NewWinSta && !(NewWinSta->Flags & WSS_NOIO))
    {
        ppi->W32PF_flags |= W32PF_IOWINSTA;
    }
    else /* Might be closed if the handle is NULL */
    {
        ppi->W32PF_flags &= ~W32PF_IOWINSTA;
    }
    return TRUE;
}

/*
 * NtUserSetProcessWindowStation
 *
 * Assigns a window station to the current process.
 *
 * Parameters
 *    hWinSta
 *       Handle to the window station.
 *
 * Return Value
 *    Status
 *
 * Status
 *    @implemented
 */

BOOL APIENTRY
NtUserSetProcessWindowStation(HWINSTA hWindowStation)
{
    BOOL ret;

    UserEnterExclusive();

    ret = UserSetProcessWindowStation(hWindowStation);

    UserLeave();

    return ret;
}

/*
 * NtUserLockWindowStation
 *
 * Locks switching desktops. Only the logon application is allowed to call this function.
 *
 * Status
 *    @implemented
 */

BOOL APIENTRY
NtUserLockWindowStation(HWINSTA hWindowStation)
{
    PWINSTATION_OBJECT Object;
    NTSTATUS Status;

    TRACE("About to set process window station with handle (%p)\n",
          hWindowStation);

    if (!UserIsLogonProcess(PsGetCurrentProcessId()))
    {
        ERR("Unauthorized process attempted to lock the window station!\n");
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Status = IntValidateWindowStationHandle(hWindowStation,
                                            UserMode,
                                            0,
                                            &Object,
                                            NULL);
    if (!NT_SUCCESS(Status))
    {
        TRACE("Validation of window station handle (%p) failed\n",
              hWindowStation);
        SetLastNtError(Status);
        return FALSE;
    }

    Status = IntAdmitAssociation(Object, PsGetCurrentProcess());
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Object);
        SetLastNtError(Status);
        return FALSE;
    }

    Object->Flags |= WSS_LOCKED;

    ObDereferenceObject(Object);
    return TRUE;
}

/*
 * NtUserUnlockWindowStation
 *
 * Unlocks switching desktops. Only the logon application is allowed to call this function.
 *
 * Status
 *    @implemented
 */

BOOL APIENTRY
NtUserUnlockWindowStation(HWINSTA hWindowStation)
{
    PWINSTATION_OBJECT Object;
    NTSTATUS Status;
    BOOL Ret;

    TRACE("About to set process window station with handle (%p)\n",
          hWindowStation);

    if (!UserIsLogonProcess(PsGetCurrentProcessId()))
    {
        ERR("Unauthorized process attempted to unlock the window station!\n");
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Status = IntValidateWindowStationHandle(hWindowStation,
                                            UserMode,
                                            0,
                                            &Object,
                                            NULL);
    if (!NT_SUCCESS(Status))
    {
        TRACE("Validation of window station handle (%p) failed\n",
              hWindowStation);
        SetLastNtError(Status);
        return FALSE;
    }

    Status = IntAdmitAssociation(Object, PsGetCurrentProcess());
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Object);
        SetLastNtError(Status);
        return FALSE;
    }

    Ret = (Object->Flags & WSS_LOCKED) == WSS_LOCKED;
    Object->Flags &= ~WSS_LOCKED;

    ObDereferenceObject(Object);
    return Ret;
}

#define USER_NAME_LIST_HEADER_SIZE FIELD_OFFSET(USER_NAME_LIST, Strings[1])

static NTSTATUS FASTCALL
CopyUserNameList(
    PUSER_NAME_LIST NameList,
    ULONG TotalSize,
    ULONG dwSize,
    PUSER_NAME_LIST lpBuffer,
    PULONG pRequiredSize)
{
    ULONG Available, CopyBytes = 0, NameBytes, Index, UsedSize;
    PWCHAR Name;
    NTSTATUS Status;

    if (dwSize <= USER_NAME_LIST_HEADER_SIZE)
        return STATUS_INVALID_HANDLE;

    if (pRequiredSize)
    {
        Status = MmCopyToCaller(pRequiredSize, &TotalSize, sizeof(TotalSize));
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Available = dwSize - USER_NAME_LIST_HEADER_SIZE;
    Name = NameList->Strings;
    for (Index = 0; Index < NameList->Count; ++Index)
    {
        NameBytes = ((ULONG)wcslen(Name) + 1) * sizeof(WCHAR);
        if (NameBytes > Available - CopyBytes)
            break;
        CopyBytes += NameBytes;
        Name += NameBytes / sizeof(WCHAR);
    }

    UsedSize = USER_NAME_LIST_HEADER_SIZE + CopyBytes;
    NameList->Size = UsedSize;
    NameList->Strings[CopyBytes / sizeof(WCHAR)] = UNICODE_NULL;

    Status = MmCopyToCaller(lpBuffer, NameList, UsedSize);
    if (!NT_SUCCESS(Status))
        return Status;

    return dwSize < TotalSize ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
}

static NTSTATUS FASTCALL
IntQueryWindowStationDirectory(
    _In_ HANDLE DirectoryHandle,
    _Out_ PVOID *DirectoryBuffer)
{
    NTSTATUS Status;
    PVOID Buffer;
    ULONG Context, QueryLength, BufferSize = PAGE_SIZE;

    *DirectoryBuffer = NULL;
    for (;;)
    {
        Buffer = ExAllocatePoolWithTag(PagedPool, BufferSize, TAG_WINSTA);
        if (!Buffer)
            return STATUS_NO_MEMORY;

        RtlZeroMemory(Buffer, BufferSize);
        Context = 0;
        QueryLength = 0;
        Status = ZwQueryDirectoryObject(DirectoryHandle,
                                        Buffer,
                                        BufferSize,
                                        FALSE,
                                        TRUE,
                                        &Context,
                                        &QueryLength);
        if (Status == STATUS_NO_MORE_ENTRIES)
            Status = STATUS_SUCCESS;
        if (NT_SUCCESS(Status) &&
            Status != STATUS_MORE_ENTRIES &&
            Status != STATUS_BUFFER_TOO_SMALL &&
            Status != STATUS_BUFFER_OVERFLOW)
        {
            *DirectoryBuffer = Buffer;
            return STATUS_SUCCESS;
        }

        ExFreePoolWithTag(Buffer, TAG_WINSTA);
        if (Status != STATUS_MORE_ENTRIES &&
            Status != STATUS_BUFFER_TOO_SMALL &&
            Status != STATUS_BUFFER_OVERFLOW)
        {
            return Status;
        }
        if (BufferSize > MAXULONG / 2)
            return STATUS_INTEGER_OVERFLOW;
        BufferSize *= 2;
    }
}

/* Walks the session's live stations from its registry under the owner's rundown, never reopening them by name */
VOID FASTCALL
UserForEachSessionDesktop(
    _In_ PUSER_SESSION Session,
    _In_ VOID (FASTCALL *Callback)(PDESKTOP Desktop))
{
    PWINSTATION_OBJECT *Stations;
    PDESKTOP *Desktops;
    ULONG Count, Index, DesktopCount, DesktopIndex;

    if (Session == NULL)
        return;
    ASSERT(PsGetCurrentProcessSessionId() == Session->SessionId);
    ASSERT(Session->Win32Registry != NULL);
    if (Session->Win32Registry == NULL)
        return;
    if (!NT_SUCCESS(ExAcquireWin32RegistryRundown(Session->Win32Registry)))
        return;
    if (NT_SUCCESS(ExReferenceWin32StationBodies(Session->Win32Registry, TAG_WINSTA, (PVOID **)&Stations, &Count)))
    {
        for (Index = 0; Index < Count; Index++)
        {
            if (NT_SUCCESS(IntReferenceStationDesktops(Stations[Index], TAG_WINSTA, &Desktops, &DesktopCount)))
            {
                for (DesktopIndex = 0; DesktopIndex < DesktopCount; DesktopIndex++)
                    Callback(Desktops[DesktopIndex]);
                IntDereferenceStationDesktops(Desktops, DesktopCount, TAG_WINSTA);
            }
            ObDereferenceObject(Stations[Index]);
        }
        if (Stations != NULL)
            ExFreePoolWithTag(Stations, TAG_WINSTA);
    }
    ExReleaseWin32ObjectRundown(Session->Win32Registry);
}

static NTSTATUS FASTCALL
BuildWindowStationNameList(
    ULONG dwSize,
    PUSER_NAME_LIST lpBuffer,
    PULONG pRequiredSize)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;
    HANDLE DirectoryHandle;
    PVOID Buffer = NULL;
    ULONG ReturnLength, EntryCount, NameBytes;
    POBJECT_DIRECTORY_INFORMATION DirEntry;
    PUSER_NAME_LIST NameList = NULL;
    PWCHAR Name;

    if (dwSize <= USER_NAME_LIST_HEADER_SIZE)
        return STATUS_INVALID_HANDLE;

    /* FIXME: Win32k should maintain this list instead of querying the directory. */
    InitializeObjectAttributes(&ObjectAttributes,
                               UserGetWinStaDirName(PsGetCurrentProcess()),
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ZwOpenDirectoryObject(&DirectoryHandle,
                                   DIRECTORY_QUERY,
                                   &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IntQueryWindowStationDirectory(DirectoryHandle, &Buffer);
    if (!NT_SUCCESS(Status))
        goto Quit;

    ReturnLength = USER_NAME_LIST_HEADER_SIZE;
    EntryCount = 0;
    for (DirEntry = Buffer; DirEntry->Name.Length; ++DirEntry)
    {
        NameBytes = DirEntry->Name.Length + sizeof(WCHAR);
        if (ReturnLength > MAXULONG - NameBytes)
        {
            Status = STATUS_INTEGER_OVERFLOW;
            goto Quit;
        }
        ReturnLength += NameBytes;
        ++EntryCount;
    }

    NameList = ExAllocatePoolWithTag(PagedPool, ReturnLength, TAG_WINSTA);
    if (!NameList)
    {
        Status = STATUS_NO_MEMORY;
        goto Quit;
    }

    NameList->Count = EntryCount;
    Name = NameList->Strings;
    for (DirEntry = Buffer; DirEntry->Name.Length; ++DirEntry)
    {
        RtlCopyMemory(Name, DirEntry->Name.Buffer, DirEntry->Name.Length);
        Name += DirEntry->Name.Length / sizeof(WCHAR);
        *Name++ = UNICODE_NULL;
    }
    *Name = UNICODE_NULL;

    Status = CopyUserNameList(NameList,
                              ReturnLength,
                              dwSize,
                              lpBuffer,
                              pRequiredSize);

Quit:
    if (NameList)
        ExFreePoolWithTag(NameList, TAG_WINSTA);
    if (Buffer)
        ExFreePoolWithTag(Buffer, TAG_WINSTA);
    ZwClose(DirectoryHandle);
    return Status;
}

static NTSTATUS FASTCALL
BuildDesktopNameList(
    HWINSTA hWindowStation,
    ULONG dwSize,
    PUSER_NAME_LIST lpBuffer,
    PULONG pRequiredSize)
{
    EX_WIN32_PIN UsePin;
    NTSTATUS Status;
    PWINSTATION_OBJECT WindowStation;
    PDESKTOP DesktopObject, *Desktops;
    ULONG EntryCount, ReturnLength, NameBytes, Count, Index;
    UNICODE_STRING DesktopName;
    PUSER_NAME_LIST NameList;
    PWCHAR Name;

    if (dwSize <= USER_NAME_LIST_HEADER_SIZE)
        return STATUS_INVALID_HANDLE;

    Status = IntValidateWindowStationHandle(hWindowStation,
                                            UserMode,
                                            0,
                                            &WindowStation,
                                            NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ExAdmitWin32ObjectUse(WindowStation, &UsePin);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(WindowStation);
        return Status;
    }

    Status = IntReferenceStationDesktops(WindowStation, TAG_WINSTA, &Desktops, &Count);
    if (!NT_SUCCESS(Status))
    {
        ExReleaseWin32Pin(&UsePin);
        ObDereferenceObject(WindowStation);
        return Status;
    }

    ReturnLength = USER_NAME_LIST_HEADER_SIZE;
    EntryCount = 0;
    for (Index = 0; Index < Count; Index++)
    {
        DesktopObject = Desktops[Index];
        RtlInitUnicodeString(&DesktopName, DesktopObject->pDeskInfo->szDesktopName);
        NameBytes = DesktopName.Length + sizeof(WCHAR);
        if (ReturnLength > MAXULONG - NameBytes)
        {
            IntDereferenceStationDesktops(Desktops, Count, TAG_WINSTA);
            ExReleaseWin32Pin(&UsePin);
            ObDereferenceObject(WindowStation);
            return STATUS_INTEGER_OVERFLOW;
        }
        ReturnLength += NameBytes;
        ++EntryCount;
    }

    NameList = ExAllocatePoolWithTag(PagedPool, ReturnLength, TAG_WINSTA);
    if (!NameList)
    {
        IntDereferenceStationDesktops(Desktops, Count, TAG_WINSTA);
        ExReleaseWin32Pin(&UsePin);
        ObDereferenceObject(WindowStation);
        return STATUS_NO_MEMORY;
    }

    NameList->Count = EntryCount;
    Name = NameList->Strings;
    for (Index = 0; Index < Count; Index++)
    {
        DesktopObject = Desktops[Index];
        RtlInitUnicodeString(&DesktopName, DesktopObject->pDeskInfo->szDesktopName);
        RtlCopyMemory(Name, DesktopName.Buffer, DesktopName.Length);
        Name += DesktopName.Length / sizeof(WCHAR);
        *Name++ = UNICODE_NULL;
    }
    *Name = UNICODE_NULL;
    IntDereferenceStationDesktops(Desktops, Count, TAG_WINSTA);

    Status = CopyUserNameList(NameList,
                              ReturnLength,
                              dwSize,
                              lpBuffer,
                              pRequiredSize);

    ExFreePoolWithTag(NameList, TAG_WINSTA);
    ExReleaseWin32Pin(&UsePin);
    ObDereferenceObject(WindowStation);
    return Status;
}

/*
 * NtUserBuildNameList
 *
 * Function used for enumeration of desktops or window stations.
 *
 * Parameters
 *    hWinSta
 *       For enumeration of window stations this parameter must be set to
 *       zero. Otherwise it's handle for window station.
 *
 *    dwSize
 *       Size of buffer passed by caller.
 *
 *    lpBuffer
 *       Buffer passed by caller. It receives the size and count followed by
 *       NULL-terminated window station/desktop names and a final NULL.
 *
 *    pRequiredSize
 *       If the function succeeds, this is the number of bytes copied.
 *       Otherwise it's size of buffer needed for function to succeed.
 *
 * Status
 *    @implemented
 */

NTSTATUS APIENTRY
NtUserBuildNameList(
    HWINSTA hWindowStation,
    ULONG dwSize,
    PUSER_NAME_LIST lpBuffer,
    PULONG pRequiredSize)
{
    /* The WindowStation name list and desktop name list are build in completely
       different ways. Call the appropriate function */
    return NULL == hWindowStation ? BuildWindowStationNameList(dwSize, lpBuffer, pRequiredSize) :
           BuildDesktopNameList(hWindowStation, dwSize, lpBuffer, pRequiredSize);
}

/*
 * @implemented
 */
BOOL APIENTRY
NtUserSetLogonNotifyWindow(HWND hWnd)
{
    BOOL Ret = FALSE;
    PUSER_SESSION Session;

    UserEnterExclusive();

    if (!IntIsWindow(hWnd))
        goto Leave;

    if (!UserIsLogonProcess(PsGetCurrentProcessId()))
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        goto Leave;
    }

    Session = UserGetCurrentSession();
    if (!Session)
        goto Leave;

    Session->SasWindow = hWnd;
    Ret = TRUE;

Leave:
    UserLeave();
    return Ret;
}

BOOL
APIENTRY
NtUserLockWorkStation(VOID)
{
    BOOL ret;
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();

    UserEnterExclusive();

    if (pti->rpdesk == IntGetActiveDesktop())
    {
        ret = UserPostMessageToSas(WM_LOGONNOTIFY, LN_LOCK_WORKSTATION, 0);
    }
    else
    {
        ret = FALSE;
    }

    UserLeave();

    return ret;
}

BOOL
NTAPI
NtUserSetWindowStationUser(
    IN HWINSTA hWindowStation,
    IN PLUID pluid,
    IN PSID psid OPTIONAL,
    IN DWORD size)
{
    BOOL Ret = FALSE;
    NTSTATUS Status;
    PWINSTATION_OBJECT WindowStation = NULL;
    LUID luidUser;

    UserEnterExclusive();

    if (!UserIsLogonProcess(PsGetCurrentProcessId()))
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        goto Leave;
    }

    /* Validate the window station */
    Status = IntValidateWindowStationHandle(hWindowStation,
                                            UserMode,
                                            0,
                                            &WindowStation,
                                            NULL);
    if (!NT_SUCCESS(Status))
    {
        goto Leave;
    }
    Status = IntAdmitAssociation(WindowStation, PsGetCurrentProcess());
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(WindowStation);
        WindowStation = NULL;
        SetLastNtError(Status);
        goto Leave;
    }

    /* Capture the user LUID */
    _SEH2_TRY
    {
        ProbeForRead(pluid, sizeof(LUID), 1);
        luidUser = *pluid;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
        _SEH2_YIELD(goto Leave);
    }
    _SEH2_END;

    /* Reset the window station user LUID */
    RtlZeroMemory(&WindowStation->luidUser, sizeof(LUID));

    /* Reset the window station user SID */
    if (WindowStation->psidUser)
    {
        ExFreePoolWithTag(WindowStation->psidUser, USERTAG_SECURITY);
        WindowStation->psidUser = NULL;
    }

    /* Copy the new user SID if one has been provided */
    if (psid)
    {
        WindowStation->psidUser = ExAllocatePoolWithTag(PagedPool, size, USERTAG_SECURITY);
        if (WindowStation->psidUser == NULL)
        {
            EngSetLastError(ERROR_OUTOFMEMORY);
            goto Leave;
        }

        Status = STATUS_SUCCESS;
        _SEH2_TRY
        {
            ProbeForRead(psid, size, 1);
            RtlCopyMemory(WindowStation->psidUser, psid, size);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(WindowStation->psidUser, USERTAG_SECURITY);
            WindowStation->psidUser = NULL;
            goto Leave;
        }
    }

    /* Copy the new user LUID */
    WindowStation->luidUser = luidUser;

    Ret = TRUE;

Leave:
    if (WindowStation)
        ObDereferenceObject(WindowStation);

    UserLeave();
    return Ret;
}

/* EOF */
