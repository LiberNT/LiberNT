/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A session has to be there before it matters who controls it, and nobody does who may only be identified
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/wmi/etwlog.c"
#include "ntos/wmi/etwenable.c"
#include <hostrt.h>

PSID SeLocalSystemSid = (PSID)1, SeAliasAdminsSid = (PSID)2, SeLocalServiceSid = (PSID)3, SeNetworkServiceSid = (PSID)4;

static TOKEN Process, Client;
static LONG Worn, Captured;
static BOOLEAN IsMember[2];
static KPROCESSOR_MODE Mode;
static ETWP_LOGGER Sessions[2];

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return Mode; }
VOID NTAPI SeLockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }
VOID NTAPI SeUnlockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }
VOID NTAPI SeReleaseSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { Captured--; }

VOID NTAPI SeCaptureSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject)
{
    RtlZeroMemory(Subject, sizeof(*Subject));
    Subject->PrimaryToken = &Process;
    if (Worn >= 0)
    {
        Subject->ClientToken = &Client;
        Subject->ImpersonationLevel = Worn;
    }
    Captured++;
}

BOOLEAN NTAPI SepSidInToken(PACCESS_TOKEN Token, PSID Sid)
{
    HOST_CHECK(Captured == 1);
    return Sid == SeAliasAdminsSid && IsMember[Token == &Client];
}

/* Whoever may read a session gets as far as this */
NTSTATUS NTAPI ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES Attributes, KPROCESSOR_MODE AccessMode,
                              PVOID ParseContext, ULONG Size, ULONG PagedCharge, ULONG NonPagedCharge, PVOID *Object)
{
    return STATUS_NO_MEMORY;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait) { return 0; }
BOOLEAN NTAPI RtlEqualUnicodeString(PCUNICODE_STRING First, PCUNICODE_STRING Second, BOOLEAN IgnoreCase)
{
    return First->Length == Second->Length && RtlEqualMemory(First->Buffer, Second->Buffer, First->Length);
}

#define ORDINARY 5
#define KERNEL 9
#define UNKNOWN 7

/* The session a request is about, and what whoever may control nothing is told: that, or that it may not control it */
static const struct { const WCHAR *Name; ULONG64 Handle; NTSTATUS Status; } Targets[] =
{
    {NULL, ORDINARY, STATUS_SUCCESS},
    {NULL, 0x10000 | ORDINARY, STATUS_SUCCESS},
    {L"Here", UNKNOWN, STATUS_SUCCESS},
    {NULL, KERNEL, STATUS_SUCCESS},
    {NULL, 0xFFFF, STATUS_SUCCESS},
    {NULL, 0, STATUS_WMI_INSTANCE_NOT_FOUND},
    {NULL, UNKNOWN, STATUS_WMI_INSTANCE_NOT_FOUND},
    {NULL, MAXLOGGERS - 1, STATUS_WMI_INSTANCE_NOT_FOUND},
    {L"Gone", ORDINARY, STATUS_WMI_INSTANCE_NOT_FOUND},
    {NULL, MAXLOGGERS, STATUS_INVALID_HANDLE},
    {NULL, 0xFFFE, STATUS_INVALID_HANDLE},
};

static VOID Name(WMI_LOGGER_INFORMATION *Info, const WCHAR *Text)
{
    static WCHAR Buffer[8];
    ULONG Length = 0;

    for (; Text && Text[Length]; Length++) Buffer[Length] = Text[Length];
    Info->LoggerName64.Length = Info->LoggerName64.MaximumLength = (USHORT)(Length * sizeof(WCHAR));
    Info->LoggerName64.Buffer = (ULONG_PTR)Buffer;
}

static VOID Is(const char *What, ULONG Case, NTSTATUS Status, NTSTATUS Expected)
{
    HOST_CHECK_MSG(Status == Expected, "%s %u, level %d, members %u%u: 0x%x, not 0x%x", What, (unsigned)Case, (int)Worn,
                   IsMember[0], IsMember[1], (unsigned)Status, (unsigned)Expected);
    HOST_CHECK(Captured == 0 && Sessions[0].ReferenceCount == 1 && Sessions[1].ReferenceCount == 1);
}

static VOID TestSessions(NTSTATUS Refusal)
{
    static const ULONG Codes[] = {EtwQueryLoggerCode, EtwStopLoggerCode, EtwUpdateLoggerCode, EtwFlushLoggerCode};
    ULONG Target, i, Size;

    for (Target = 0; Target < RTL_NUMBER_OF(Targets); Target++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Codes); i++)
        {
            WMI_LOGGER_INFORMATION Info = {{0}};

            /* Whoever is let in only asks */
            if (NT_SUCCESS(Targets[Target].Status) && NT_SUCCESS(Refusal) && i) continue;
            Name(&Info, Targets[Target].Name);
            Info.Wnode.HistoricalContext = Targets[Target].Handle;
            Is("target", Target, NtTraceControl(Codes[i], &Info, sizeof(Info), &Info, sizeof(Info), &Size),
               NT_SUCCESS(Targets[Target].Status) ? Refusal : Targets[Target].Status);
        }
    }
}

static VOID TestStart(NTSTATUS Refusal)
{
    const ULONG Both = EVENT_TRACE_FILE_MODE_SEQUENTIAL | EVENT_TRACE_FILE_MODE_CIRCULAR;
    const struct { const WCHAR *Name; ULONG Mode; NTSTATUS Status; } Starts[] =
    {
        {NULL, EVENT_TRACE_REAL_TIME_MODE, STATUS_OBJECT_NAME_INVALID},
        {L"Fresh", EVENT_TRACE_REAL_TIME_MODE | Both, STATUS_INVALID_PARAMETER},
        {L"Here", EVENT_TRACE_REAL_TIME_MODE, STATUS_OBJECT_NAME_COLLISION},
        /* Whoever is let in asks for what there is not */
        {L"Fresh", EVENT_TRACE_REAL_TIME_MODE | EVENT_TRACE_RELOG_MODE, NT_SUCCESS(Refusal) ? STATUS_NOT_SUPPORTED : Refusal},
    };
    ULONG i, Size;

    for (i = 0; i < RTL_NUMBER_OF(Starts); i++)
    {
        WMI_LOGGER_INFORMATION Info = {{0}};

        /* Whoever is let in may as well be told once the session is made */
        if (Starts[i].Status == STATUS_OBJECT_NAME_COLLISION && NT_SUCCESS(Refusal)) continue;
        Name(&Info, Starts[i].Name);
        Info.LogFileMode = Starts[i].Mode;
        Is("start", i, NtTraceControl(EtwStartLoggerCode, &Info, sizeof(Info), &Info, sizeof(Info), &Size), Starts[i].Status);
    }
}

static VOID TestProviders(NTSTATUS Refusal)
{
    static const ULONG LoggerIds[] = {ORDINARY, UNKNOWN};
    ULONG i, Size;

    for (i = 0; i < RTL_NUMBER_OF(LoggerIds); i++)
    {
        const NTSTATUS Expected = i ? STATUS_WMI_INSTANCE_NOT_FOUND : Refusal;
        ETW_ENABLE_GUID_INFO Enable = {{0}};
        ETW_PERIODIC_CAPTURE_INFO Capture = {0};
        ETW_REALTIME_CONNECTION Connection;
        ULONG LoggerId = LoggerIds[i];

        Enable.TraceHandle = Capture.TraceHandle = LoggerId;
        Enable.ControlCode = EVENT_CONTROL_CODE_DISABLE_PROVIDER;
        Is("disable", i, NtTraceControl(EtwEnableGuidCode, &Enable, sizeof(Enable), NULL, 0, &Size), Expected);
        Enable.ControlCode = 7;
        Is("no code", i, NtTraceControl(EtwEnableGuidCode, &Enable, sizeof(Enable), NULL, 0, &Size), STATUS_INVALID_PARAMETER);
        Is("capture", i, NtTraceControl(EtwSetPeriodicCaptureCode, &Capture, FIELD_OFFSET(ETW_PERIODIC_CAPTURE_INFO, Providers),
                                        NULL, 0, &Size), Expected);
        Is("connect", i, NtTraceControl(EtwRealtimeConnectCode, &LoggerId, sizeof(LoggerId), &Connection, sizeof(Connection), &Size),
           (i || !NT_SUCCESS(Refusal)) ? Expected : STATUS_NO_MEMORY);
    }
}

int main(void)
{
    const ULONG64 Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG Members;

    EtwpInitializeEnable();
    Sessions[0].ReferenceCount = Sessions[1].ReferenceCount = 1;
    Sessions[0].LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
    Sessions[0].LoggerId = ORDINARY;
    RtlInitUnicodeString(&Sessions[0].LoggerName, L"Here");
    Sessions[1].EnableFlags = EVENT_TRACE_FLAG_DPC;
    Sessions[1].LoggerId = KERNEL;
    RtlInitUnicodeString(&Sessions[1].LoggerName, KERNEL_LOGGER_NAMEW);
    EtwpLoggers[ORDINARY] = &Sessions[0];
    EtwpLoggers[KERNEL] = &Sessions[1];
    EtwpKernelLoggerId = KERNEL;

    for (Worn = -1; Worn <= SecurityDelegation; Worn++)
    {
        for (Members = 0; Members < 4; Members++)
        {
            const NTSTATUS Refusal = (Worn >= 0 && Worn < SecurityImpersonation) ? STATUS_BAD_IMPERSONATION_LEVEL :
                                     (Members & (Worn >= 0 ? 2 : 1)) ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;

            IsMember[0] = Members & 1;
            IsMember[1] = Members >> 1;
            Mode = UserMode;
            TestSessions(Refusal);
            TestStart(Refusal);
            TestProviders(Refusal);
            Mode = KernelMode;
            TestSessions(STATUS_SUCCESS);
            TestStart(STATUS_SUCCESS);
            TestProviders(STATUS_SUCCESS);
        }
    }
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
