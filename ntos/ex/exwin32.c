/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Desktop and window station object types the window manager fills
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <internal/exwin32reg.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

POBJECT_TYPE ExWindowStationObjectType = NULL;
POBJECT_TYPE ExDesktopObjectType = NULL;

/*
 * The kernel owns these two object types, but everything they mean lives in the
 * window manager. These hold what it gave us to call; until it has given us
 * anything, the methods do nothing and say yes.
 */
PKWIN32_SESSION_CALLOUT ExpDesktopObjectOpen = NULL;
PKWIN32_SESSION_CALLOUT ExpDesktopObjectOkToClose = NULL;
PKWIN32_SESSION_CALLOUT ExpDesktopObjectClose = NULL;
PKWIN32_SESSION_CALLOUT ExpDesktopObjectDelete = NULL;

PKWIN32_SESSION_CALLOUT ExpWindowStationObjectOpen = NULL;
PKWIN32_SESSION_CALLOUT ExpWindowStationObjectOkToClose = NULL;
PKWIN32_SESSION_CALLOUT ExpWindowStationObjectClose = NULL;
PKWIN32_SESSION_CALLOUT ExpWindowStationObjectDelete = NULL;
PKWIN32_SESSION_CALLOUT ExpWindowStationObjectParse = NULL;

BOOLEAN ExpWin32RetireSwitch = FALSE;

GENERIC_MAPPING ExpWindowStationMapping =
{
    STANDARD_RIGHTS_READ,
    STANDARD_RIGHTS_WRITE,
    STANDARD_RIGHTS_EXECUTE,
    STANDARD_RIGHTS_REQUIRED | GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE
};

GENERIC_MAPPING ExpDesktopMapping =
{
    STANDARD_RIGHTS_READ,
    STANDARD_RIGHTS_WRITE,
    STANDARD_RIGHTS_EXECUTE,
    STANDARD_RIGHTS_REQUIRED | GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE
};

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Every method goes out to the window manager through here, in the session the
 * object belongs to, because the window manager keeps its state per session.
 */
NTSTATUS
NTAPI
ExpWin32SessionCallout(
    _In_ PVOID Object,
    _In_opt_ PKWIN32_SESSION_CALLOUT Callout,
    _In_ PVOID Parameters)
{
    KAPC_STATE ApcState;
    PVOID Session;
    ULONG SessionId;
    NTSTATUS Status;

    if (Callout == NULL)
    {
        return STATUS_SUCCESS;
    }

    /* The window manager puts the session of a window station or desktop first in its body */
    SessionId = *(PULONG)Object;
    if (MmGetSessionIdEx(PsGetCurrentProcess()) == SessionId)
    {
        return Callout(Parameters);
    }

    Session = MmGetSessionById(SessionId);
    if (Session == NULL)
    {
        return STATUS_SUCCESS;
    }
    Status = MmAttachSession(Session, &ApcState);
    if (NT_SUCCESS(Status))
    {
        Status = Callout(Parameters);
        MmDetachSession(Session, &ApcState);
    }
    else
    {
        Status = STATUS_SUCCESS;
    }
    MmQuitNextSession(Session);
    return Status;
}

static
BOOLEAN
NTAPI
ExpWin32ObRetireHook(
    _In_ PVOID Object)
{
    return ExQueueWin32Retirement(Object);
}

static
VOID
NTAPI
ExpWin32RetireDeleteBody(
    _In_ PVOID Body,
    _In_ BOOLEAN Draining)
{
    POBJECT_TYPE ObjectType = ObpGetObjectTypeFromHeader(OBJECT_TO_OBJECT_HEADER(Body));
    WIN32_DELETEMETHOD_PARAMETERS Parameters;

    UNREFERENCED_PARAMETER(Draining);
    ASSERT(ObjectType == ExDesktopObjectType || ObjectType == ExWindowStationObjectType);
    ASSERT(ExQueryWin32RetireState(Body) == ExWin32RetireClaimed);
    Parameters.Object = Body;
    ExpWin32SessionCallout(Body,
                           ObjectType == ExDesktopObjectType ? ExpDesktopObjectDelete : ExpWindowStationObjectDelete,
                           &Parameters);
}

static
VOID
NTAPI
ExpWin32RetireFreeBody(
    _In_ PVOID Body,
    _In_ BOOLEAN Draining)
{
    UNREFERENCED_PARAMETER(Draining);
    ObpFreeRetiredObject(Body);
}

static
VOID
ExpEnableWin32Retirement(VOID)
{
    static const EX_WIN32_RETIRE_CALLBACKS Callbacks = { ExpWin32RetireDeleteBody, ExpWin32RetireFreeBody };

    PAGED_CODE();
    ExRegisterWin32RetireCallbacks(&Callbacks);
    ObpSetRetireHook(ExDesktopObjectType, ExpWin32ObRetireHook);
    ObpSetRetireHook(ExWindowStationObjectType, ExpWin32ObRetireHook);
    ExActivateWin32Retirement();
}

#if DBG
VOID
NTAPI
ExpDbgEnableWin32Retirement(VOID)
{
    static volatile LONG Enabled;

    PAGED_CODE();
    if (InterlockedCompareExchange(&Enabled, 1, 0) != 0)
        return;
    if (ExIsWin32RetirementEnabled())
    {
        DPRINT1("Window manager retirement is already enabled at boot; the test enable is ignored\n");
        return;
    }
    DPRINT1("Window manager retirement enabled for this boot by a test\n");
    ExpEnableWin32Retirement();
}
#endif

static
NTSTATUS
ExpCheckWin32OpenRecipient(
    _In_ PVOID Object,
    _In_ OB_OPEN_REASON OpenReason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process)
{
    PEPROCESS Recipient = Process != NULL ? Process : PsInitialSystemProcess;
    NTSTATUS Status;

    PAGED_CODE();
    if (OpenReason == ObInheritHandle)
        return STATUS_SUCCESS;
    Status = ExCheckWin32ObjectHolder(Object, Recipient);
#if DBG
    if (!NT_SUCCESS(Status) && Recipient == PsInitialSystemProcess)
    {
        DPRINT1("Refused a System handle to a session window manager object %p (reason %d, mode %d): 0x%lx\n",
                Object, (INT)OpenReason, (INT)AccessMode, Status);
    }
#else
    UNREFERENCED_PARAMETER(AccessMode);
#endif
    return Status;
}

#if DBG
static
HANDLE
ExpDbgOpenSessionEvent(
    _In_ PCWSTR Prefix,
    _In_ ULONG SessionId)
{
    WCHAR Buffer[96];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Event;

    if (!NT_SUCCESS(RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\BaseNamedObjects\\%ls-%lu", Prefix, SessionId)))
        return NULL;
    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenEvent(&Event, SYNCHRONIZE | EVENT_MODIFY_STATE, &Attributes)))
        return NULL;
    return Event;
}

static PKTHREAD ExpDbgParseProbeThread;
static volatile LONG ExpDbgParseProbeCallouts;

static
VOID
ExpDbgSignalSessionEvent(
    _In_ PCWSTR Prefix,
    _In_ ULONG SessionId)
{
    HANDLE Event = ExpDbgOpenSessionEvent(Prefix, SessionId);

    if (Event == NULL)
        return;
    ZwSetEvent(Event, NULL);
    ZwClose(Event);
}

static
BOOLEAN
ExpDbgTakeParseProbeTrigger(
    _In_ ULONG SessionId)
{
    LARGE_INTEGER Timeout = { .QuadPart = 0 };
    HANDLE Probe = ExpDbgOpenSessionEvent(L"LiberNTParseAttachProbe", SessionId);
    NTSTATUS Status;

    if (Probe == NULL)
        return FALSE;
    Status = ZwWaitForSingleObject(Probe, FALSE, &Timeout);
    ZwClose(Probe);
    return Status == STATUS_SUCCESS;
}

static
NTSTATUS
ExpDbgLookupProbeDesktop(
    _In_ PUNICODE_STRING Name,
    _In_ BOOLEAN Attached,
    _Out_ PVOID *Found,
    _Out_ PLONG Callouts)
{
    KAPC_STATE ApcState;
    NTSTATUS Status;

    *Found = NULL;
    *Callouts = ReadAcquire(&ExpDbgParseProbeCallouts);
    if (Attached)
        KeStackAttachProcess(&PsInitialSystemProcess->Pcb, &ApcState);
    Status = ObReferenceObjectByName(Name, OBJ_CASE_INSENSITIVE, NULL, 0, ExDesktopObjectType, KernelMode, NULL, Found);
    if (Attached)
        KeUnstackDetachProcess(&ApcState);
    *Callouts = ReadAcquire(&ExpDbgParseProbeCallouts) - *Callouts;
    DPRINT1("Session %lu: %s lookup of %wZ by process %p returned 0x%08lx, object %p, %ld window manager parse calls\n",
            PsGetCurrentProcessSessionId(), Attached ? "attached" : "unattached owner", Name, PsGetCurrentProcessId(), Status,
            *Found, *Callouts);
    if (!NT_SUCCESS(Status))
        *Found = NULL;
    return Status;
}

static
VOID
ExpDbgProbeAttachedParse(
    _In_ PVOID Station,
    _In_ PUNICODE_STRING RemainingName)
{
    ULONG SessionId = PsGetCurrentProcessSessionId();
    POBJECT_NAME_INFORMATION StationName;
    UNICODE_STRING Name;
    PVOID Found, Owned;
    LONG Callouts, OwnerCallouts;
    BOOLEAN Denied = FALSE, Admitted = FALSE;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!KeIsAttachedProcess());
    if (ReadPointerAcquire((PVOID *)&ExpDbgParseProbeThread) != NULL || !ExIsWin32ObjectParticipating(Station))
        return;
    if (InterlockedCompareExchangePointer((PVOID *)&ExpDbgParseProbeThread, KeGetCurrentThread(), NULL) != NULL)
        return;
    if (!ExpDbgTakeParseProbeTrigger(SessionId))
    {
        InterlockedExchangePointer((PVOID *)&ExpDbgParseProbeThread, NULL);
        return;
    }
    Length = sizeof(OBJECT_NAME_INFORMATION) + 512 + RemainingName->Length + sizeof(WCHAR);
    StationName = ExAllocatePoolWithTag(PagedPool, Length, 'pDxE');
    Status = StationName == NULL ? STATUS_INSUFFICIENT_RESOURCES :
             ObQueryNameString(Station, StationName, Length - RemainingName->Length - sizeof(WCHAR), &Length);
    if (NT_SUCCESS(Status) && StationName->Name.Length != 0)
    {
        Name.Buffer = StationName->Name.Buffer;
        Name.Length = StationName->Name.Length;
        Name.MaximumLength = Name.Length + RemainingName->Length + sizeof(WCHAR);
        if (RemainingName->Length == 0 || RemainingName->Buffer[0] != OBJ_NAME_PATH_SEPARATOR)
            RtlAppendUnicodeToString(&Name, L"\\");
        RtlAppendUnicodeStringToString(&Name, RemainingName);
        Status = ExpDbgLookupProbeDesktop(&Name, TRUE, &Found, &Callouts);
        Denied = (Status == STATUS_ACCESS_DENIED && Found == NULL && Callouts == 0);
        if (Found != NULL)
            ObDereferenceObject(Found);
        Status = ExpDbgLookupProbeDesktop(&Name, FALSE, &Owned, &OwnerCallouts);
        Admitted = (NT_SUCCESS(Status) && Owned != NULL && OwnerCallouts == 1);
        if (Owned != NULL)
            ObDereferenceObject(Owned);
    }
    else
    {
        DPRINT1("Session %lu: the station of the attached lookup has no name (0x%08lx)\n", SessionId, Status);
    }
    if (StationName != NULL)
        ExFreePoolWithTag(StationName, 'pDxE');
    InterlockedExchangePointer((PVOID *)&ExpDbgParseProbeThread, NULL);
    ExpDbgSignalSessionEvent(Denied ? L"LiberNTParseAttachDenied" : L"LiberNTParseAttachLeaked", SessionId);
    ExpDbgSignalSessionEvent(Admitted ? L"LiberNTParseOwnerAdmitted" : L"LiberNTParseOwnerRefused", SessionId);
}

typedef struct _EXP_DBG_STAGED_PROBE
{
    WORK_QUEUE_ITEM Item;
    PEPROCESS Process;
    ULONG SessionId;
    KEVENT Done;
} EXP_DBG_STAGED_PROBE, *PEXP_DBG_STAGED_PROBE;

static
VOID
NTAPI
ExpDbgProbeStagedTable(
    _In_ PVOID Context)
{
    PEXP_DBG_STAGED_PROBE Probe = Context;
    PHANDLE_TABLE Table = ObReferenceProcessHandleTable(Probe->Process);
    HANDLE Signal;

    if (Table != NULL)
        ObDereferenceProcessHandleTable(Probe->Process);
    Signal = ExpDbgOpenSessionEvent(Table != NULL ? L"LiberNTInheritStagedExposed" : L"LiberNTInheritStagedRefused",
                                    Probe->SessionId);
    if (Signal != NULL)
    {
        ZwSetEvent(Signal, NULL);
        ZwClose(Signal);
    }
    KeSetEvent(&Probe->Done, IO_NO_INCREMENT, FALSE);
}

/* Holds the first staged creation in a session between its publication and its commit, once, and may fail it there */
NTSTATUS
NTAPI
ExpDbgPauseWin32Commit(
    _In_ PEPROCESS Process)
{
    LARGE_INTEGER Zero = { { 0 } }, Timeout;
    HANDLE Arrived, Release, Fail;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG SessionId = PsGetCurrentProcessSessionId();
    EXP_DBG_STAGED_PROBE Probe;

    PAGED_CODE();
    if (!ExIsWin32ProcessStaged(Process))
        return STATUS_SUCCESS;
    Arrived = ExpDbgOpenSessionEvent(L"LiberNTInheritCommitArrived", SessionId);
    if (Arrived == NULL)
        return STATUS_SUCCESS;
    Release = ExpDbgOpenSessionEvent(L"LiberNTInheritCommitRelease", SessionId);
    if (Release != NULL && ZwWaitForSingleObject(Arrived, FALSE, &Zero) == STATUS_TIMEOUT)
    {
        Probe.Process = Process;
        Probe.SessionId = SessionId;
        KeInitializeEvent(&Probe.Done, NotificationEvent, FALSE);
        ExInitializeWorkItem(&Probe.Item, ExpDbgProbeStagedTable, &Probe);
        ExQueueWorkItem(&Probe.Item, DelayedWorkQueue);
        KeWaitForSingleObject(&Probe.Done, Executive, KernelMode, FALSE, NULL);
        ZwSetEvent(Arrived, NULL);
        Timeout.QuadPart = -600000000LL;
        ZwWaitForSingleObject(Release, FALSE, &Timeout);
        Fail = ExpDbgOpenSessionEvent(L"LiberNTInheritCommitFail", SessionId);
        if (Fail != NULL)
        {
            if (ZwWaitForSingleObject(Fail, FALSE, &Zero) == STATUS_SUCCESS)
                Status = STATUS_UNSUCCESSFUL;
            ZwClose(Fail);
        }
    }
    if (Release != NULL)
        ZwClose(Release);
    ZwClose(Arrived);
    return Status;
}
#endif

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
ExpWindowStationOpen(
    _In_ OB_OPEN_REASON OpenReason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _Inout_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount)
{
    WIN32_OPENMETHOD_PARAMETERS Parameters;
    NTSTATUS Status;

    Status = ExpCheckWin32OpenRecipient(Object, OpenReason, AccessMode, Process);
    if (!NT_SUCCESS(Status))
        return Status;

    Parameters.OpenReason = OpenReason;
    Parameters.AccessMode = AccessMode;
    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.GrantedAccess = GrantedAccess;
    Parameters.HandleCount = HandleCount;

    return ExpWin32SessionCallout(Object, ExpWindowStationObjectOpen, &Parameters);
}

BOOLEAN
NTAPI
ExpWindowStationOkToClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    WIN32_OKAYTOCLOSEMETHOD_PARAMETERS Parameters;

    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.Handle = Handle;
    Parameters.PreviousMode = PreviousMode;

    return NT_SUCCESS(ExpWin32SessionCallout(
                          Object, ExpWindowStationObjectOkToClose,
                          &Parameters));
}

VOID
NTAPI
ExpWindowStationClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    WIN32_CLOSEMETHOD_PARAMETERS Parameters;

    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.ProcessHandleCount = ProcessHandleCount;
    Parameters.SystemHandleCount = SystemHandleCount;

    ExpWin32SessionCallout(Object, ExpWindowStationObjectClose, &Parameters);
}

VOID
NTAPI
ExpWinStaObjectDelete(
    _In_ PVOID Object)
{
    WIN32_DELETEMETHOD_PARAMETERS Parameters;

    Parameters.Object = Object;

    if (ExQueryWin32RetireState(Object) == ExWin32RetireBodyOnly)
    {
        ExRetireWin32BodyOnly(Object);
        return;
    }
    ExpWin32SessionCallout(Object, ExpWindowStationObjectDelete, &Parameters);
    ExUnbindWin32Record(Object);
}

NTSTATUS
NTAPI
ExpWinStaObjectParse(
    _In_ PVOID ParseObject,
    _In_ PVOID ObjectType,
    _Inout_ PACCESS_STATE AccessState,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ ULONG Attributes,
    _Inout_ PUNICODE_STRING CompleteName,
    _Inout_ PUNICODE_STRING RemainingName,
    _Inout_opt_ PVOID Context,
    _In_opt_ PSECURITY_QUALITY_OF_SERVICE SecurityQos,
    _Out_ PVOID *Object)
{
    WIN32_PARSEMETHOD_PARAMETERS Parameters;
    PEPROCESS Caller = PsGetThreadProcess(PsGetCurrentThread());
    PEX_WIN32_REGISTRY Held;
    NTSTATUS Status;

    Parameters.ParseObject = ParseObject;
    Parameters.ObjectType = ObjectType;
    Parameters.AccessState = AccessState;
    Parameters.AccessMode = AccessMode;
    Parameters.Attributes = Attributes;
    Parameters.CompleteName = CompleteName;
    Parameters.RemainingName = RemainingName;
    Parameters.Context = Context;
    Parameters.SecurityQos = SecurityQos;
    Parameters.Object = Object;

    *Object = NULL;

    if (ExpWindowStationObjectParse == NULL)
    {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

#if DBG
    if (!KeIsAttachedProcess())
        ExpDbgProbeAttachedParse(ParseObject, RemainingName);
#endif
    if (ExIsWin32ObjectParticipating(ParseObject) &&
        (KeIsAttachedProcess() || PsGetCurrentProcess() != Caller))
    {
        return STATUS_ACCESS_DENIED;
    }
    Status = ExCheckWin32ObjectHolder(ParseObject, Caller);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ExAcquireWin32ObjectRundown(ParseObject, &Held);
    if (!NT_SUCCESS(Status))
        return Status;
    ObReferenceObject(ParseObject);
#if DBG
    if (ReadPointerAcquire((PVOID *)&ExpDbgParseProbeThread) == KeGetCurrentThread())
        InterlockedIncrement(&ExpDbgParseProbeCallouts);
#endif
    Status = ExpWin32SessionCallout(ParseObject, ExpWindowStationObjectParse, &Parameters);
    ObDereferenceObject(ParseObject);
    ExReleaseWin32ObjectRundown(Held);
    return Status;
}

NTSTATUS
NTAPI
ExpDesktopOpen(
    _In_ OB_OPEN_REASON OpenReason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _Inout_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount)
{
    WIN32_OPENMETHOD_PARAMETERS Parameters;
    NTSTATUS Status;

    Status = ExpCheckWin32OpenRecipient(Object, OpenReason, AccessMode, Process);
    if (!NT_SUCCESS(Status))
        return Status;

    Parameters.OpenReason = OpenReason;
    Parameters.AccessMode = AccessMode;
    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.GrantedAccess = GrantedAccess;
    Parameters.HandleCount = HandleCount;

    return ExpWin32SessionCallout(Object, ExpDesktopObjectOpen, &Parameters);
}

BOOLEAN
NTAPI
ExpDesktopOkToClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    WIN32_OKAYTOCLOSEMETHOD_PARAMETERS Parameters;

    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.Handle = Handle;
    Parameters.PreviousMode = PreviousMode;

    return NT_SUCCESS(ExpWin32SessionCallout(Object, ExpDesktopObjectOkToClose,
                                             &Parameters));
}

VOID
NTAPI
ExpDesktopClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    WIN32_CLOSEMETHOD_PARAMETERS Parameters;

    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.ProcessHandleCount = ProcessHandleCount;
    Parameters.SystemHandleCount = SystemHandleCount;

    ExpWin32SessionCallout(Object, ExpDesktopObjectClose, &Parameters);
}

/* The last handle charge went away in a rollback, which has no handle of its own to close */
VOID
NTAPI
ExpDesktopLastHandleCharge(
    _In_ PVOID Object)
{
    WIN32_CLOSEMETHOD_PARAMETERS Parameters;

    PAGED_CODE();

    Parameters.Process = NULL;
    Parameters.Object = Object;
    Parameters.ProcessHandleCount = 0;
    Parameters.SystemHandleCount = 1;

    ExpWin32SessionCallout(Object, ExpDesktopObjectClose, &Parameters);
}

VOID
NTAPI
ExpDesktopDelete(
    _In_ PVOID Object)
{
    WIN32_DELETEMETHOD_PARAMETERS Parameters;

    Parameters.Object = Object;

    if (ExQueryWin32RetireState(Object) == ExWin32RetireBodyOnly)
    {
        ExRetireWin32BodyOnly(Object);
        return;
    }
    ExpWin32SessionCallout(Object, ExpDesktopObjectDelete, &Parameters);
    ExUnbindWin32Record(Object);
}

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpWin32kInit(VOID)
{
    OBJECT_TYPE_INITIALIZER Initializer;
    UNICODE_STRING Name;

    RtlZeroMemory(&Initializer, sizeof(Initializer));

    Initializer.Length = sizeof(Initializer);
    Initializer.InvalidAttributes = OBJ_OPENLINK | OBJ_EXCLUSIVE | OBJ_PERMANENT;
    Initializer.ValidAccessMask = STANDARD_RIGHTS_REQUIRED |
                                  GENERIC_READ | GENERIC_WRITE |
                                  GENERIC_EXECUTE;
    Initializer.GenericMapping = ExpWindowStationMapping;
    Initializer.PoolType = NonPagedPoolNx;
    Initializer.MaintainHandleCount = TRUE;
    Initializer.SecurityRequired = TRUE;
    Initializer.OpenProcedure = ExpWindowStationOpen;
    Initializer.OkayToCloseProcedure = ExpWindowStationOkToClose;
    Initializer.CloseProcedure = ExpWindowStationClose;
    Initializer.DeleteProcedure = ExpWinStaObjectDelete;
    Initializer.ParseProcedure = ExpWinStaObjectParse;

    RtlInitUnicodeString(&Name, L"WindowStation");

    if (!NT_SUCCESS(ObCreateObjectType(&Name,
                                       &Initializer,
                                       NULL,
                                       &ExWindowStationObjectType)))
    {
        return FALSE;
    }

    RtlZeroMemory(&Initializer, sizeof(Initializer));

    Initializer.Length = sizeof(Initializer);
    Initializer.InvalidAttributes = OBJ_OPENLINK | OBJ_EXCLUSIVE | OBJ_PERMANENT;
    Initializer.ValidAccessMask = STANDARD_RIGHTS_REQUIRED |
                                  GENERIC_READ | GENERIC_WRITE |
                                  GENERIC_EXECUTE;
    Initializer.GenericMapping = ExpDesktopMapping;
    Initializer.PoolType = NonPagedPoolNx;
    Initializer.MaintainHandleCount = TRUE;
    Initializer.SecurityRequired = TRUE;
    Initializer.SupportsObjectCallbacks = TRUE;
    Initializer.OpenProcedure = ExpDesktopOpen;
    Initializer.OkayToCloseProcedure = ExpDesktopOkToClose;
    Initializer.CloseProcedure = ExpDesktopClose;
    Initializer.DeleteProcedure = ExpDesktopDelete;

    RtlInitUnicodeString(&Name, L"Desktop");

    if (!NT_SUCCESS(ObCreateObjectType(&Name,
                                       &Initializer,
                                       NULL,
                                       &ExDesktopObjectType)))
    {
        return FALSE;
    }

    if (ExpWin32RetireSwitch)
        ExpEnableWin32Retirement();
    return TRUE;
}

/* EOF */
