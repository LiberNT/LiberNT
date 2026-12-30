/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The security reference monitor and its logon sessions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <srmp.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

/* A session tells whoever asked once it ends */
#define SEP_LOGON_SESSION_NOTIFY_TERMINATION 0x00000001

#define SEP_LOGON_SESSION_FULL    0x00000002
#define SEP_LOGON_SESSION_LIMITED 0x00000004
#define SEP_LOGON_SESSION_LINKED  (SEP_LOGON_SESSION_FULL | SEP_LOGON_SESSION_LIMITED)

/* One routine that asked to be told */
typedef struct _SEP_TERMINATION_NOTIFY
{
    LIST_ENTRY Entry;
    PSE_LOGON_SESSION_TERMINATED_ROUTINE Routine;
    PSE_LOGON_SESSION_TERMINATED_ROUTINE_EX RoutineEx;
    PVOID Context;
} SEP_TERMINATION_NOTIFY, *PSEP_TERMINATION_NOTIFY;

typedef struct _SEP_LSA_NOTICE
{
    LIST_ENTRY Entry;
    LUID LogonId;
} SEP_LSA_NOTICE, *PSEP_LSA_NOTICE;

static PSEP_LOGON_SESSION_REFERENCES SepLogonSessions = NULL;
static KGUARDED_MUTEX SepLogonSessionLock;

static LIST_ENTRY SepTerminationNotifyList;
static KGUARDED_MUTEX SepTerminationNotifyLock;

static HANDLE SepRmCommandPort = NULL;
static HANDLE SepRmCommandMessagePort = NULL;
static HANDLE SepLsaInitEvent = NULL;

static LIST_ENTRY SepLsaNoticeList;
static KGUARDED_MUTEX SepLsaNoticeLock;
static KEVENT SepLsaNoticeEvent;
static HANDLE SepLsaCommandPort = NULL;

/* How long the authority may take over one notice, and how long a lost port waits before it is tried again */
#define SEP_LSA_NOTICE_TIMEOUT (-5LL * 1000 * 1000 * 10)
#define SEP_LSA_RETRY_DELAY (-1LL * 1000 * 1000 * 10)

/* PRIVATE FUNCTIONS **********************************************************/

/* The list is walked under its own lock, so the caller holds it */
static
PSEP_LOGON_SESSION_REFERENCES
SepFindLogonSession(
    _In_ PLUID LogonId)
{
    PSEP_LOGON_SESSION_REFERENCES Session;

    for (Session = SepLogonSessions;
         Session != NULL;
         Session = Session->Next)
    {
        if (RtlEqualLuid(&Session->LogonId, LogonId)) return Session;
    }

    return NULL;
}

/*
 * Starts a session off with one reference, the one the authority that created
 * it holds, so it lives until that authority says it is over.
 */
static
NTSTATUS
SepCreateLogonSession(
    _In_ PLUID LogonId)
{
    PSEP_LOGON_SESSION_REFERENCES Session;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    Session = ExAllocatePoolWithTag(NonPagedPool,
                                    sizeof(SEP_LOGON_SESSION_REFERENCES),
                                    TAG_SE);
    if (Session == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Session, sizeof(*Session));
    Session->LogonId = *LogonId;
    Session->ReferenceCount = 1;

    /* TODO: the tokens of a session are not threaded onto this list, because
     * the published token has nowhere to hold a link */
    /* TODO: AccountName, AuthorityName, the shared claims and SID values, RevocationBlock, ServerSilo and SiblingAuthId are not filled */
    InitializeListHead(&Session->TokenList);

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    if (SepFindLogonSession(LogonId) != NULL)
    {
        Status = STATUS_LOGON_SESSION_EXISTS;
    }
    else
    {
        Session->Next = SepLogonSessions;
        SepLogonSessions = Session;
    }

    KeReleaseGuardedMutex(&SepLogonSessionLock);

    if (!NT_SUCCESS(Status)) ExFreePoolWithTag(Session, TAG_SE);

    return Status;
}

/* Tells everyone who asked, outside the list's lock */
static
VOID
SepNotifyLogonSessionTerminated(
    _In_ PLUID LogonId)
{
    PSEP_TERMINATION_NOTIFY Notify;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    KeAcquireGuardedMutex(&SepTerminationNotifyLock);

    for (Entry = SepTerminationNotifyList.Flink;
         Entry != &SepTerminationNotifyList;
         Entry = Entry->Flink)
    {
        Notify = CONTAINING_RECORD(Entry, SEP_TERMINATION_NOTIFY, Entry);
        if (Notify->RoutineEx != NULL)
            (VOID)Notify->RoutineEx(LogonId, PsGetHostSilo(), Notify->Context);
        else
            (VOID)Notify->Routine(LogonId);
    }

    KeReleaseGuardedMutex(&SepTerminationNotifyLock);
}

static
VOID
SepUnlinkLogonSession(
    _In_ PSEP_LOGON_SESSION_REFERENCES Session)
{
    PSEP_LOGON_SESSION_REFERENCES *Link;

    ASSERT(Session->ReferenceCount == 0);

    for (Link = &SepLogonSessions; *Link != Session; Link = &(*Link)->Next)
        ASSERT(*Link != NULL);

    *Link = Session->Next;
}

static
VOID
SepFreeLogonSession(
    _In_ PSEP_LOGON_SESSION_REFERENCES Session)
{
    PAGED_CODE();
    ASSERT(Session->ReferenceCount == 0);

    if (Session->Flags & SEP_LOGON_SESSION_NOTIFY_TERMINATION)
        SepNotifyLogonSessionTerminated(&Session->LogonId);

    if (Session->pDeviceMap != NULL)
    {
        ObpCleanupLogonDeviceMap(Session->pDeviceMap);
        ObfDereferenceDeviceMap(Session->pDeviceMap);
    }

    if (Session->Token != NULL) ObDereferenceObject(Session->Token);

    if (Session->Flags & SEP_LOGON_SESSION_LIMITED)
        SepRmDereferenceLogonSession(&Session->BuddyLogonId);

    SepDeleteCachedHandlesTable(&Session->CachedHandlesTable);
    ExFreePoolWithTag(Session, TAG_SE);
}

static
NTSTATUS
SepDeleteLogonSession(
    _In_ PLUID LogonId)
{
    PSEP_LOGON_SESSION_REFERENCES Session;
    BOOLEAN Last;

    PAGED_CODE();

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    Session = SepFindLogonSession(LogonId);
    if (Session == NULL)
    {
        KeReleaseGuardedMutex(&SepLogonSessionLock);
        return STATUS_NOT_FOUND;
    }

    ASSERT(Session->ReferenceCount > 0);
    Last = --Session->ReferenceCount == 0;
    if (Last) SepUnlinkLogonSession(Session);

    KeReleaseGuardedMutex(&SepLogonSessionLock);

    if (Last) SepFreeLogonSession(Session);

    return STATUS_SUCCESS;
}

static
BOOLEAN
SepIsWellKnownLogonId(
    _In_ PLUID LogonId)
{
    LUID SystemLuid = SYSTEM_LUID;

    return (LogonId->HighPart == 0 && LogonId->LowPart <= SystemLuid.LowPart);
}

static
NTSTATUS
SepConnectToLsa(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SeLsaCommandPort");
    ALPC_PORT_ATTRIBUTES PortAttributes;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(SepLsaCommandPort == NULL);

    RtlZeroMemory(&PortAttributes, sizeof(PortAttributes));
    PortAttributes.MaxMessageLength = PORT_MAXIMUM_MESSAGE_LENGTH;
    PortAttributes.SecurityQos.Length = sizeof(SECURITY_QUALITY_OF_SERVICE);
    PortAttributes.SecurityQos.ImpersonationLevel = SecurityIdentification;
    PortAttributes.SecurityQos.ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    PortAttributes.SecurityQos.EffectiveOnly = TRUE;

    Timeout.QuadPart = SEP_LSA_NOTICE_TIMEOUT;
    Status = NtAlpcConnectPort(&SepLsaCommandPort,
                               &Name,
                               NULL,
                               &PortAttributes,
                               ALPC_SYNC_CONNECTION,
                               NULL,
                               NULL,
                               NULL,
                               NULL,
                               NULL,
                               &Timeout);
    if (Status == STATUS_TIMEOUT) Status = STATUS_IO_TIMEOUT;
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SE: could not reach the authority's command port (0x%08lx)\n", Status);
        SepLsaCommandPort = NULL;
        return Status;
    }

    ASSERT(SepLsaCommandPort != NULL);
    return STATUS_SUCCESS;
}

static
NTSTATUS
SepTellLsaSessionUnused(
    _In_ PLUID LogonId)
{
    LSAP_RM_API_MESSAGE Message;
    LSAP_RM_API_MESSAGE Reply;
    LARGE_INTEGER Timeout;
    SIZE_T Length;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(SepLsaCommandPort != NULL);
    ASSERT(!SepIsWellKnownLogonId(LogonId));

    RtlZeroMemory(&Message, sizeof(Message));
    Message.Header.u1.s1.TotalLength = (CSHORT)(sizeof(PORT_MESSAGE) + sizeof(ULONG) + sizeof(LUID));
    Message.Header.u1.s1.DataLength = Message.Header.u1.s1.TotalLength - (CSHORT)sizeof(PORT_MESSAGE);
    Message.ApiNumber = LsapLogonSessionDeletedApi;
    Message.u.LogonLuid = *LogonId;

    Length = sizeof(Reply);
    Timeout.QuadPart = SEP_LSA_NOTICE_TIMEOUT;
    Status = NtAlpcSendWaitReceivePort(SepLsaCommandPort,
                                       ALPC_MSGFLG_SYNC_REQUEST,
                                       &Message.Header,
                                       NULL,
                                       &Reply.Header,
                                       &Length,
                                       NULL,
                                       &Timeout);
    if (Status != STATUS_SUCCESS)
        DPRINT1("SE: the authority did not take an ended session (0x%08lx)\n", Status);

    return Status;
}

static
VOID
NTAPI
SepLsaNoticeThread(
    _In_ PVOID Context)
{
    PSEP_LSA_NOTICE Notice;
    LARGE_INTEGER Delay;
    PLIST_ENTRY Entry;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    UNREFERENCED_PARAMETER(Context);

    Delay.QuadPart = SEP_LSA_RETRY_DELAY;

    Status = ZwWaitForSingleObject(SepLsaInitEvent, FALSE, NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SE: the authority never announced itself (0x%08lx)\n", Status);
        PsTerminateSystemThread(Status);
    }

    for (;;)
    {
        if (SepLsaCommandPort == NULL && !NT_SUCCESS(SepConnectToLsa()))
        {
            KeDelayExecutionThread(KernelMode, FALSE, &Delay);
            continue;
        }

        KeAcquireGuardedMutex(&SepLsaNoticeLock);
        Entry = IsListEmpty(&SepLsaNoticeList) ? NULL : RemoveHeadList(&SepLsaNoticeList);
        KeReleaseGuardedMutex(&SepLsaNoticeLock);

        if (Entry == NULL)
        {
            KeWaitForSingleObject(&SepLsaNoticeEvent, Executive, KernelMode, FALSE, NULL);
            continue;
        }

        Notice = CONTAINING_RECORD(Entry, SEP_LSA_NOTICE, Entry);

        Status = SepTellLsaSessionUnused(&Notice->LogonId);
        if (Status == STATUS_SUCCESS)
        {
            ExFreePoolWithTag(Notice, TAG_SE);
            continue;
        }

        /* A request that timed out still in the queue was withdrawn, so it is sent again; a repeat finds no session */
        if (Status != STATUS_TIMEOUT)
        {
            ZwClose(SepLsaCommandPort);
            SepLsaCommandPort = NULL;
        }

        KeAcquireGuardedMutex(&SepLsaNoticeLock);
        InsertHeadList(&SepLsaNoticeList, &Notice->Entry);
        KeReleaseGuardedMutex(&SepLsaNoticeLock);

        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
}

static
VOID
SepQueueLsaNotice(
    _In_ PLUID LogonId)
{
    PSEP_LSA_NOTICE Notice;

    PAGED_CODE();
    ASSERT(!SepIsWellKnownLogonId(LogonId));

    Notice = ExAllocatePoolWithTag(PagedPool, sizeof(*Notice), TAG_SE);
    /* FIXME: without memory the authority is not told, and the session lasts until it ends it */
    if (Notice == NULL) return;

    Notice->LogonId = *LogonId;

    KeAcquireGuardedMutex(&SepLsaNoticeLock);
    InsertTailList(&SepLsaNoticeList, &Notice->Entry);
    KeReleaseGuardedMutex(&SepLsaNoticeLock);

    KeSetEvent(&SepLsaNoticeEvent, IO_NO_INCREMENT, FALSE);
}

/*
 * Serves the authority that decides who is logged on. It says when a session
 * begins and when it is over, and every command is answered.
 */
static
VOID
NTAPI
SepRmCommandServerThread(
    _In_ PVOID Context)
{
    SEP_RM_API_MESSAGE Message;
    SEP_RM_API_MESSAGE Reply;
    PPORT_MESSAGE Answer;
    SIZE_T Length;
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Context);

    for (;;)
    {
        Answer = NULL;
        Length = sizeof(Message);

        Status = NtAlpcSendWaitReceivePort(SepRmCommandPort,
                                           0,
                                           NULL,
                                           NULL,
                                           &Message.Header,
                                           &Length,
                                           NULL,
                                           NULL);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("SE: the command port stopped answering (0x%08lx)\n", Status);
            break;
        }

        switch (Message.Header.u2.s2.Type & 0xFF)
        {
            case LPC_CONNECTION_REQUEST:
                /* Only one authority speaks here, and only once */
                Status = NtAlpcAcceptConnectPort(&SepRmCommandMessagePort,
                                                 SepRmCommandPort,
                                                 0,
                                                 NULL,
                                                 NULL,
                                                 NULL,
                                                 &Message.Header,
                                                 NULL,
                                                 (SepRmCommandMessagePort == NULL));
                if (!NT_SUCCESS(Status))
                    DPRINT1("SE: refused a command port caller (0x%08lx)\n", Status);
                continue;

            case LPC_REQUEST:
                break;

            default:
                /* Anything else needs no answer */
                continue;
        }

        RtlZeroMemory(&Reply, sizeof(Reply));
        Reply.Header.u1.s1.TotalLength =
            (CSHORT)(sizeof(PORT_MESSAGE) + sizeof(ULONG) + sizeof(NTSTATUS));
        Reply.Header.u1.s1.DataLength =
            Reply.Header.u1.s1.TotalLength - (CSHORT)sizeof(PORT_MESSAGE);
        Reply.Header.MessageId = Message.Header.MessageId;
        Reply.Header.ClientId = Message.Header.ClientId;
        Reply.ApiNumber = Message.ApiNumber;

        switch (Message.ApiNumber)
        {
            case RmCreateLogonSession:
                Reply.u.ResultStatus =
                    SepCreateLogonSession(&Message.u.LogonLuid);
                break;

            case RmDeleteLogonSession:
                Reply.u.ResultStatus =
                    SepDeleteLogonSession(&Message.u.LogonLuid);
                break;

            case RmAuditSetCommand:
                /* TODO: what is to be audited is accepted and not acted on */
                Reply.u.ResultStatus = STATUS_SUCCESS;
                break;

            default:
                Reply.u.ResultStatus = STATUS_INVALID_PARAMETER;
                break;
        }

        Answer = &Reply.Header;
        Length = 0;

        ASSERT(Reply.Header.MessageId != 0);
        Status = NtAlpcSendWaitReceivePort(SepRmCommandPort,
                                           ALPC_MSGFLG_REPLY_MESSAGE,
                                           Answer,
                                           NULL,
                                           NULL,
                                           &Length,
                                           NULL,
                                           NULL);
        if (!NT_SUCCESS(Status))
            DPRINT1("SE: could not answer a command (0x%08lx)\n", Status);
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* PUBLIC FUNCTIONS ***********************************************************/

CODE_SEG("INIT")
BOOLEAN
NTAPI
SepRmInitializeSessions(VOID)
{
    PAGED_CODE();

    KeInitializeGuardedMutex(&SepLogonSessionLock);
    KeInitializeGuardedMutex(&SepTerminationNotifyLock);
    InitializeListHead(&SepTerminationNotifyList);

    KeInitializeGuardedMutex(&SepLsaNoticeLock);
    InitializeListHead(&SepLsaNoticeList);
    KeInitializeEvent(&SepLsaNoticeEvent, SynchronizationEvent, FALSE);

    /*
     * The system and the anonymous logon are there before anything could log
     * anyone on, because the tokens built during start-up belong to them.
     */
    if (!NT_SUCCESS(SepCreateLogonSession(&SeSystemAuthenticationId)))
        return FALSE;

    if (!NT_SUCCESS(SepCreateLogonSession(&SeAnonymousAuthenticationId)))
        return FALSE;

    return TRUE;
}

CODE_SEG("INIT")
BOOLEAN
NTAPI
SeRmInitPhase1(VOID)
{
    ALPC_PORT_ATTRIBUTES PortAttributes;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SeRmCommandPort");
    UNICODE_STRING EventName = RTL_CONSTANT_STRING(L"\\SeLsaInitEvent");
    HANDLE ThreadHandle;
    NTSTATUS Status;

    PAGED_CODE();

    /*
     * The authority announces itself with this event, so it has to be there
     * before the authority starts; the authority only opens it.
     */
    InitializeObjectAttributes(&ObjectAttributes,
                               &EventName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ZwCreateEvent(&SepLsaInitEvent,
                           EVENT_ALL_ACCESS,
                           &ObjectAttributes,
                           NotificationEvent,
                           FALSE);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SE: could not publish the authority event (0x%08lx)\n", Status);
        return FALSE;
    }

    /* The message carries a union sized to the largest a port allows, so the
     * structure itself is bigger than that and cannot be the limit */
    RtlZeroMemory(&PortAttributes, sizeof(PortAttributes));
    PortAttributes.MaxMessageLength = PORT_MAXIMUM_MESSAGE_LENGTH;

    /* The quality of service is read whether or not it is asked for, so it
     * has to say how long it is */
    PortAttributes.SecurityQos.Length = sizeof(SECURITY_QUALITY_OF_SERVICE);
    PortAttributes.SecurityQos.ImpersonationLevel = SecurityIdentification;
    PortAttributes.SecurityQos.ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    PortAttributes.SecurityQos.EffectiveOnly = TRUE;

    InitializeObjectAttributes(&ObjectAttributes, &Name, 0, NULL, NULL);

    Status = NtAlpcCreatePort(&SepRmCommandPort,
                              &ObjectAttributes,
                              &PortAttributes);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SE: could not open the command port (0x%08lx)\n", Status);
        return FALSE;
    }

    /*
     * Nothing waits for the authority to arrive: it starts later, and the
     * system has to come up whether or not it ever does.
     */
    /* TODO: no audit record is handed to the authority; the records are dropped */
    Status = PsCreateSystemThread(&ThreadHandle,
                                  THREAD_ALL_ACCESS,
                                  NULL,
                                  NULL,
                                  NULL,
                                  SepRmCommandServerThread,
                                  NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SE: could not serve the command port (0x%08lx)\n", Status);
        return FALSE;
    }

    ObCloseHandle(ThreadHandle, KernelMode);

    Status = PsCreateSystemThread(&ThreadHandle,
                                  THREAD_ALL_ACCESS,
                                  NULL,
                                  NULL,
                                  NULL,
                                  SepLsaNoticeThread,
                                  NULL);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SE: could not start telling the authority of ended sessions (0x%08lx)\n", Status);
        return FALSE;
    }

    ObCloseHandle(ThreadHandle, KernelMode);

    return TRUE;
}

NTSTATUS
SepRmReferenceLogonSession(
    _Inout_ PLUID LogonLuid)
{
    PSEP_LOGON_SESSION_REFERENCES Session;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    Session = SepFindLogonSession(LogonLuid);
    if (Session == NULL) Status = STATUS_NO_SUCH_LOGON_SESSION;
    else Session->ReferenceCount++;

    KeReleaseGuardedMutex(&SepLogonSessionLock);

    return Status;
}

NTSTATUS
SepRmDereferenceLogonSession(
    _Inout_ PLUID LogonLuid)
{
    PSEP_LOGON_SESSION_REFERENCES Session;
    BOOLEAN TellLsa;
    BOOLEAN Last;
    LUID Ended;

    PAGED_CODE();

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    Session = SepFindLogonSession(LogonLuid);
    if (Session == NULL)
    {
        KeReleaseGuardedMutex(&SepLogonSessionLock);
        return STATUS_NO_SUCH_LOGON_SESSION;
    }

    ASSERT(Session->ReferenceCount > 0);
    Session->ReferenceCount--;

    /* The one reference left is the authority's own: no token holds the session any more */
    TellLsa = Session->ReferenceCount == 1 && !SepIsWellKnownLogonId(&Session->LogonId);
    Ended = Session->LogonId;
    Last = Session->ReferenceCount == 0;
    if (Last) SepUnlinkLogonSession(Session);

    KeReleaseGuardedMutex(&SepLogonSessionLock);

    if (TellLsa) SepQueueLsaNotice(&Ended);
    if (Last) SepFreeLogonSession(Session);

    return STATUS_SUCCESS;
}

static
BOOLEAN
SepLogonSessionTakesPartner(
    _In_opt_ PSEP_LOGON_SESSION_REFERENCES Session)
{
    return Session != NULL &&
           Session->Token == NULL &&
           !(Session->Flags & SEP_LOGON_SESSION_LINKED) &&
           !SepIsWellKnownLogonId(&Session->LogonId);
}

BOOLEAN
SepRmTokenTakesPartner(
    _In_ PTOKEN Token)
{
    BOOLEAN Takes;

    PAGED_CODE();

    KeAcquireGuardedMutex(&SepLogonSessionLock);
    Takes = SepLogonSessionTakesPartner(Token->LogonSession);
    KeReleaseGuardedMutex(&SepLogonSessionLock);

    return Takes;
}

NTSTATUS
SepRmLinkLogonSessions(
    _In_ PTOKEN Full,
    _In_ PTOKEN FullCopy,
    _In_ PTOKEN Limited,
    _In_ PTOKEN LimitedCopy)
{
    PSEP_LOGON_SESSION_REFERENCES FullSession = Full->LogonSession;
    PSEP_LOGON_SESSION_REFERENCES LimitedSession = Limited->LogonSession;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    PAGED_CODE();
    ASSERT(FullCopy->LogonSession == NULL);
    ASSERT(LimitedCopy->LogonSession == NULL);
    ASSERT(FullCopy->TokenFlags & TOKEN_SESSION_NOT_REFERENCED);
    ASSERT(LimitedCopy->TokenFlags & TOKEN_SESSION_NOT_REFERENCED);

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    if (FullSession != LimitedSession &&
        SepLogonSessionTakesPartner(FullSession) &&
        SepLogonSessionTakesPartner(LimitedSession))
    {
        ASSERT(FullSession->ReferenceCount > 0);
        ASSERT(LimitedSession->ReferenceCount > 0);

        FullSession->BuddyLogonId = LimitedSession->LogonId;
        FullSession->Token = FullCopy;
        FullSession->Flags |= SEP_LOGON_SESSION_FULL;
        FullSession->ReferenceCount++;

        LimitedSession->BuddyLogonId = FullSession->LogonId;
        LimitedSession->Token = LimitedCopy;
        LimitedSession->Flags |= SEP_LOGON_SESSION_LIMITED;
        Status = STATUS_SUCCESS;
    }

    KeReleaseGuardedMutex(&SepLogonSessionLock);

    return Status;
}

VOID
SepRmReferenceLinkedTokens(
    _In_ PTOKEN Token,
    _Outptr_result_maybenull_ PTOKEN *Own,
    _Outptr_result_maybenull_ PTOKEN *Partner)
{
    PSEP_LOGON_SESSION_REFERENCES Session = Token->LogonSession;

    PAGED_CODE();

    *Own = NULL;
    *Partner = NULL;

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    if (Session != NULL && (Session->Flags & SEP_LOGON_SESSION_LINKED))
    {
        ASSERT(Session->Token != NULL);
        *Own = Session->Token;
        ObReferenceObject(*Own);

        Session = SepFindLogonSession(&Session->BuddyLogonId);
        ASSERT(Session != NULL || (Token->LogonSession->Flags & SEP_LOGON_SESSION_FULL));
        if (Session != NULL)
        {
            ASSERT(Session->Token != NULL);
            ASSERT(RtlEqualLuid(&Session->BuddyLogonId, &Token->LogonSession->LogonId));
            *Partner = Session->Token;
            ObReferenceObject(*Partner);
        }
    }

    KeReleaseGuardedMutex(&SepLogonSessionLock);
}

TOKEN_ELEVATION_TYPE
SepRmTokenElevationType(
    _In_ PTOKEN Token)
{
    PSEP_LOGON_SESSION_REFERENCES Session = Token->LogonSession;
    ULONG Flags = Session != NULL ? ReadULongAcquire(&Session->Flags) : 0;

    ASSERT((Flags & SEP_LOGON_SESSION_LINKED) != SEP_LOGON_SESSION_LINKED);

    if (Flags & SEP_LOGON_SESSION_FULL) return TokenElevationTypeFull;
    if (Flags & SEP_LOGON_SESSION_LIMITED) return TokenElevationTypeLimited;
    return TokenElevationTypeDefault;
}

NTSTATUS
NTAPI
SepRmInsertLogonSessionIntoToken(
    _Inout_ PTOKEN Token)
{
    PSEP_LOGON_SESSION_REFERENCES Session;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    Session = SepFindLogonSession(&Token->AuthenticationId);
    if (Session == NULL)
    {
        Status = STATUS_NO_SUCH_LOGON_SESSION;
    }
    else
    {
        Session->ReferenceCount++;
        Token->LogonSession = Session;
    }

    KeReleaseGuardedMutex(&SepLogonSessionLock);

    return Status;
}

NTSTATUS
NTAPI
SepRmRemoveLogonSessionFromToken(
    _Inout_ PTOKEN Token)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (Token->LogonSession == NULL) return STATUS_NO_SUCH_LOGON_SESSION;

    /* The token lets go of the session before it forgets which one it was */
    Status = SepRmDereferenceLogonSession(&Token->LogonSession->LogonId);

    Token->LogonSession = NULL;

    return Status;
}

NTSTATUS
NTAPI
SeMarkLogonSessionForTerminationNotification(
    _In_ PLUID LogonId)
{
    PSEP_LOGON_SESSION_REFERENCES Session;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    Session = SepFindLogonSession(LogonId);
    if (Session == NULL)
        Status = STATUS_NOT_FOUND;
    else
        InterlockedOr((PLONG)&Session->Flags, SEP_LOGON_SESSION_NOTIFY_TERMINATION);

    KeReleaseGuardedMutex(&SepLogonSessionLock);

    return Status;
}

NTSTATUS
NTAPI
SeRegisterLogonSessionTerminatedRoutine(
    _In_ PSE_LOGON_SESSION_TERMINATED_ROUTINE CallbackRoutine)
{
    PSEP_TERMINATION_NOTIFY Notify;

    PAGED_CODE();

    if (CallbackRoutine == NULL) return STATUS_INVALID_PARAMETER;

    Notify = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Notify), TAG_SE);
    if (Notify == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Notify->Routine = CallbackRoutine;
    Notify->RoutineEx = NULL;
    Notify->Context = NULL;

    KeAcquireGuardedMutex(&SepTerminationNotifyLock);
    InsertTailList(&SepTerminationNotifyList, &Notify->Entry);
    KeReleaseGuardedMutex(&SepTerminationNotifyLock);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
SeUnregisterLogonSessionTerminatedRoutine(
    _In_ PSE_LOGON_SESSION_TERMINATED_ROUTINE CallbackRoutine)
{
    PSEP_TERMINATION_NOTIFY Found = NULL;
    PSEP_TERMINATION_NOTIFY Notify;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    if (CallbackRoutine == NULL) return STATUS_INVALID_PARAMETER;

    KeAcquireGuardedMutex(&SepTerminationNotifyLock);

    for (Entry = SepTerminationNotifyList.Flink;
         Entry != &SepTerminationNotifyList;
         Entry = Entry->Flink)
    {
        Notify = CONTAINING_RECORD(Entry, SEP_TERMINATION_NOTIFY, Entry);

        if (Notify->RoutineEx != NULL || Notify->Routine != CallbackRoutine) continue;

        RemoveEntryList(&Notify->Entry);
        Found = Notify;
        break;
    }

    KeReleaseGuardedMutex(&SepTerminationNotifyLock);

    /* The documentation gives a missing entry this status, not NOT_FOUND */
    if (Found == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    ExFreePoolWithTag(Found, TAG_SE);

    return STATUS_SUCCESS;
}

/*
 * A session may be given a map of its own, so the drive letters one logon
 * sees are not the ones another does.
 */
NTSTATUS
NTAPI
SeGetLogonIdDeviceMap(
    _In_ PLUID LogonId,
    _Out_ PDEVICE_MAP *DeviceMap)
{
    PSEP_LOGON_SESSION_REFERENCES Session;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    *DeviceMap = NULL;

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    Session = SepFindLogonSession(LogonId);
    if (Session == NULL)
    {
        Status = STATUS_NO_SUCH_LOGON_SESSION;
    }
    else if (Session->pDeviceMap == NULL)
    {
        /* TODO: a session is not given a map of its own on demand */
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    }
    else
    {
        *DeviceMap = Session->pDeviceMap;
    }

    KeReleaseGuardedMutex(&SepLogonSessionLock);

    return Status;
}

static
PSID
SepCopySidToPool(
    _In_ PSID Sid)
{
    ULONG Length = RtlLengthSid(Sid);
    PSID Copy = ExAllocatePoolWithTag(PagedPool, Length, TAG_SE);

    if (Copy != NULL) RtlCopyMemory(Copy, Sid, Length);
    return Copy;
}

/* The map of the token's logon session, made for it the first time it is needed */
NTSTATUS
NTAPI
SeGetTokenDeviceMap(
    _In_ PACCESS_TOKEN Token,
    _Out_ PDEVICE_MAP *DeviceMap)
{
    PTOKEN Subject = (PTOKEN)Token;
    PSEP_LOGON_SESSION_REFERENCES Session;
    PDEVICE_MAP Fresh = NULL;
    PSID User, Group;
    LUID LogonId;
    NTSTATUS Status;

    PAGED_CODE();

    *DeviceMap = NULL;
    LogonId = Subject->AuthenticationId;

    Status = SeGetLogonIdDeviceMap(&LogonId, DeviceMap);
    if (Status != STATUS_OBJECT_NAME_NOT_FOUND) return Status;

    SepAcquireTokenLockShared(Subject);
    User = SepCopySidToPool(Subject->UserAndGroups[0].Sid);
    Group = SepCopySidToPool(Subject->PrimaryGroup);
    SepReleaseTokenLock(Subject);

    if (User == NULL || Group == NULL)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    else
        Status = ObpCreateLogonDeviceMap(&LogonId, User, Group, &Fresh);

    if (User != NULL) ExFreePoolWithTag(User, TAG_SE);
    if (Group != NULL) ExFreePoolWithTag(Group, TAG_SE);
    if (!NT_SUCCESS(Status)) return Status;

    ASSERT(Fresh != NULL);

    KeAcquireGuardedMutex(&SepLogonSessionLock);

    Session = SepFindLogonSession(&LogonId);
    if (Session == NULL)
    {
        Status = STATUS_NO_SUCH_LOGON_SESSION;
    }
    else if (Session->pDeviceMap == NULL)
    {
        Session->pDeviceMap = Fresh;
        Fresh = NULL;
        *DeviceMap = Session->pDeviceMap;
    }
    else
    {
        *DeviceMap = Session->pDeviceMap;
    }

    KeReleaseGuardedMutex(&SepLogonSessionLock);

    if (Fresh != NULL) ObfDereferenceDeviceMap(Fresh);
    return Status;
}

/* Reads one value the security manager keeps in the registry */
NTSTATUS
NTAPI
SepRegQueryHelper(
    _In_ PCWSTR KeyName,
    _In_ PCWSTR ValueName,
    _In_ ULONG ValueType,
    _In_ ULONG DataLength,
    _Out_ PVOID ValueData)
{
    PKEY_VALUE_PARTIAL_INFORMATION Information;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;
    HANDLE KeyHandle;
    NTSTATUS Status;
    ULONG Length;
    ULONG Size;

    PAGED_CODE();

    RtlInitUnicodeString(&Name, KeyName);
    InitializeObjectAttributes(&ObjectAttributes,
                               &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ZwOpenKey(&KeyHandle, KEY_QUERY_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;

    Size = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + DataLength;

    Information = ExAllocatePoolWithTag(PagedPool, Size, TAG_SE);
    if (Information == NULL)
    {
        ZwClose(KeyHandle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlInitUnicodeString(&Name, ValueName);

    Status = ZwQueryValueKey(KeyHandle,
                             &Name,
                             KeyValuePartialInformation,
                             Information,
                             Size,
                             &Length);
    if (NT_SUCCESS(Status))
    {
        /* Only the kind and the size that were asked for will do */
        if (Information->Type != ValueType ||
            Information->DataLength != DataLength)
        {
            Status = STATUS_OBJECT_TYPE_MISMATCH;
        }
        else
        {
            RtlCopyMemory(ValueData, Information->Data, DataLength);
        }
    }

    ExFreePoolWithTag(Information, TAG_SE);
    ZwClose(KeyHandle);

    return Status;
}

/* EOF */

NTSTATUS
NTAPI
SeMarkLogonSessionForTerminationNotificationEx(
    _In_ PLUID LogonId,
    _In_opt_ PESILO pServerSilo)
{
    PAGED_CODE();

    if (pServerSilo != PsGetHostSilo())
        return STATUS_INVALID_PARAMETER;
    return SeMarkLogonSessionForTerminationNotification(LogonId);
}

NTSTATUS
NTAPI
SeRegisterLogonSessionTerminatedRoutineEx(
    _In_ PSE_LOGON_SESSION_TERMINATED_ROUTINE_EX CallbackRoutine,
    _In_ PVOID Context)
{
    PSEP_TERMINATION_NOTIFY Notify;

    PAGED_CODE();

    if (CallbackRoutine == NULL) return STATUS_INVALID_PARAMETER;

    Notify = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Notify), TAG_SE);
    if (Notify == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Notify->Routine = NULL;
    Notify->RoutineEx = CallbackRoutine;
    Notify->Context = Context;

    KeAcquireGuardedMutex(&SepTerminationNotifyLock);
    InsertTailList(&SepTerminationNotifyList, &Notify->Entry);
    KeReleaseGuardedMutex(&SepTerminationNotifyLock);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
SeUnregisterLogonSessionTerminatedRoutineEx(
    _In_ PSE_LOGON_SESSION_TERMINATED_ROUTINE_EX CallbackRoutine,
    _In_ PVOID Context)
{
    PSEP_TERMINATION_NOTIFY Found = NULL;
    PSEP_TERMINATION_NOTIFY Notify;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    if (CallbackRoutine == NULL) return STATUS_INVALID_PARAMETER;

    KeAcquireGuardedMutex(&SepTerminationNotifyLock);
    for (Entry = SepTerminationNotifyList.Flink;
         Entry != &SepTerminationNotifyList;
         Entry = Entry->Flink)
    {
        Notify = CONTAINING_RECORD(Entry, SEP_TERMINATION_NOTIFY, Entry);
        if (Notify->RoutineEx != CallbackRoutine || Notify->Context != Context) continue;
        RemoveEntryList(&Notify->Entry);
        Found = Notify;
        break;
    }
    KeReleaseGuardedMutex(&SepTerminationNotifyLock);

    if (Found == NULL) return STATUS_NOT_FOUND;
    ExFreePoolWithTag(Found, TAG_SE);
    return STATUS_SUCCESS;
}
