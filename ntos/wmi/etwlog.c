/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Event tracing logger sessions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <internal/etw.h>
#define INITGUID
#define _WMIKM_
#include <ntwmi.h>
#include "wmip.h"

#define NDEBUG
#include <debug.h>

#define ETWP_FIRST_LOGGER_ID        2
#define ETWP_MAX_NAME_LENGTH        (1024 * sizeof(WCHAR))
#define ETWP_DEFAULT_BUFFER_SIZE    64
#define ETWP_MAX_BUFFER_SIZE        16384
#define ETWP_EXTRA_BUFFERS          22
#define ETWP_LOGGER_MODE_MASK       0xBFFFFFFF
#define ETWP_UNSUPPORTED_MODES      (EVENT_TRACE_FILE_MODE_APPEND | EVENT_TRACE_FILE_MODE_NEWFILE | \
                                     EVENT_TRACE_DELAY_OPEN_FILE_MODE | EVENT_TRACE_BUFFERING_MODE | \
                                     EVENT_TRACE_PRIVATE_LOGGER_MODE | EVENT_TRACE_ADD_HEADER_MODE | \
                                     EVENT_TRACE_RELOG_MODE | EVENT_TRACE_PRIVATE_IN_PROC | \
                                     EVENT_TRACE_SYSTEM_LOGGER_MODE | EVENT_TRACE_COMPRESSED_MODE)
#define ETWP_TAG                    'LwtE'
#define ETWP_KERNEL_FLAGS           (EVENT_TRACE_FLAG_DPC | EVENT_TRACE_FLAG_INTERRUPT | \
                                     EVENT_TRACE_FLAG_MEMORY_PAGE_FAULTS | EVENT_TRACE_FLAG_MEMORY_HARD_FAULTS)

typedef struct _ETWP_LOGGER
{
    LONG ReferenceCount;
    volatile LONG Writers;
    USHORT LoggerId;
    BOOLEAN StopRequested;
    BOOLEAN LimitReached;
    POOL_TYPE PoolType;
    GUID InstanceGuid;
    UNICODE_STRING LoggerName;
    UNICODE_STRING LogFileName;
    HANDLE LogFileHandle;
    ULONGLONG FileOffset;
    ULONGLONG FileLimit;
    ULONG BufferSizeKb;
    ULONG BufferSize;
    ULONG MinimumBuffers;
    ULONG MaximumBuffers;
    ULONG MaximumFileSize;
    ULONG LogFileMode;
    ULONG EnableFlags;
    ULONG FlushTimer;
    ULONG ClockType;
    ULONG NumberOfBuffers;
    ULONG FreeBuffers;
    ULONG EventsLost;
    ULONG EventsLogged;
    ULONG BuffersWritten;
    ULONG LogBuffersLost;
    ULONG RealTimeBuffersLost;
    LONGLONG SequenceNumber;
    LARGE_INTEGER StartTime;
    HANDLE LoggerThreadId;
    PETHREAD LoggerThread;
    KEVENT WakeEvent;
    KDPC WakeDpc;
    KMUTEX FileLock;
    KSPIN_LOCK BufferSpinLock;
    KGUARDED_MUTEX BufferMutex;
    PWMI_BUFFER_HEADER HeaderBuffer;
    ULONG StreamCount;
    PWMI_BUFFER_HEADER *CurrentBuffers;
    PWMI_BUFFER_HEADER FreeList;
    PWMI_BUFFER_HEADER FlushHead;
    PWMI_BUFFER_HEADER FlushTail;
    LARGE_INTEGER StartClock;
    KGUARDED_MUTEX ConsumerLock;
    LIST_ENTRY Consumers;
    LIST_ENTRY Backlog;
    ULONG BacklogBuffers;
    BOOLEAN RealTimeEnded;
} ETWP_LOGGER, *PETWP_LOGGER;

typedef struct _ETWP_CONSUMER
{
    KEVENT Event;
    LIST_ENTRY Link;
    PETWP_LOGGER Logger;
    LIST_ENTRY Queue;
    ULONG QueuedBuffers;
    BOOLEAN Connected;
    BOOLEAN Ended;
    BOOLEAN Cancelled;
} ETWP_CONSUMER, *PETWP_CONSUMER;

C_ASSERT(FIELD_OFFSET(ETWP_CONSUMER, Event) == 0);

typedef struct _ETWP_REALTIME_BUFFER
{
    LIST_ENTRY Link;
    ULONG Size;
    UCHAR Data[ANYSIZE_ARRAY];
} ETWP_REALTIME_BUFFER, *PETWP_REALTIME_BUFFER;

static POBJECT_TYPE EtwpConsumerObjectType;

typedef struct DECLSPEC_CACHEALIGN _ETWP_LOGGER_SLOT_LOCK
{
    KSPIN_LOCK Lock;
} ETWP_LOGGER_SLOT_LOCK;

static EX_PUSH_LOCK EtwpLoggerRegistrationLock;
static ETWP_LOGGER_SLOT_LOCK EtwpLoggerSlotLocks[MAXLOGGERS];
static PETWP_LOGGER EtwpLoggers[MAXLOGGERS];
volatile LONG EtwpKernelLoggerId;
static volatile LONG EtwpKernelGeneration;

static const struct
{
    SID Sid;
    ULONG SubAuthority1;
} EtwpLoggingUsersSid =
{
    { SID_REVISION, 2, { SECURITY_NT_AUTHORITY }, { SECURITY_BUILTIN_DOMAIN_RID } },
    DOMAIN_ALIAS_RID_LOGGING_USERS
};

NTSTATUS
EtwpCheckControlAccess(
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ BOOLEAN KernelLogger)
{
    SECURITY_SUBJECT_CONTEXT SubjectContext;
    PACCESS_TOKEN Token;
    BOOLEAN Allowed;

    if (PreviousMode == KernelMode)
        return STATUS_SUCCESS;

    SeCaptureSubjectContext(&SubjectContext);
    if (!SepCanActForClient(&SubjectContext))
    {
        SeReleaseSubjectContext(&SubjectContext);
        return STATUS_BAD_IMPERSONATION_LEVEL;
    }

    SeLockSubjectContext(&SubjectContext);
    Token = SeQuerySubjectContextToken(&SubjectContext);
    Allowed = SepSidInToken(Token, SeLocalSystemSid) ||
              SepSidInToken(Token, SeAliasAdminsSid);
    if (!Allowed && !KernelLogger)
        Allowed = SepSidInToken(Token, SeLocalServiceSid) ||
                  SepSidInToken(Token, SeNetworkServiceSid) ||
                  SepSidInToken(Token, (PSID)&EtwpLoggingUsersSid);
    SeUnlockSubjectContext(&SubjectContext);
    SeReleaseSubjectContext(&SubjectContext);

    return Allowed ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
}

static
LONGLONG
EtwpQueryClock(
    _In_ PETWP_LOGGER Logger)
{
    LARGE_INTEGER Time;

    if (Logger->ClockType == EVENT_TRACE_CLOCK_SYSTEMTIME)
        KeQuerySystemTime(&Time);
    else if (Logger->ClockType == EVENT_TRACE_CLOCK_CPUCYCLE)
        Time.QuadPart = (LONGLONG)ReadTimeStampCounter();
    else
        Time = KeQueryPerformanceCounter(NULL);

    return Time.QuadPart;
}

/*
 * A session whose buffers can page is written at or below APC_LEVEL only;
 * the buffers of any other are taken at HIGH_LEVEL, so they can be written
 * from any level.
 */
static
KIRQL
EtwpLockBuffers(
    _In_ PETWP_LOGGER Logger)
{
    KIRQL OldIrql = PASSIVE_LEVEL;

    if (Logger->PoolType == PagedPool)
    {
        KeAcquireGuardedMutex(&Logger->BufferMutex);
    }
    else
    {
        KeRaiseIrql(HIGH_LEVEL, &OldIrql);
        KeAcquireSpinLockAtDpcLevel(&Logger->BufferSpinLock);
    }

    return OldIrql;
}

static
VOID
EtwpUnlockBuffers(
    _In_ PETWP_LOGGER Logger,
    _In_ KIRQL OldIrql)
{
    if (Logger->PoolType == PagedPool)
    {
        KeReleaseGuardedMutex(&Logger->BufferMutex);
    }
    else
    {
        KeReleaseSpinLockFromDpcLevel(&Logger->BufferSpinLock);
        KeLowerIrql(OldIrql);
    }
}

static
KIRQL
EtwpLockSlot(
    _In_ USHORT LoggerId)
{
    KIRQL OldIrql;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&EtwpLoggerSlotLocks[LoggerId].Lock);

    return OldIrql;
}

static
VOID
EtwpUnlockSlot(
    _In_ USHORT LoggerId,
    _In_ KIRQL OldIrql)
{
    KeReleaseSpinLockFromDpcLevel(&EtwpLoggerSlotLocks[LoggerId].Lock);
    KeLowerIrql(OldIrql);
}

/* Waits out the writers still filling in room they made in a buffer */
static
VOID
EtwpWaitForBufferWriters(
    _In_ PWMI_BUFFER_HEADER Buffer)
{
    LARGE_INTEGER Interval;

    Interval.QuadPart = -10 * 1000;
    while (ReadAcquire(&Buffer->ReferenceCount) != 0)
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

static
VOID
NTAPI
EtwpWakeLoggerDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PETWP_LOGGER Logger = DeferredContext;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    KeSetEvent(&Logger->WakeEvent, IO_NO_INCREMENT, FALSE);
}

/* Tells the logger thread a buffer is waiting, from whatever level the writer is at */
static
VOID
EtwpWakeLogger(
    _In_ PETWP_LOGGER Logger)
{
    if (KeGetCurrentIrql() <= DISPATCH_LEVEL)
        KeSetEvent(&Logger->WakeEvent, IO_NO_INCREMENT, FALSE);
    else
        KeInsertQueueDpc(&Logger->WakeDpc, NULL, NULL);
}

static
VOID
EtwpInitializeBuffer(
    _In_ PETWP_LOGGER Logger,
    _Out_ PWMI_BUFFER_HEADER Buffer,
    _In_ USHORT BufferType)
{
    RtlZeroMemory(Buffer, sizeof(*Buffer));
    Buffer->BufferSize = Logger->BufferSize;
    Buffer->CurrentOffset = sizeof(*Buffer);
    Buffer->ClientContext.ProcessorIndex = 0;
    Buffer->ClientContext.LoggerId = Logger->LoggerId;
    Buffer->State = EtwBufferStateGeneralLogging;
    Buffer->BufferType = BufferType;
}

static
VOID
EtwpFreeBufferList(
    _In_opt_ PWMI_BUFFER_HEADER Buffer)
{
    PWMI_BUFFER_HEADER Next;

    while (Buffer)
    {
        Next = Buffer->NextBuffer;
        ExFreePoolWithTag(Buffer, ETWP_TAG);
        Buffer = Next;
    }
}

static
VOID
EtwpDereferenceLogger(
    _In_ PETWP_LOGGER Logger)
{
    LARGE_INTEGER Interval;

    if (InterlockedDecrement(&Logger->ReferenceCount) != 0)
        return;

    Interval.QuadPart = -10 * 1000;
    while (ReadAcquire(&Logger->Writers) != 0)
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    KeRemoveQueueDpcEx(&Logger->WakeDpc, TRUE);

    if (Logger->LoggerThread)
        ObDereferenceObject(Logger->LoggerThread);
    if (Logger->LogFileHandle)
        ZwClose(Logger->LogFileHandle);
    if (Logger->HeaderBuffer)
        ExFreePoolWithTag(Logger->HeaderBuffer, ETWP_TAG);
    if (Logger->CurrentBuffers)
    {
        ULONG Stream;

        for (Stream = 0; Stream < Logger->StreamCount; Stream++)
        {
            if (Logger->CurrentBuffers[Stream])
                ExFreePoolWithTag(Logger->CurrentBuffers[Stream], ETWP_TAG);
        }
        ExFreePoolWithTag(Logger->CurrentBuffers, ETWP_TAG);
    }
    EtwpFreeBufferList(Logger->FreeList);
    EtwpFreeBufferList(Logger->FlushHead);
    if (Logger->LoggerName.Buffer)
        ExFreePoolWithTag(Logger->LoggerName.Buffer, ETWP_TAG);
    if (Logger->LogFileName.Buffer)
        ExFreePoolWithTag(Logger->LogFileName.Buffer, ETWP_TAG);
    ExFreePoolWithTag(Logger, ETWP_TAG);
}

static
PETWP_LOGGER
EtwpReferenceLoggerById(
    _In_ USHORT LoggerId)
{
    PETWP_LOGGER Logger = NULL;
    KIRQL OldIrql;

    if (LoggerId >= MAXLOGGERS)
        return NULL;

    OldIrql = EtwpLockSlot(LoggerId);
    Logger = EtwpLoggers[LoggerId];
    if (Logger)
        InterlockedIncrement(&Logger->ReferenceCount);
    EtwpUnlockSlot(LoggerId, OldIrql);

    return Logger;
}

/* Lets a writer at any level into a session, which is not freed until it leaves */
static
PETWP_LOGGER
EtwpEnterLogger(
    _In_ USHORT LoggerId)
{
    PETWP_LOGGER Logger;
    KIRQL OldIrql;

    if (LoggerId >= MAXLOGGERS)
        return NULL;

    OldIrql = EtwpLockSlot(LoggerId);
    Logger = EtwpLoggers[LoggerId];
    if (Logger)
        InterlockedIncrement(&Logger->Writers);
    EtwpUnlockSlot(LoggerId, OldIrql);

    return Logger;
}

static
VOID
EtwpLeaveLogger(
    _In_ PETWP_LOGGER Logger)
{
    InterlockedDecrement(&Logger->Writers);
}

static
PETWP_LOGGER
EtwpReferenceLoggerByName(
    _In_ PCUNICODE_STRING LoggerName)
{
    PETWP_LOGGER Logger = NULL;
    ULONG i;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&EtwpLoggerRegistrationLock);
    for (i = ETWP_FIRST_LOGGER_ID; i < MAXLOGGERS && !Logger; i++)
    {
        if (EtwpLoggers[i] &&
            RtlEqualUnicodeString(&EtwpLoggers[i]->LoggerName, LoggerName, TRUE))
        {
            Logger = EtwpLoggers[i];
            InterlockedIncrement(&Logger->ReferenceCount);
        }
    }
    ExReleasePushLockShared(&EtwpLoggerRegistrationLock);
    KeLeaveCriticalRegion();

    return Logger;
}

/* A session is named, or numbered by the low word of its handle, the last number being the kernel logger's */
static
NTSTATUS
EtwpFindLogger(
    _In_ PWMI_LOGGER_INFORMATION Info,
    _In_ PCUNICODE_STRING LoggerName,
    _Out_ PETWP_LOGGER *Logger)
{
    USHORT LoggerId = (USHORT)Info->Wnode.HistoricalContext;

    *Logger = NULL;
    if (LoggerName->Length)
    {
        *Logger = EtwpReferenceLoggerByName(LoggerName);
    }
    else
    {
        if (LoggerId == MAXUSHORT)
            LoggerId = (USHORT)ReadAcquire(&EtwpKernelLoggerId);
        if (LoggerId >= MAXLOGGERS)
            return STATUS_INVALID_HANDLE;
        *Logger = EtwpReferenceLoggerById(LoggerId);
    }

    return *Logger ? STATUS_SUCCESS : STATUS_WMI_INSTANCE_NOT_FOUND;
}

static
ULONG
EtwpCurrentStream(
    _In_ PETWP_LOGGER Logger)
{
    ULONG Stream;

    ASSERT(Logger->StreamCount != 0);
    Stream = KeGetCurrentPrcb()->Number % Logger->StreamCount;
    ASSERT(Stream < Logger->StreamCount);
    return Stream;
}

static
PWMI_BUFFER_HEADER
EtwpTakeFreeBuffer(
    _In_ PETWP_LOGGER Logger,
    _In_ ULONG Stream)
{
    PWMI_BUFFER_HEADER Buffer = Logger->FreeList;

    ASSERT(Stream < Logger->StreamCount && Stream <= MAXUSHORT);
    if (Buffer)
    {
        Logger->FreeList = Buffer->NextBuffer;
        Logger->FreeBuffers--;
        EtwpInitializeBuffer(Logger, Buffer, ETW_BUFFER_TYPE_GENERIC);
        Buffer->ClientContext.ProcessorIndex = (USHORT)Stream;
    }

    return Buffer;
}

static
VOID
EtwpQueueCurrentBuffer(
    _In_ PETWP_LOGGER Logger,
    _In_ ULONG Stream)
{
    PWMI_BUFFER_HEADER Buffer;

    ASSERT(Stream < Logger->StreamCount);
    Buffer = Logger->CurrentBuffers[Stream];
    ASSERT(Buffer != NULL);
    ASSERT(Buffer->ClientContext.ProcessorIndex == Stream);

    Buffer->NextBuffer = NULL;
    if (Logger->FlushTail)
        Logger->FlushTail->NextBuffer = Buffer;
    else
        Logger->FlushHead = Buffer;
    Logger->FlushTail = Buffer;
    Logger->CurrentBuffers[Stream] = NULL;
}

/*
 * Makes room for a record in the session's current buffer and holds the buffer
 * until the writer has filled the room in. A new buffer is only allocated
 * where the caller's level allows it, and never with the buffers locked.
 */
static
NTSTATUS
EtwpReserveRecord(
    _In_ PETWP_LOGGER Logger,
    _In_ ULONG Reserved,
    _Out_ PWMI_BUFFER_HEADER *OutBuffer,
    _Out_ PUCHAR *OutRecord,
    _Out_ PLARGE_INTEGER TimeStamp)
{
    PWMI_BUFFER_HEADER Buffer, Spare = NULL;
    KIRQL CallerIrql = KeGetCurrentIrql();
    BOOLEAN Wake = FALSE;
    BOOLEAN Done = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;
    ULONG Stream;

    while (!Done)
    {
        OldIrql = EtwpLockBuffers(Logger);
        Stream = EtwpCurrentStream(Logger);

        if (Spare)
        {
            Spare->NextBuffer = Logger->FreeList;
            Logger->FreeList = Spare;
            Logger->FreeBuffers++;
            Spare = NULL;
        }

        Buffer = Logger->CurrentBuffers[Stream];
        if (!Logger->StopRequested && Buffer && Buffer->CurrentOffset + Reserved > Logger->BufferSize)
        {
            EtwpQueueCurrentBuffer(Logger, Stream);
            Wake = TRUE;
            Buffer = NULL;
        }
        if (!Logger->StopRequested && !Buffer)
        {
            Buffer = EtwpTakeFreeBuffer(Logger, Stream);
            Logger->CurrentBuffers[Stream] = Buffer;
        }

        Done = TRUE;
        if (Logger->StopRequested)
        {
            Status = STATUS_INVALID_HANDLE;
        }
        else if (Buffer)
        {
            *OutBuffer = Buffer;
            *OutRecord = (PUCHAR)Buffer + Buffer->CurrentOffset;
            Buffer->CurrentOffset += Reserved;
            TimeStamp->QuadPart = EtwpQueryClock(Logger);
            InterlockedIncrement(&Buffer->ReferenceCount);
        }
        else if (Logger->NumberOfBuffers < Logger->MaximumBuffers && CallerIrql <= DISPATCH_LEVEL)
        {
            Logger->NumberOfBuffers++;
            Done = FALSE;
        }
        else
        {
            InterlockedIncrement((PLONG)&Logger->EventsLost);
            Status = STATUS_NO_MEMORY;
        }

        EtwpUnlockBuffers(Logger, OldIrql);

        if (!Done)
        {
            Spare = ExAllocatePoolWithTag(Logger->PoolType, Logger->BufferSize, ETWP_TAG);
            if (!Spare)
            {
                OldIrql = EtwpLockBuffers(Logger);
                Logger->NumberOfBuffers--;
                EtwpUnlockBuffers(Logger, OldIrql);
                InterlockedIncrement((PLONG)&Logger->EventsLost);
                Status = STATUS_NO_MEMORY;
                Done = TRUE;
            }
        }
    }

    if (Wake)
        EtwpWakeLogger(Logger);

    return Status;
}

static const GUID EtwpPerfInfoGuid = { 0xce1dbfb4, 0x137e, 0x4da6, { 0x87, 0xb0, 0x3f, 0x59, 0xaa, 0x10, 0x2c, 0xbc } };
static const GUID EtwpPageFaultGuid = { 0x3d6fa8d3, 0xfe05, 0x11d0, { 0x9d, 0xda, 0x00, 0xc0, 0x4f, 0xd7, 0xba, 0x7c } };

BOOLEAN
EtwpBeginKernelEvent(
    _Out_ PETWP_KERNEL_TIMING Timing)
{
    LONG Id = ReadAcquire(&EtwpKernelLoggerId);
    PETWP_LOGGER Logger;

    if (!Id)
        return FALSE;
    Timing->Generation = ReadAcquire(&EtwpKernelGeneration);
    Logger = EtwpEnterLogger((USHORT)Id);
    if (!Logger)
        return FALSE;
    if (!Logger->EnableFlags)
    {
        EtwpLeaveLogger(Logger);
        return FALSE;
    }

    ASSERT(Logger->PoolType != PagedPool);
    Timing->InitialTime = EtwpQueryClock(Logger);
    EtwpLeaveLogger(Logger);
    return TRUE;
}

static
VOID
EtwpKernelRecord(
    _In_ PETWP_KERNEL_TIMING Timing,
    _In_ ULONG Flag,
    _In_ const GUID *Guid,
    _In_ UCHAR Type,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    LONG Id = ReadAcquire(&EtwpKernelLoggerId);
    ULONG Length = sizeof(EVENT_TRACE_HEADER) + Size;
    ULONG Reserved = ALIGN_UP_BY(Length, sizeof(ULONGLONG));
    PEVENT_TRACE_HEADER Header;
    PWMI_BUFFER_HEADER Buffer;
    PETWP_LOGGER Logger;
    LARGE_INTEGER Stamp;
    LONG Remaining;

    if (!Id)
        return;
    Logger = EtwpEnterLogger((USHORT)Id);
    if (!Logger)
        return;
    if ((Logger->EnableFlags & Flag) && Timing->Generation == ReadAcquire(&EtwpKernelGeneration))
    {
        ASSERT(Logger->PoolType != PagedPool);
        ASSERT(Reserved <= MAXUSHORT);
        ASSERT(Reserved <= Logger->BufferSize - sizeof(WMI_BUFFER_HEADER));
        if (NT_SUCCESS(EtwpReserveRecord(Logger, Reserved, &Buffer, (PUCHAR *)&Header, &Stamp)))
        {
            RtlZeroMemory(Header, Reserved);
            Header->Size = (USHORT)Length;
            Header->HeaderType = sizeof(PVOID) == sizeof(ULONG) ? TRACE_HEADER_TYPE_FULL_HEADER32 : TRACE_HEADER_TYPE_FULL_HEADER64;
            Header->MarkerFlags = (TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE) >> 24;
            Header->Class.Type = Type;
            Header->Class.Version = 2;
            Header->ThreadId = HandleToUlong(PsGetCurrentThreadId());
            Header->ProcessId = HandleToUlong(PsGetCurrentProcessId());
            Header->TimeStamp = Stamp;
            Header->Guid = *Guid;
            RtlCopyMemory(Header + 1, Data, Size);
            InterlockedIncrement((PLONG)&Logger->EventsLogged);
            Remaining = InterlockedDecrement(&Buffer->ReferenceCount);
            ASSERT(Remaining >= 0);
            UNREFERENCED_PARAMETER(Remaining);
        }
    }
    EtwpLeaveLogger(Logger);
}

VOID
EtwpEndDpc(
    _In_ PETWP_KERNEL_TIMING Timing,
    _In_ UCHAR Type,
    _In_ PKDEFERRED_ROUTINE Routine)
{
    struct
    {
        LONGLONG InitialTime;
        PKDEFERRED_ROUTINE Routine;
    } Data;

    ASSERT(Type == 66 || Type == 68 || Type == 69);
    Data.InitialTime = Timing->InitialTime;
    Data.Routine = Routine;
    EtwpKernelRecord(Timing, EVENT_TRACE_FLAG_DPC, &EtwpPerfInfoGuid, Type, &Data, sizeof(Data.InitialTime) + sizeof(Routine));
}

VOID
EtwpEndInterrupt(
    _In_ PETWP_KERNEL_TIMING Timing,
    _In_ PKINTERRUPT Interrupt,
    _In_ BOOLEAN Handled)
{
    struct
    {
        LONGLONG InitialTime;
        PKSERVICE_ROUTINE Routine;
        BOOLEAN Handled;
        UCHAR Vector;
        USHORT Reserved;
    } Data;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.InitialTime = Timing->InitialTime;
    Data.Routine = Interrupt->ServiceRoutine;
    Data.Handled = Handled;
    Data.Vector = (UCHAR)Interrupt->Vector;
    EtwpKernelRecord(Timing, EVENT_TRACE_FLAG_INTERRUPT, &EtwpPerfInfoGuid, 67, &Data, sizeof(Data));
}

VOID
EtwpEndFault(
    _In_ PETWP_KERNEL_TIMING Timing,
    _In_ NTSTATUS Kind,
    _In_ PVOID Address,
    _In_opt_ PVOID Pc)
{
    PVOID Data[2] = { Address, Pc };
    UCHAR Type;

    switch (Kind)
    {
        case STATUS_PAGE_FAULT_TRANSITION: Type = EVENT_TRACE_TYPE_MM_TF; break;
        case STATUS_PAGE_FAULT_DEMAND_ZERO: Type = EVENT_TRACE_TYPE_MM_DZF; break;
        case STATUS_PAGE_FAULT_COPY_ON_WRITE: Type = EVENT_TRACE_TYPE_MM_COW; break;
        case STATUS_GUARD_PAGE_VIOLATION: Type = EVENT_TRACE_TYPE_MM_GPF; break;
        case STATUS_PAGE_FAULT_PAGING_FILE: Type = EVENT_TRACE_TYPE_MM_HPF; break;
        case STATUS_ACCESS_VIOLATION: Type = EVENT_TRACE_TYPE_MM_AV; break;
        default: return;
    }
    EtwpKernelRecord(Timing, EVENT_TRACE_FLAG_MEMORY_PAGE_FAULTS, &EtwpPageFaultGuid, Type, Data, sizeof(Data));
}

VOID
EtwpHardFault(
    _In_ PETWP_KERNEL_TIMING Timing,
    _In_ PVOID Address,
    _In_opt_ PVOID File,
    _In_ ULONG64 Offset,
    _In_ ULONG Bytes)
{
    struct
    {
        LONGLONG InitialTime;
        ULONG64 ReadOffset;
        PVOID Address;
        PVOID FileObject;
        ULONG ThreadId;
        ULONG ByteCount;
    } Data;

    ASSERT(Bytes != 0);
    Data.InitialTime = Timing->InitialTime;
    Data.ReadOffset = Offset;
    Data.Address = Address;
    Data.FileObject = File;
    Data.ThreadId = HandleToUlong(PsGetCurrentThreadId());
    Data.ByteCount = Bytes;
    EtwpKernelRecord(Timing, EVENT_TRACE_FLAG_MEMORY_HARD_FAULTS, &EtwpPageFaultGuid, 32, &Data, sizeof(Data));
}

static
VOID
EtwpFreeBacklog(
    _Inout_ PETWP_LOGGER Logger)
{
    PETWP_REALTIME_BUFFER Copy;

    while (!IsListEmpty(&Logger->Backlog))
    {
        Copy = CONTAINING_RECORD(RemoveHeadList(&Logger->Backlog), ETWP_REALTIME_BUFFER, Link);
        ASSERT(Logger->BacklogBuffers != 0);
        Logger->BacklogBuffers--;
        ExFreePoolWithTag(Copy, ETWP_TAG);
    }
    ASSERT(Logger->BacklogBuffers == 0);
}

static
VOID
EtwpFreeConsumerQueue(
    _Inout_ PETWP_CONSUMER Consumer)
{
    PETWP_REALTIME_BUFFER Copy;

    while (!IsListEmpty(&Consumer->Queue))
    {
        Copy = CONTAINING_RECORD(RemoveHeadList(&Consumer->Queue), ETWP_REALTIME_BUFFER, Link);
        ASSERT(Consumer->QueuedBuffers != 0);
        Consumer->QueuedBuffers--;
        ExFreePoolWithTag(Copy, ETWP_TAG);
    }
    ASSERT(Consumer->QueuedBuffers == 0);
}

static
VOID
NTAPI
EtwpDeleteConsumer(
    _In_ PVOID Object)
{
    PETWP_CONSUMER Consumer = Object;
    PETWP_LOGGER Logger = Consumer->Logger;

    PAGED_CODE();

    if (!Logger)
    {
        ASSERT(!Consumer->Connected && IsListEmpty(&Consumer->Queue));
        return;
    }

    KeAcquireGuardedMutex(&Logger->ConsumerLock);
    if (Consumer->Connected)
    {
        RemoveEntryList(&Consumer->Link);
        Consumer->Connected = FALSE;
    }
    EtwpFreeConsumerQueue(Consumer);
    KeReleaseGuardedMutex(&Logger->ConsumerLock);

    Consumer->Logger = NULL;
    EtwpDereferenceLogger(Logger);
}

NTSTATUS
NTAPI
EtwpInitializeConsumers(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"EtwConsumer");
    OBJECT_TYPE_INITIALIZER Initializer;

    RtlZeroMemory(&Initializer, sizeof(Initializer));
    Initializer.Length = sizeof(Initializer);
    Initializer.InvalidAttributes = OBJ_OPENLINK;
    Initializer.GenericMapping = WmipGenericMapping;
    Initializer.ValidAccessMask = WMIGUID_ALL_ACCESS;
    Initializer.PoolType = NonPagedPoolNx;
    Initializer.DefaultNonPagedPoolCharge = sizeof(ETWP_CONSUMER);
    Initializer.DeleteProcedure = EtwpDeleteConsumer;

    return ObCreateObjectType(&Name, &Initializer, NULL, &EtwpConsumerObjectType);
}

static
BOOLEAN
EtwpDeliverRealTime(
    _In_ PETWP_LOGGER Logger,
    _In_ PWMI_BUFFER_HEADER Buffer)
{
    PETWP_REALTIME_BUFFER Copy;
    PETWP_CONSUMER Consumer;
    PLIST_ENTRY Entry;
    BOOLEAN Delivered = FALSE;
    ULONG Size = Buffer->SavedOffset;

    PAGED_CODE();
    ASSERT(Logger->LogFileMode & EVENT_TRACE_REAL_TIME_MODE);
    ASSERT(Size >= sizeof(WMI_BUFFER_HEADER) && Size <= Logger->BufferSize);

    KeAcquireGuardedMutex(&Logger->ConsumerLock);
    if (IsListEmpty(&Logger->Consumers) && !Logger->RealTimeEnded)
    {
        Copy = NULL;
        if (Logger->BacklogBuffers < Logger->MaximumBuffers)
            Copy = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(ETWP_REALTIME_BUFFER, Data) + Size, ETWP_TAG);
        if (Copy)
        {
            Copy->Size = Size;
            RtlCopyMemory(Copy->Data, Buffer, Size);
            InsertTailList(&Logger->Backlog, &Copy->Link);
            Logger->BacklogBuffers++;
        }
        else
        {
            Logger->RealTimeBuffersLost++;
        }
    }
    for (Entry = Logger->Consumers.Flink; Entry != &Logger->Consumers; Entry = Entry->Flink)
    {
        Consumer = CONTAINING_RECORD(Entry, ETWP_CONSUMER, Link);
        ASSERT(Consumer->Connected && !Consumer->Ended && Consumer->Logger == Logger);
        if (Consumer->Cancelled)
            continue;
        if (Consumer->QueuedBuffers >= Logger->MaximumBuffers)
        {
            Logger->RealTimeBuffersLost++;
            continue;
        }
        Copy = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(ETWP_REALTIME_BUFFER, Data) + Size, ETWP_TAG);
        if (!Copy)
        {
            Logger->RealTimeBuffersLost++;
            continue;
        }
        Copy->Size = Size;
        RtlCopyMemory(Copy->Data, Buffer, Size);
        InsertTailList(&Consumer->Queue, &Copy->Link);
        Consumer->QueuedBuffers++;
        KeSetEvent(&Consumer->Event, IO_NO_INCREMENT, FALSE);
        Delivered = TRUE;
    }
    KeReleaseGuardedMutex(&Logger->ConsumerLock);

    return Delivered;
}

static
VOID
EtwpEndRealTime(
    _In_ PETWP_LOGGER Logger)
{
    PETWP_CONSUMER Consumer;

    PAGED_CODE();

    KeAcquireGuardedMutex(&Logger->ConsumerLock);
    ASSERT(!Logger->RealTimeEnded);
    Logger->RealTimeEnded = TRUE;
    EtwpFreeBacklog(Logger);
    while (!IsListEmpty(&Logger->Consumers))
    {
        Consumer = CONTAINING_RECORD(RemoveHeadList(&Logger->Consumers), ETWP_CONSUMER, Link);
        ASSERT(Consumer->Connected && Consumer->Logger == Logger);
        Consumer->Connected = FALSE;
        Consumer->Ended = TRUE;
        KeSetEvent(&Consumer->Event, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseGuardedMutex(&Logger->ConsumerLock);
}

static
NTSTATUS
EtwpCaptureConsumerHandle(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PETWP_CONSUMER *OutConsumer)
{
    ULONG64 Handle;

    *OutConsumer = NULL;
    if (!InBuffer || InBufferLen != sizeof(ULONG64))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(InBuffer, sizeof(ULONG64), sizeof(ULONG));
        Handle = *(volatile ULONG64 *)InBuffer;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Handle, SYNCHRONIZE, EtwpConsumerObjectType, PreviousMode,
                                     (PVOID *)OutConsumer, NULL);
}

static
NTSTATUS
EtwpRealtimeConnect(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    ETW_REALTIME_CONNECTION Connection;
    PETWP_CONSUMER Consumer;
    PETWP_LOGGER Logger;
    ULONG LoggerId;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    if (!InBuffer || InBufferLen != sizeof(ULONG) || !OutBuffer || OutBufferLen < sizeof(Connection))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(InBuffer, sizeof(ULONG), sizeof(ULONG));
            ProbeForWrite(OutBuffer, sizeof(Connection), sizeof(ULONG));
            if (ReturnSize)
                ProbeForWriteUlong(ReturnSize);
        }
        LoggerId = *(volatile ULONG *)InBuffer;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (LoggerId >= MAXLOGGERS)
        return STATUS_WMI_INSTANCE_NOT_FOUND;
    Logger = EtwpReferenceLoggerById((USHORT)LoggerId);
    if (!Logger)
        return STATUS_WMI_INSTANCE_NOT_FOUND;
    if (!(Logger->LogFileMode & EVENT_TRACE_REAL_TIME_MODE))
    {
        EtwpDereferenceLogger(Logger);
        return STATUS_WMI_INSTANCE_NOT_FOUND;
    }
    Status = EtwpCheckControlAccess(PreviousMode, FALSE);
    if (!NT_SUCCESS(Status))
    {
        EtwpDereferenceLogger(Logger);
        return Status;
    }

    Status = ObCreateObject(PreviousMode,
                            EtwpConsumerObjectType,
                            NULL,
                            PreviousMode,
                            NULL,
                            sizeof(ETWP_CONSUMER),
                            0,
                            0,
                            (PVOID *)&Consumer);
    if (!NT_SUCCESS(Status))
    {
        EtwpDereferenceLogger(Logger);
        return Status;
    }

    RtlZeroMemory(Consumer, sizeof(*Consumer));
    KeInitializeEvent(&Consumer->Event, NotificationEvent, FALSE);
    InitializeListHead(&Consumer->Queue);
    InitializeListHead(&Consumer->Link);

    Consumer->Logger = Logger;

    RtlZeroMemory(&Connection, sizeof(Connection));
    Connection.BufferSize = Logger->BufferSize;
    Connection.StreamCount = Logger->StreamCount;
    Connection.ClockType = Logger->ClockType;
    Connection.CpuSpeedInMHz = KeGetCurrentPrcb()->MHz;
    Connection.LogFileMode = Logger->LogFileMode;
    Connection.StartTime = Logger->StartTime;
    Connection.StartClock = Logger->StartClock;
    KeQueryPerformanceCounter(&Connection.PerfFreq);

    Status = ObInsertObject(Consumer, NULL, WMIGUID_ALL_ACCESS, 1, (PVOID *)&Consumer, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;

    KeAcquireGuardedMutex(&Logger->ConsumerLock);
    if (Logger->RealTimeEnded)
    {
        KeReleaseGuardedMutex(&Logger->ConsumerLock);
        ObDereferenceObject(Consumer);
        ObCloseHandle(Handle, PreviousMode);
        return STATUS_WMI_INSTANCE_NOT_FOUND;
    }
    ASSERT(!Consumer->Connected && IsListEmpty(&Consumer->Queue));
    Consumer->Connected = TRUE;
    InsertTailList(&Logger->Consumers, &Consumer->Link);
    while (!IsListEmpty(&Logger->Backlog))
    {
        ASSERT(Logger->BacklogBuffers != 0);
        InsertTailList(&Consumer->Queue, RemoveHeadList(&Logger->Backlog));
        Logger->BacklogBuffers--;
        Consumer->QueuedBuffers++;
        if (!Logger->LogFileHandle && !Logger->LogFileName.Length)
            Logger->BuffersWritten++;
    }
    ASSERT(Logger->BacklogBuffers == 0);
    if (Consumer->QueuedBuffers != 0)
        KeSetEvent(&Consumer->Event, IO_NO_INCREMENT, FALSE);
    KeReleaseGuardedMutex(&Logger->ConsumerLock);
    ObDereferenceObject(Consumer);

    Connection.ConsumerHandle = (ULONG64)(ULONG_PTR)Handle;
    _SEH2_TRY
    {
        RtlCopyMemory(OutBuffer, &Connection, sizeof(Connection));
        if (ReturnSize)
            *ReturnSize = sizeof(Connection);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        ObCloseHandle(Handle, PreviousMode);
    return Status;
}

static
NTSTATUS
EtwpRealtimeReceive(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_opt_ PULONG ReturnSize,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PETWP_REALTIME_BUFFER Copy = NULL;
    PETWP_CONSUMER Consumer;
    PETWP_LOGGER Logger;
    NTSTATUS Status;

    PAGED_CODE();

    if (!OutBuffer)
        return STATUS_INVALID_PARAMETER;
    Status = EtwpCaptureConsumerHandle(InBuffer, InBufferLen, PreviousMode, &Consumer);
    if (!NT_SUCCESS(Status))
        return Status;

    Logger = Consumer->Logger;
    ASSERT(Logger != NULL);
    if (OutBufferLen < Logger->BufferSize)
    {
        ObDereferenceObject(Consumer);
        return STATUS_BUFFER_TOO_SMALL;
    }

    KeAcquireGuardedMutex(&Logger->ConsumerLock);
    if (Consumer->Cancelled)
    {
        Status = STATUS_END_OF_FILE;
    }
    else if (IsListEmpty(&Consumer->Queue))
    {
        ASSERT(Consumer->QueuedBuffers == 0);
        Status = Consumer->Ended ? STATUS_END_OF_FILE : STATUS_NO_MORE_ENTRIES;
        if (!Consumer->Ended)
            KeClearEvent(&Consumer->Event);
    }
    else
    {
        Copy = CONTAINING_RECORD(RemoveHeadList(&Consumer->Queue), ETWP_REALTIME_BUFFER, Link);
        ASSERT(Consumer->QueuedBuffers != 0);
        Consumer->QueuedBuffers--;
        Status = STATUS_SUCCESS;
    }
    KeReleaseGuardedMutex(&Logger->ConsumerLock);

    if (Copy)
    {
        ASSERT(Copy->Size >= sizeof(WMI_BUFFER_HEADER) && Copy->Size <= Logger->BufferSize);
        _SEH2_TRY
        {
            if (PreviousMode != KernelMode)
            {
                ProbeForWrite(OutBuffer, Copy->Size, sizeof(ULONG));
                if (ReturnSize)
                    ProbeForWriteUlong(ReturnSize);
            }
            RtlCopyMemory(OutBuffer, Copy->Data, Copy->Size);
            if (ReturnSize)
                *ReturnSize = Copy->Size;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Copy, ETWP_TAG);
        }
        else
        {
            KeAcquireGuardedMutex(&Logger->ConsumerLock);
            InsertHeadList(&Consumer->Queue, &Copy->Link);
            Consumer->QueuedBuffers++;
            KeSetEvent(&Consumer->Event, IO_NO_INCREMENT, FALSE);
            KeReleaseGuardedMutex(&Logger->ConsumerLock);
        }
    }

    ObDereferenceObject(Consumer);
    return Status;
}

static
NTSTATUS
EtwpRealtimeCancel(
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PETWP_CONSUMER Consumer;
    PETWP_LOGGER Logger;
    NTSTATUS Status;

    PAGED_CODE();

    Status = EtwpCaptureConsumerHandle(InBuffer, InBufferLen, PreviousMode, &Consumer);
    if (!NT_SUCCESS(Status))
        return Status;

    Logger = Consumer->Logger;
    ASSERT(Logger != NULL);
    KeAcquireGuardedMutex(&Logger->ConsumerLock);
    Consumer->Cancelled = TRUE;
    EtwpFreeConsumerQueue(Consumer);
    KeSetEvent(&Consumer->Event, IO_NO_INCREMENT, FALSE);
    KeReleaseGuardedMutex(&Logger->ConsumerLock);

    ObDereferenceObject(Consumer);
    return STATUS_SUCCESS;
}

static
VOID
EtwpSealBuffer(
    _In_ PETWP_LOGGER Logger,
    _Inout_ PWMI_BUFFER_HEADER Buffer,
    _In_ BOOLEAN FlushMarker)
{
    ULONG Used = Buffer->CurrentOffset;

    ASSERT(Used >= sizeof(WMI_BUFFER_HEADER) && Used <= Logger->BufferSize);
    Buffer->NextBuffer = NULL;
    Buffer->SavedOffset = Used;
    Buffer->Offset = Used;
    Buffer->State = EtwBufferStateFlush;
    Buffer->BufferFlag = ETW_BUFFER_FLAG_PROC_INDEX | (FlushMarker ? ETW_BUFFER_FLAG_FLUSH_MARKER : 0);
    RtlFillMemory((PUCHAR)Buffer + Used, Logger->BufferSize - Used, 0xFF);
}

static
VOID
EtwpWriteBuffer(
    _In_ PETWP_LOGGER Logger,
    _Inout_ PWMI_BUFFER_HEADER Buffer,
    _In_ BOOLEAN FlushMarker)
{
    IO_STATUS_BLOCK IoStatusBlock;
    LARGE_INTEGER Offset;
    NTSTATUS Status;
    BOOLEAN Delivered = FALSE;

    Buffer->TimeStamp.QuadPart = EtwpQueryClock(Logger);
    Buffer->SequenceNumber = ++Logger->SequenceNumber;
    EtwpSealBuffer(Logger, Buffer, FlushMarker);

    if (Logger->LogFileMode & EVENT_TRACE_REAL_TIME_MODE)
        Delivered = EtwpDeliverRealTime(Logger, Buffer);

    if (!Logger->LogFileHandle)
    {
        if (Logger->LogFileName.Length)
            Logger->LogBuffersLost++;
        else if (Delivered)
            Logger->BuffersWritten++;
        return;
    }

    if (Logger->LimitReached)
        return;

    if (Logger->FileLimit && Logger->FileOffset + Logger->BufferSize > Logger->FileLimit)
    {
        if (!(Logger->LogFileMode & EVENT_TRACE_FILE_MODE_CIRCULAR))
        {
            Logger->LimitReached = TRUE;
            KeSetEvent(&Logger->WakeEvent, IO_NO_INCREMENT, FALSE);
            return;
        }
        Logger->FileOffset = Logger->BufferSize;
    }

    Offset.QuadPart = Logger->FileOffset;
    Status = ZwWriteFile(Logger->LogFileHandle,
                         NULL,
                         NULL,
                         NULL,
                         &IoStatusBlock,
                         Buffer,
                         Logger->BufferSize,
                         &Offset,
                         NULL);
    if (!NT_SUCCESS(Status))
    {
        Logger->LogBuffersLost++;
        return;
    }

    Logger->FileOffset += Logger->BufferSize;
    Logger->BuffersWritten++;
}

static
NTSTATUS
EtwpWriteHeaderBuffer(
    _In_ PETWP_LOGGER Logger)
{
    IO_STATUS_BLOCK IoStatusBlock;
    LARGE_INTEGER Offset;

    EtwpSealBuffer(Logger, Logger->HeaderBuffer, TRUE);
    Offset.QuadPart = 0;
    return ZwWriteFile(Logger->LogFileHandle,
                       NULL,
                       NULL,
                       NULL,
                       &IoStatusBlock,
                       Logger->HeaderBuffer,
                       Logger->BufferSize,
                       &Offset,
                       NULL);
}

static
NTSTATUS
EtwpBuildHeaderBuffer(
    _In_ PETWP_LOGGER Logger)
{
    PWMI_BUFFER_HEADER Buffer;
    PSYSTEM_TRACE_HEADER SystemHeader;
    PTRACE_LOGFILE_HEADER LogHeader;
    LARGE_INTEGER Frequency;
    PUCHAR Strings;
    ULONG Size;

    Size = sizeof(SYSTEM_TRACE_HEADER) + sizeof(TRACE_LOGFILE_HEADER) +
           Logger->LoggerName.Length + sizeof(WCHAR) +
           Logger->LogFileName.Length + sizeof(WCHAR);
    if (Size > MAXUSHORT ||
        sizeof(WMI_BUFFER_HEADER) + ALIGN_UP_BY(Size, sizeof(ULONG64)) > Logger->BufferSize)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Buffer = Logger->HeaderBuffer;
    if (!Buffer)
    {
        Buffer = ExAllocatePoolWithTag(Logger->PoolType, Logger->BufferSize, ETWP_TAG);
        if (!Buffer)
            return STATUS_NO_MEMORY;
        Logger->HeaderBuffer = Buffer;
    }

    EtwpInitializeBuffer(Logger, Buffer, ETW_BUFFER_TYPE_HEADER);

    SystemHeader = (PSYSTEM_TRACE_HEADER)(Buffer + 1);
    RtlZeroMemory(SystemHeader, Size);
    SystemHeader->Marker = TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE | SYSTEM_TRACE_VERSION |
                           ((sizeof(PVOID) == sizeof(ULONG64) ? TRACE_HEADER_TYPE_SYSTEM64 :
                                                               TRACE_HEADER_TYPE_SYSTEM32) << 16);
    SystemHeader->Packet.Size = (USHORT)Size;
    SystemHeader->Packet.HookId = WMI_LOG_TYPE_HEADER;
    SystemHeader->ThreadId = HandleToUlong(PsGetCurrentThreadId());
    SystemHeader->ProcessId = HandleToUlong(PsGetCurrentProcessId());
    SystemHeader->SystemTime.QuadPart = EtwpQueryClock(Logger);

    LogHeader = (PTRACE_LOGFILE_HEADER)(SystemHeader + 1);
    LogHeader->BufferSize = Logger->BufferSize;
    LogHeader->VersionDetail.MajorVersion = (UCHAR)NtMajorVersion;
    LogHeader->VersionDetail.MinorVersion = (UCHAR)NtMinorVersion;
    LogHeader->VersionDetail.SubVersion = 1;
    LogHeader->VersionDetail.SubMinorVersion = 5;
    LogHeader->ProviderVersion = NtBuildNumber & 0xFFFF;
    LogHeader->NumberOfProcessors = Logger->StreamCount;
    LogHeader->TimerResolution = KeMaximumIncrement;
    LogHeader->MaximumFileSize = Logger->MaximumFileSize;
    LogHeader->LogFileMode = Logger->LogFileMode & ~EVENT_TRACE_PERSIST_ON_HYBRID_SHUTDOWN;
    LogHeader->BuffersWritten = 1;
    LogHeader->StartBuffers = 1;
    LogHeader->PointerSize = sizeof(PVOID);
    LogHeader->CpuSpeedInMHz = KeGetCurrentPrcb()->MHz;
    LogHeader->TimeZone = ExpTimeZoneInfo;
    LogHeader->BootTime = KeBootTime;
    KeQueryPerformanceCounter(&Frequency);
    LogHeader->PerfFreq = Frequency;
    LogHeader->StartTime = Logger->StartTime;
    LogHeader->ReservedFlags = Logger->ClockType;

    Strings = (PUCHAR)(LogHeader + 1);
    RtlCopyMemory(Strings, Logger->LoggerName.Buffer, Logger->LoggerName.Length);
    Strings += Logger->LoggerName.Length + sizeof(WCHAR);
    RtlCopyMemory(Strings, Logger->LogFileName.Buffer, Logger->LogFileName.Length);

    Buffer->CurrentOffset = sizeof(*Buffer) + ALIGN_UP_BY(Size, sizeof(ULONG64));
    return STATUS_SUCCESS;
}

static
VOID
EtwpFinishLogFile(
    _In_ PETWP_LOGGER Logger)
{
    PTRACE_LOGFILE_HEADER LogHeader;

    if (!Logger->LogFileHandle)
        return;

    LogHeader = (PTRACE_LOGFILE_HEADER)((PUCHAR)(Logger->HeaderBuffer + 1) + sizeof(SYSTEM_TRACE_HEADER));
    KeQuerySystemTime(&LogHeader->EndTime);
    LogHeader->BuffersWritten = Logger->BuffersWritten;
    LogHeader->EventsLost = Logger->EventsLost;
    LogHeader->BuffersLost = Logger->LogBuffersLost;
    EtwpWriteHeaderBuffer(Logger);

    ZwClose(Logger->LogFileHandle);
    Logger->LogFileHandle = NULL;
}

static
VOID
EtwpFlushBuffers(
    _In_ PETWP_LOGGER Logger,
    _In_ BOOLEAN IncludeCurrent)
{
    PWMI_BUFFER_HEADER Buffer, List;
    KIRQL OldIrql;
    ULONG Stream;

    KeWaitForSingleObject(&Logger->FileLock, Executive, KernelMode, FALSE, NULL);

    OldIrql = EtwpLockBuffers(Logger);
    for (Stream = 0; IncludeCurrent && Stream < Logger->StreamCount; Stream++)
    {
        if (Logger->CurrentBuffers[Stream] &&
            Logger->CurrentBuffers[Stream]->CurrentOffset > sizeof(WMI_BUFFER_HEADER))
        {
            EtwpQueueCurrentBuffer(Logger, Stream);
        }
    }
    List = Logger->FlushHead;
    Logger->FlushHead = NULL;
    Logger->FlushTail = NULL;
    EtwpUnlockBuffers(Logger, OldIrql);

    while (List)
    {
        Buffer = List;
        List = Buffer->NextBuffer;
        EtwpWaitForBufferWriters(Buffer);
        EtwpWriteBuffer(Logger, Buffer, IncludeCurrent && List == NULL);

        OldIrql = EtwpLockBuffers(Logger);
        Buffer->NextBuffer = Logger->FreeList;
        Logger->FreeList = Buffer;
        Logger->FreeBuffers++;
        EtwpUnlockBuffers(Logger, OldIrql);
    }

    KeReleaseMutex(&Logger->FileLock, FALSE);
}

static
BOOLEAN
EtwpUnlinkLogger(
    _In_ PETWP_LOGGER Logger)
{
    BOOLEAN Removed = FALSE;
    KIRQL OldIrql;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpLoggerRegistrationLock);
    OldIrql = EtwpLockSlot(Logger->LoggerId);
    if (EtwpLoggers[Logger->LoggerId] == Logger)
    {
        if (Logger->EnableFlags)
        {
            ASSERT(ReadAcquire(&EtwpKernelLoggerId) == Logger->LoggerId);
            WriteRelease(&EtwpKernelLoggerId, 0);
        }
        EtwpLoggers[Logger->LoggerId] = NULL;
        Removed = TRUE;
    }
    EtwpUnlockSlot(Logger->LoggerId, OldIrql);
    ExReleasePushLockExclusive(&EtwpLoggerRegistrationLock);
    KeLeaveCriticalRegion();

    return Removed;
}

static
VOID
NTAPI
EtwpLoggerThread(
    _In_ PVOID Context)
{
    PETWP_LOGGER Logger = Context;
    LARGE_INTEGER Timeout;
    PLARGE_INTEGER TimeoutPointer;
    BOOLEAN SelfStop = FALSE;
    ULONG FlushTimer;
    NTSTATUS Status;
    KIRQL OldIrql;

    for (;;)
    {
        FlushTimer = ReadULongNoFence(&Logger->FlushTimer);
        TimeoutPointer = NULL;
        if (FlushTimer)
        {
            Timeout.QuadPart = -(LONGLONG)FlushTimer * 10000000;
            TimeoutPointer = &Timeout;
        }

        Status = KeWaitForSingleObject(&Logger->WakeEvent, Executive, KernelMode, FALSE, TimeoutPointer);
        if (ReadBooleanNoFence(&Logger->StopRequested))
            break;

        EtwpFlushBuffers(Logger, Status == STATUS_TIMEOUT);

        if (ReadBooleanNoFence(&Logger->LimitReached) && EtwpUnlinkLogger(Logger))
        {
            OldIrql = EtwpLockBuffers(Logger);
            Logger->StopRequested = TRUE;
            EtwpUnlockBuffers(Logger, OldIrql);
            SelfStop = TRUE;
            break;
        }
    }

    EtwpFlushBuffers(Logger, TRUE);

    KeWaitForSingleObject(&Logger->FileLock, Executive, KernelMode, FALSE, NULL);
    EtwpFinishLogFile(Logger);
    KeReleaseMutex(&Logger->FileLock, FALSE);

    EtwpEndRealTime(Logger);

    if (SelfStop)
        EtwpDereferenceLogger(Logger);

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
ULONGLONG
EtwpFileLimit(
    _In_ ULONG LogFileMode,
    _In_ ULONG MaximumFileSize)
{
    if (LogFileMode & EVENT_TRACE_USE_KBYTES_FOR_SIZE)
        return (ULONGLONG)MaximumFileSize << 10;

    return (ULONGLONG)MaximumFileSize << 20;
}

static
NTSTATUS
EtwpOpenLogFile(
    _In_ PCUNICODE_STRING DosName,
    _In_ ULONG LogFileMode,
    _In_ ULONG MaximumFileSize,
    _Out_ PHANDLE FileHandle)
{
    static const UNICODE_STRING DosPrefix = RTL_CONSTANT_STRING(L"\\??\\");
    static const UNICODE_STRING UncPrefix = RTL_CONSTANT_STRING(L"\\??\\UNC");
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    LARGE_INTEGER AllocationSize;
    UNICODE_STRING NtName, Remainder;
    PCUNICODE_STRING Prefix = &DosPrefix;
    NTSTATUS Status;

    Remainder = *DosName;
    if (Remainder.Length >= 2 * sizeof(WCHAR) &&
        Remainder.Buffer[0] == L'\\' &&
        Remainder.Buffer[1] == L'\\')
    {
        Prefix = &UncPrefix;
        Remainder.Buffer++;
        Remainder.Length -= sizeof(WCHAR);
    }

    NtName.Length = 0;
    NtName.MaximumLength = Prefix->Length + Remainder.Length + sizeof(WCHAR);
    NtName.Buffer = ExAllocatePoolWithTag(PagedPool, NtName.MaximumLength, ETWP_TAG);
    if (!NtName.Buffer)
        return STATUS_NO_MEMORY;
    RtlAppendUnicodeStringToString(&NtName, Prefix);
    RtlAppendUnicodeStringToString(&NtName, &Remainder);

    InitializeObjectAttributes(&ObjectAttributes,
                               &NtName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE | OBJ_FORCE_ACCESS_CHECK,
                               NULL,
                               NULL);
    AllocationSize.QuadPart = EtwpFileLimit(LogFileMode, MaximumFileSize);
    Status = IoCreateFile(FileHandle,
                          FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          (LogFileMode & EVENT_TRACE_FILE_MODE_PREALLOCATE) ? &AllocationSize : NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ,
                          FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
                          NULL,
                          0,
                          CreateFileTypeNone,
                          NULL,
                          IO_NO_PARAMETER_CHECKING | IO_FORCE_ACCESS_CHECK);
    ExFreePoolWithTag(NtName.Buffer, ETWP_TAG);

    return Status;
}

static
NTSTATUS
EtwpDuplicateString(
    _In_ PCUNICODE_STRING Source,
    _Out_ PUNICODE_STRING Destination)
{
    Destination->Length = Source->Length;
    Destination->MaximumLength = Source->Length + sizeof(WCHAR);
    Destination->Buffer = ExAllocatePoolWithTag(PagedPool, Destination->MaximumLength, ETWP_TAG);
    if (!Destination->Buffer)
        return STATUS_NO_MEMORY;

    RtlCopyMemory(Destination->Buffer, Source->Buffer, Source->Length);
    Destination->Buffer[Source->Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

static
NTSTATUS
EtwpStartLogger(
    _In_ PWMI_LOGGER_INFORMATION Info,
    _In_ PCUNICODE_STRING LoggerName,
    _In_ PCUNICODE_STRING LogFileName,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PETWP_LOGGER *OutLogger)
{
    static const UNICODE_STRING KernelLoggerName = RTL_CONSTANT_STRING(KERNEL_LOGGER_NAMEW);
    static const GUID NullGuid = { 0 };
    OBJECT_ATTRIBUTES ObjectAttributes;
    PWMI_BUFFER_HEADER Buffer;
    PETWP_LOGGER Logger;
    HANDLE ThreadHandle;
    CLIENT_ID ClientId;
    ULONG Mode = Info->LogFileMode;
    BOOLEAN KernelLogger = IsEqualGUID(&Info->Wnode.Guid, &SystemTraceControlGuid);
    ULONG MinimumBuffers, i, Slot;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (!LoggerName->Length)
        return STATUS_OBJECT_NAME_INVALID;
    if ((Mode & EVENT_TRACE_FILE_MODE_SEQUENTIAL) && (Mode & EVENT_TRACE_FILE_MODE_CIRCULAR))
        return STATUS_INVALID_PARAMETER;
    if ((Mode & (EVENT_TRACE_FILE_MODE_CIRCULAR | EVENT_TRACE_FILE_MODE_NEWFILE | EVENT_TRACE_FILE_MODE_PREALLOCATE)) &&
        !Info->MaximumFileSize)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if ((Mode & EVENT_TRACE_BUFFERING_MODE) && LogFileName->Length)
        return STATUS_INVALID_PARAMETER;
    if (!(Mode & (EVENT_TRACE_REAL_TIME_MODE | EVENT_TRACE_BUFFERING_MODE)) && !LogFileName->Length)
        return STATUS_OBJECT_PATH_INVALID;
    if (KernelLogger != RtlEqualUnicodeString(LoggerName, &KernelLoggerName, TRUE))
        return STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(EtwpFindLoggerByName(LoggerName, &i)))
        return STATUS_OBJECT_NAME_COLLISION;
    Status = EtwpCheckControlAccess(PreviousMode, KernelLogger);
    if (!NT_SUCCESS(Status))
        return Status;
    if (KernelLogger)
    {
        if (!(Mode & EVENT_TRACE_FILE_MODE_CIRCULAR) ||
            (Mode & (EVENT_TRACE_REAL_TIME_MODE | EVENT_TRACE_USE_PAGED_MEMORY)) ||
            !Info->EnableFlags || (Info->EnableFlags & ~ETWP_KERNEL_FLAGS))
            return STATUS_NOT_SUPPORTED;
        Mode &= ~EVENT_TRACE_SYSTEM_LOGGER_MODE;
    }
    if (Mode & ETWP_UNSUPPORTED_MODES)
    {
        return STATUS_NOT_SUPPORTED;
    }

    Logger = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Logger), ETWP_TAG);
    if (!Logger)
        return STATUS_NO_MEMORY;
    RtlZeroMemory(Logger, sizeof(*Logger));
    Logger->ReferenceCount = 2;
    KeInitializeEvent(&Logger->WakeEvent, SynchronizationEvent, FALSE);
    KeInitializeDpc(&Logger->WakeDpc, EtwpWakeLoggerDpc, Logger);
    KeInitializeMutex(&Logger->FileLock, 0);
    KeInitializeSpinLock(&Logger->BufferSpinLock);
    KeInitializeGuardedMutex(&Logger->BufferMutex);
    KeInitializeGuardedMutex(&Logger->ConsumerLock);
    InitializeListHead(&Logger->Consumers);
    InitializeListHead(&Logger->Backlog);

    Mode &= ETWP_LOGGER_MODE_MASK;
    if (KernelLogger)
    {
        Mode |= EVENT_TRACE_SYSTEM_LOGGER_MODE | EVENT_TRACE_SECURE_MODE | EVENT_TRACE_STOP_ON_HYBRID_SHUTDOWN;
        Logger->EnableFlags = Info->EnableFlags;
    }
    if (!(Mode & EVENT_TRACE_STOP_ON_HYBRID_SHUTDOWN))
        Mode |= EVENT_TRACE_PERSIST_ON_HYBRID_SHUTDOWN;
    Logger->LogFileMode = Mode;
    Logger->PoolType = (Mode & EVENT_TRACE_USE_PAGED_MEMORY) ? PagedPool : NonPagedPoolNx;

    Logger->BufferSizeKb = Info->BufferSize ? Info->BufferSize : ETWP_DEFAULT_BUFFER_SIZE;
    if (Logger->BufferSizeKb > ETWP_MAX_BUFFER_SIZE)
        Logger->BufferSizeKb = ETWP_MAX_BUFFER_SIZE;
    Logger->BufferSize = Logger->BufferSizeKb << 10;

    Logger->StreamCount = (Mode & EVENT_TRACE_NO_PER_PROCESSOR_BUFFERING) ? 1 : KeProcessorCount;
    ASSERT(Logger->StreamCount != 0 && Logger->StreamCount <= MAXUSHORT + 1);
    MinimumBuffers = 2 * Logger->StreamCount;
    Logger->MinimumBuffers = max(Info->MinimumBuffers, MinimumBuffers);
    Logger->MaximumBuffers = Info->MaximumBuffers ? Info->MaximumBuffers : MinimumBuffers + ETWP_EXTRA_BUFFERS;
    if (Logger->MaximumBuffers < Logger->MinimumBuffers)
        Logger->MaximumBuffers = Logger->MinimumBuffers;

    Logger->MaximumFileSize = Info->MaximumFileSize;
    if (Mode & (EVENT_TRACE_FILE_MODE_SEQUENTIAL | EVENT_TRACE_FILE_MODE_CIRCULAR))
        Logger->FileLimit = EtwpFileLimit(Mode, Info->MaximumFileSize);
    Logger->FlushTimer = Info->FlushTimer;
    if (!Logger->FlushTimer && (Mode & EVENT_TRACE_REAL_TIME_MODE))
        Logger->FlushTimer = 1;
    Logger->ClockType = EVENT_TRACE_CLOCK_PERFCOUNTER;
    if (Info->Wnode.ClientContext == EVENT_TRACE_CLOCK_SYSTEMTIME ||
        Info->Wnode.ClientContext == EVENT_TRACE_CLOCK_CPUCYCLE)
    {
        Logger->ClockType = Info->Wnode.ClientContext;
    }
    Logger->InstanceGuid = Info->Wnode.Guid;
    KeQuerySystemTime(&Logger->StartTime);
    Logger->StartClock.QuadPart = EtwpQueryClock(Logger);

    Status = STATUS_SUCCESS;
    if (IsEqualGUID(&Logger->InstanceGuid, &NullGuid))
        Status = ExUuidCreate(&Logger->InstanceGuid);
    if (NT_SUCCESS(Status))
        Status = EtwpDuplicateString(LoggerName, &Logger->LoggerName);
    if (NT_SUCCESS(Status))
        Status = EtwpDuplicateString(LogFileName, &Logger->LogFileName);

    if (NT_SUCCESS(Status) &&
        (ULONGLONG)Logger->MinimumBuffers * Logger->BufferSize > (ULONGLONG)MmNumberOfPhysicalPages * PAGE_SIZE)
    {
        Status = STATUS_NO_MEMORY;
    }
    if (NT_SUCCESS(Status))
    {
        Logger->CurrentBuffers = ExAllocatePoolZero(NonPagedPoolNx,
                                                    Logger->StreamCount * sizeof(*Logger->CurrentBuffers),
                                                    ETWP_TAG);
        if (!Logger->CurrentBuffers)
            Status = STATUS_NO_MEMORY;
    }

    for (i = 0; NT_SUCCESS(Status) && i < Logger->MinimumBuffers; i++)
    {
        Buffer = ExAllocatePoolWithTag(Logger->PoolType, Logger->BufferSize, ETWP_TAG);
        if (!Buffer)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
        Buffer->NextBuffer = Logger->FreeList;
        Logger->FreeList = Buffer;
        Logger->NumberOfBuffers++;
        Logger->FreeBuffers++;
    }

    if (!NT_SUCCESS(Status))
    {
        Logger->ReferenceCount = 1;
        EtwpDereferenceLogger(Logger);
        return Status;
    }

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&EtwpLoggerRegistrationLock);

    Slot = 0;
    for (i = ETWP_FIRST_LOGGER_ID; i < MAXLOGGERS; i++)
    {
        if (!EtwpLoggers[i])
        {
            if (!Slot)
                Slot = i;
            continue;
        }
        if (RtlEqualUnicodeString(&EtwpLoggers[i]->LoggerName, LoggerName, TRUE) ||
            IsEqualGUID(&EtwpLoggers[i]->InstanceGuid, &Logger->InstanceGuid))
        {
            Status = STATUS_OBJECT_NAME_COLLISION;
            break;
        }
    }
    if (NT_SUCCESS(Status) && !Slot)
        Status = STATUS_INSUFFICIENT_RESOURCES;

    if (NT_SUCCESS(Status))
    {
        Logger->LoggerId = (USHORT)Slot;
        Status = EtwpBuildHeaderBuffer(Logger);
    }

    if (NT_SUCCESS(Status) && LogFileName->Length)
    {
        Status = EtwpOpenLogFile(LogFileName, Mode, Logger->MaximumFileSize, &Logger->LogFileHandle);
        if (NT_SUCCESS(Status))
            Status = EtwpWriteHeaderBuffer(Logger);
        if (NT_SUCCESS(Status))
        {
            Logger->FileOffset = Logger->BufferSize;
            Logger->BuffersWritten = 1;
        }
    }

    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
        Status = PsCreateSystemThread(&ThreadHandle,
                                      THREAD_ALL_ACCESS,
                                      &ObjectAttributes,
                                      NULL,
                                      &ClientId,
                                      EtwpLoggerThread,
                                      Logger);
        if (NT_SUCCESS(Status))
        {
            ObReferenceObjectByHandle(ThreadHandle,
                                      THREAD_ALL_ACCESS,
                                      PsThreadType,
                                      KernelMode,
                                      (PVOID*)&Logger->LoggerThread,
                                      NULL);
            ZwClose(ThreadHandle);
            Logger->LoggerThreadId = ClientId.UniqueThread;
            OldIrql = EtwpLockSlot((USHORT)Slot);
            EtwpLoggers[Slot] = Logger;
            if (KernelLogger)
            {
                ASSERT(!ReadAcquire(&EtwpKernelLoggerId));
                ASSERT(Logger->PoolType != PagedPool);
                InterlockedIncrement(&EtwpKernelGeneration);
                WriteRelease(&EtwpKernelLoggerId, (LONG)Slot);
            }
            EtwpUnlockSlot((USHORT)Slot, OldIrql);
        }
    }

    ExReleasePushLockExclusive(&EtwpLoggerRegistrationLock);
    KeLeaveCriticalRegion();

    if (!NT_SUCCESS(Status))
    {
        Logger->ReferenceCount = 1;
        EtwpDereferenceLogger(Logger);
        return Status;
    }

    *OutLogger = Logger;
    return STATUS_SUCCESS;
}

static
NTSTATUS
EtwpStopLogger(
    _In_ PETWP_LOGGER Logger)
{
    KIRQL OldIrql;

    if (!EtwpUnlinkLogger(Logger))
        return STATUS_WMI_INSTANCE_NOT_FOUND;
    EtwpLoggerStopped(Logger->LoggerId);

    OldIrql = EtwpLockBuffers(Logger);
    Logger->StopRequested = TRUE;
    EtwpUnlockBuffers(Logger, OldIrql);

    KeSetEvent(&Logger->WakeEvent, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(Logger->LoggerThread, Executive, KernelMode, FALSE, NULL);

    EtwpDereferenceLogger(Logger);
    return STATUS_SUCCESS;
}

VOID
NTAPI
EtwpShutdownLoggers(VOID)
{
    PETWP_LOGGER Logger;
    USHORT LoggerId;

    for (LoggerId = ETWP_FIRST_LOGGER_ID; LoggerId < MAXLOGGERS; LoggerId++)
    {
        Logger = EtwpReferenceLoggerById(LoggerId);
        if (!Logger)
            continue;

        EtwpStopLogger(Logger);
        EtwpDereferenceLogger(Logger);
    }
}

static
NTSTATUS
EtwpUpdateLogger(
    _In_ PETWP_LOGGER Logger,
    _In_ PWMI_LOGGER_INFORMATION Info,
    _In_ PCUNICODE_STRING LogFileName)
{
    UNICODE_STRING NewName, OldName;
    HANDLE FileHandle;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    if (LogFileName->Length)
    {
        Status = EtwpDuplicateString(LogFileName, &NewName);
        if (!NT_SUCCESS(Status))
            return Status;

        Status = EtwpOpenLogFile(LogFileName, Logger->LogFileMode, Logger->MaximumFileSize, &FileHandle);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(NewName.Buffer, ETWP_TAG);
            return Status;
        }

        EtwpFlushBuffers(Logger, TRUE);

        KeWaitForSingleObject(&Logger->FileLock, Executive, KernelMode, FALSE, NULL);
        if (Logger->StopRequested)
        {
            KeReleaseMutex(&Logger->FileLock, FALSE);
            ZwClose(FileHandle);
            ExFreePoolWithTag(NewName.Buffer, ETWP_TAG);
            return STATUS_WMI_INSTANCE_NOT_FOUND;
        }
        EtwpFinishLogFile(Logger);
        OldName = Logger->LogFileName;
        Logger->LogFileName = NewName;
        Status = EtwpBuildHeaderBuffer(Logger);
        if (NT_SUCCESS(Status))
        {
            Logger->LogFileHandle = FileHandle;
            Status = EtwpWriteHeaderBuffer(Logger);
        }
        if (NT_SUCCESS(Status))
        {
            Logger->FileOffset = Logger->BufferSize;
            Logger->BuffersWritten = 1;
            ExFreePoolWithTag(OldName.Buffer, ETWP_TAG);
        }
        else
        {
            Logger->LogFileHandle = NULL;
            Logger->LogFileName = OldName;
            ZwClose(FileHandle);
            ExFreePoolWithTag(NewName.Buffer, ETWP_TAG);
        }
        KeReleaseMutex(&Logger->FileLock, FALSE);

        if (!NT_SUCCESS(Status))
            return Status;
    }

    OldIrql = EtwpLockBuffers(Logger);
    if (Info->MaximumBuffers >= Logger->MinimumBuffers)
        Logger->MaximumBuffers = Info->MaximumBuffers;
    Logger->LogFileMode = (Logger->LogFileMode & ~EVENT_TRACE_REAL_TIME_MODE) |
                          (Info->LogFileMode & EVENT_TRACE_REAL_TIME_MODE);
    if (Info->FlushTimer)
        Logger->FlushTimer = Info->FlushTimer;
    EtwpUnlockBuffers(Logger, OldIrql);

    KeSetEvent(&Logger->WakeEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static
VOID
EtwpQueryLogger(
    _In_ PETWP_LOGGER Logger,
    _Inout_ PWMI_LOGGER_INFORMATION Info)
{
    KIRQL OldIrql;

    KeWaitForSingleObject(&Logger->FileLock, Executive, KernelMode, FALSE, NULL);
    OldIrql = EtwpLockBuffers(Logger);

    Info->Wnode.ProviderId = 0;
    Info->Wnode.HistoricalContext = Logger->LoggerId;
    Info->Wnode.TimeStamp.QuadPart = 0;
    Info->Wnode.Guid = Logger->InstanceGuid;
    Info->Wnode.ClientContext = Logger->ClockType;
    Info->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    Info->BufferSize = Logger->BufferSizeKb;
    Info->MinimumBuffers = Logger->MinimumBuffers;
    Info->MaximumBuffers = Logger->MaximumBuffers;
    Info->MaximumFileSize = Logger->MaximumFileSize;
    Info->LogFileMode = Logger->LogFileMode;
    Info->FlushTimer = Logger->FlushTimer;
    Info->EnableFlags = Logger->StopRequested ? 0 : Logger->EnableFlags;
    Info->AgeLimit = 0;
    Info->LogFileHandle64 = 0;
    Info->NumberOfBuffers = Logger->NumberOfBuffers;
    Info->FreeBuffers = Logger->FreeBuffers;
    Info->EventsLost = Logger->EventsLost;
    Info->BuffersWritten = Logger->BuffersWritten;
    Info->LogBuffersLost = Logger->LogBuffersLost;
    Info->RealTimeBuffersLost = Logger->RealTimeBuffersLost;
    Info->LoggerThreadId64 = (ULONG_PTR)Logger->LoggerThreadId;
    Info->RealTimeConsumerCount = 0;

    EtwpUnlockBuffers(Logger, OldIrql);
    KeReleaseMutex(&Logger->FileLock, FALSE);
}

/* The handle a session's events are written through names it by its logger identifier */
TRACEHANDLE
EtwpTraceHandleFromLoggerId(
    _In_ ULONG LoggerId)
{
    return (TRACEHANDLE)LoggerId;
}

ULONG
EtwpLoggerIdFromTraceHandle(
    _In_ TRACEHANDLE TraceHandle)
{
    return (USHORT)TraceHandle;
}

NTSTATUS
EtwpQueryLoggerById(
    _In_ ULONG LoggerId,
    _Out_opt_ PWMI_LOGGER_INFORMATION Information,
    _Out_opt_ PULONG EventsLogged)
{
    WMI_LOGGER_INFORMATION Snapshot;
    PETWP_LOGGER Logger;

    PAGED_CODE();

    if (LoggerId >= MAXLOGGERS)
        return STATUS_WMI_INSTANCE_NOT_FOUND;

    Logger = EtwpReferenceLoggerById((USHORT)LoggerId);
    if (!Logger)
        return STATUS_WMI_INSTANCE_NOT_FOUND;

    if (Information)
    {
        RtlZeroMemory(&Snapshot, sizeof(Snapshot));
        EtwpQueryLogger(Logger, &Snapshot);
        *Information = Snapshot;
    }
    if (EventsLogged)
        *EventsLogged = ReadULongNoFence(&Logger->EventsLogged);

    EtwpDereferenceLogger(Logger);
    return STATUS_SUCCESS;
}

NTSTATUS
EtwpFindLoggerByName(
    _In_ PCUNICODE_STRING LoggerName,
    _Out_ PULONG LoggerId)
{
    PETWP_LOGGER Logger;

    PAGED_CODE();

    Logger = EtwpReferenceLoggerByName(LoggerName);
    if (!Logger)
        return STATUS_WMI_INSTANCE_NOT_FOUND;

    *LoggerId = Logger->LoggerId;
    EtwpDereferenceLogger(Logger);
    return STATUS_SUCCESS;
}

/* Lists the running sessions, as many as fit, and says how many there are */
ULONG
EtwpEnumerateLoggers(
    _Out_writes_to_(Count, return) PULONG LoggerIds,
    _In_ ULONG Count)
{
    ULONG Found = 0, i;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&EtwpLoggerRegistrationLock);
    for (i = ETWP_FIRST_LOGGER_ID; i < MAXLOGGERS; i++)
    {
        if (!EtwpLoggers[i])
            continue;
        if (Found < Count)
            LoggerIds[Found] = i;
        Found++;
    }
    ExReleasePushLockShared(&EtwpLoggerRegistrationLock);
    KeLeaveCriticalRegion();

    return Found;
}

static
NTSTATUS
EtwpCaptureString(
    _In_ PUNICODE_STRING64 Source,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PUNICODE_STRING Destination)
{
    PVOID UserBuffer = (PVOID)(ULONG_PTR)Source->Buffer;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlInitEmptyUnicodeString(Destination, NULL, 0);
    if (!Source->Length || !UserBuffer)
        return STATUS_SUCCESS;
    if (Source->Length > ETWP_MAX_NAME_LENGTH || (Source->Length & 1))
        return STATUS_INVALID_PARAMETER;

    Destination->MaximumLength = Source->Length + sizeof(WCHAR);
    Destination->Buffer = ExAllocatePoolWithTag(PagedPool, Destination->MaximumLength, ETWP_TAG);
    if (!Destination->Buffer)
        return STATUS_NO_MEMORY;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(UserBuffer, Source->Length, sizeof(WCHAR));
        RtlCopyMemory(Destination->Buffer, UserBuffer, Source->Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Destination->Buffer, ETWP_TAG);
        RtlInitEmptyUnicodeString(Destination, NULL, 0);
        return Status;
    }

    Destination->Length = Source->Length;
    Destination->Buffer[Source->Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

static
VOID
EtwpReturnString(
    _In_ PCUNICODE_STRING Source,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Inout_ PUNICODE_STRING64 Destination)
{
    PVOID UserBuffer = (PVOID)(ULONG_PTR)Destination->Buffer;

    Destination->Length = Source->Length;
    if (!UserBuffer || Destination->MaximumLength < Source->Length + sizeof(WCHAR))
        return;

    if (PreviousMode != KernelMode)
        ProbeForWrite(UserBuffer, Source->Length + sizeof(WCHAR), sizeof(WCHAR));
    RtlCopyMemory(UserBuffer, Source->Buffer, Source->Length);
    *(PWCHAR)((PUCHAR)UserBuffer + Source->Length) = UNICODE_NULL;
}

/* Copies an event's data behind its header, piece by piece where it came as MOF pointers */
static
NTSTATUS
EtwpCopyEventData(
    _Out_writes_bytes_(Length) PUCHAR Destination,
    _In_ ULONG Length,
    _In_ BOOLEAN UseMofPointers,
    _In_reads_(FieldCount) const MOF_FIELD *MofFields,
    _In_ ULONG FieldCount,
    _In_ PVOID Fields,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    _SEH2_TRY
    {
        if (UseMofPointers)
        {
            for (i = 0; i < FieldCount; i++)
            {
                if (!MofFields[i].Length)
                    continue;
                if (PreviousMode != KernelMode)
                    ProbeForRead((PVOID)(ULONG_PTR)MofFields[i].DataPtr, MofFields[i].Length, sizeof(UCHAR));
                RtlCopyMemory(Destination, (PVOID)(ULONG_PTR)MofFields[i].DataPtr, MofFields[i].Length);
                Destination += MofFields[i].Length;
            }
        }
        else
        {
            RtlCopyMemory(Destination, (PUCHAR)Fields + sizeof(EVENT_TRACE_HEADER), Length);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
EtwpTraceClassicEvent(
    _In_opt_ HANDLE TraceHandle,
    _In_ ULONG FieldSize,
    _In_ PVOID Fields,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    MOF_FIELD MofFields[MAX_MOF_FIELDS];
    EVENT_TRACE_HEADER Header;
    PEVENT_TRACE_HEADER Record = NULL;
    PWMI_BUFFER_HEADER Buffer = NULL;
    LARGE_INTEGER TimeStamp;
    PETWP_LOGGER Logger;
    PETHREAD Thread = PsGetCurrentThread();
    ULONG FieldCount = 0, Total = FieldSize, DataLength, Reserved, i;
    BOOLEAN UseMofPointers = FALSE;
    BOOLEAN Narrow;
    PUCHAR Captured = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Fields || FieldSize < sizeof(EVENT_TRACE_HEADER) || FieldSize > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(Fields, FieldSize, sizeof(UCHAR));
        RtlCopyMemory(&Header, Fields, sizeof(Header));

        if (Header.Flags & WNODE_FLAG_USE_GUID_PTR)
        {
            if (PreviousMode != KernelMode)
                ProbeForRead((PVOID)(ULONG_PTR)Header.GuidPtr, sizeof(GUID), sizeof(UCHAR));
            RtlCopyMemory(&Header.Guid, (PVOID)(ULONG_PTR)Header.GuidPtr, sizeof(GUID));
        }

        if (Header.Flags & WNODE_FLAG_USE_MOF_PTR)
        {
            UseMofPointers = TRUE;
            FieldCount = (FieldSize - sizeof(Header)) / sizeof(MOF_FIELD);
            if (FieldCount > MAX_MOF_FIELDS)
            {
                Status = STATUS_ARRAY_BOUNDS_EXCEEDED;
            }
            else
            {
                RtlCopyMemory(MofFields, (PUCHAR)Fields + sizeof(Header), FieldCount * sizeof(MOF_FIELD));
                Total = sizeof(Header);
                for (i = 0; i < FieldCount; i++)
                {
                    if (MofFields[i].Length > MAXUSHORT)
                    {
                        Status = STATUS_BUFFER_OVERFLOW;
                        break;
                    }
                    Total += MofFields[i].Length;
                }
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    Reserved = ALIGN_UP_BY(Total, sizeof(ULONG64));
    if (NT_SUCCESS(Status) && Reserved > MAXUSHORT)
        Status = STATUS_BUFFER_OVERFLOW;
    if (!NT_SUCCESS(Status))
        return Status;

    DataLength = Total - sizeof(Header);

    /* A caller in user mode has its data taken in first, so that a fault leaves no record half written */
    if (PreviousMode != KernelMode && DataLength)
    {
        Captured = ExAllocatePoolWithTag(PagedPool, DataLength, ETWP_TAG);
        if (!Captured)
            return STATUS_NO_MEMORY;

        Status = EtwpCopyEventData(Captured, DataLength, UseMofPointers, MofFields, FieldCount, Fields, PreviousMode);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Captured, ETWP_TAG);
            return Status;
        }
    }

    Logger = EtwpEnterLogger((USHORT)(ULONG_PTR)TraceHandle);
    if (!Logger)
    {
        if (Captured)
            ExFreePoolWithTag(Captured, ETWP_TAG);
        return STATUS_INVALID_HANDLE;
    }

    if (Reserved > Logger->BufferSize - sizeof(WMI_BUFFER_HEADER))
    {
        Status = STATUS_BUFFER_OVERFLOW;
    }
    else if (Logger->PoolType == PagedPool && KeGetCurrentIrql() > APC_LEVEL)
    {
        InterlockedIncrement((PLONG)&Logger->EventsLost);
        Status = STATUS_NO_MEMORY;
    }
    else
    {
        Status = EtwpReserveRecord(Logger, Reserved, &Buffer, (PUCHAR *)&Record, &TimeStamp);
    }

    if (NT_SUCCESS(Status))
    {
        if (Captured)
            RtlCopyMemory(Record + 1, Captured, DataLength);
        else
            Status = EtwpCopyEventData((PUCHAR)(Record + 1), DataLength, UseMofPointers, MofFields, FieldCount, Fields, KernelMode);
        if (!NT_SUCCESS(Status))
            RtlZeroMemory(Record + 1, DataLength);

        Narrow = (sizeof(PVOID) == sizeof(ULONG)) ||
                 (PreviousMode != KernelMode && PsGetCurrentProcessWow64Process() != NULL);

        RtlZeroMemory(Record, sizeof(*Record));
        Record->Size = (USHORT)Reserved;
        Record->HeaderType = Narrow ? TRACE_HEADER_TYPE_FULL_HEADER32 : TRACE_HEADER_TYPE_FULL_HEADER64;
        Record->MarkerFlags = (TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE) >> 24;
        Record->Class = Header.Class;
        Record->ThreadId = HandleToUlong(PsGetCurrentThreadId());
        Record->ProcessId = HandleToUlong(PsGetCurrentProcessId());
        /* TODO: keep the caller's time stamp when WNODE_FLAG_USE_TIMESTAMP asks for it */
        Record->TimeStamp = TimeStamp;
        Record->Guid = Header.Guid;
        Record->KernelTime = Thread->Tcb.KernelTime;
        Record->UserTime = Thread->Tcb.UserTime;
        RtlZeroMemory((PUCHAR)Record + Total, Reserved - Total);

        if (NT_SUCCESS(Status))
            InterlockedIncrement((PLONG)&Logger->EventsLogged);

        InterlockedDecrement(&Buffer->ReferenceCount);
    }

    EtwpLeaveLogger(Logger);
    if (Captured)
        ExFreePoolWithTag(Captured, ETWP_TAG);

    return Status;
}

NTSTATUS
EtwpTraceEventRecord(
    _In_opt_ HANDLE TraceHandle,
    _In_ ULONG InfoSize,
    _In_ PVOID Info,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    ETW_EVENT_WRITE_INFO Header;
    ETW_EVENT_DATA Data[ETW_EVENT_WRITE_MAX_DATA];
    PETW_EVENT_HEADER_RECORD Record = NULL;
    PETW_EVENT_EXTENDED_ITEM Item;
    PWMI_BUFFER_HEADER Buffer = NULL;
    LARGE_INTEGER TimeStamp;
    PETWP_LOGGER Logger;
    PUCHAR Captured = NULL, Destination;
    ULONG DataLength = 0, ExtendedLength, Total, Reserved, i;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Info || InfoSize < FIELD_OFFSET(ETW_EVENT_WRITE_INFO, Data))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(Info, InfoSize, sizeof(ULONG));
        RtlCopyMemory(&Header, Info, FIELD_OFFSET(ETW_EVENT_WRITE_INFO, Data));
        if (Header.DataCount > ETW_EVENT_WRITE_MAX_DATA ||
            InfoSize != FIELD_OFFSET(ETW_EVENT_WRITE_INFO, Data) + Header.DataCount * sizeof(ETW_EVENT_DATA))
        {
            Status = STATUS_INVALID_PARAMETER;
        }
        else
        {
            RtlCopyMemory(Data, ((PETW_EVENT_WRITE_INFO)Info)->Data, Header.DataCount * sizeof(ETW_EVENT_DATA));
            for (i = 0; i < Header.DataCount; i++)
            {
                if (Data[i].Size > MAXUSHORT || (Data[i].Size && !Data[i].Ptr))
                {
                    Status = STATUS_INVALID_PARAMETER;
                    break;
                }
                DataLength += Data[i].Size;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    ExtendedLength = (Header.Flags & ETW_EVENT_WRITE_RELATED_ACTIVITY) ? sizeof(ETW_EVENT_EXTENDED_ITEM) + sizeof(GUID) : 0;
    Total = sizeof(ETW_EVENT_HEADER_RECORD) + ExtendedLength + DataLength;
    Reserved = ALIGN_UP_BY(Total, sizeof(ULONG64));
    if (DataLength > MAXUSHORT || Reserved > MAXUSHORT)
        return STATUS_INTEGER_OVERFLOW;

    if (PreviousMode != KernelMode && DataLength)
    {
        Captured = ExAllocatePoolWithTag(PagedPool, DataLength, ETWP_TAG);
        if (!Captured)
            return STATUS_NO_MEMORY;
        Destination = Captured;
        _SEH2_TRY
        {
            for (i = 0; i < Header.DataCount; i++)
            {
                if (!Data[i].Size)
                    continue;
                if (PreviousMode != KernelMode)
                    ProbeForRead((PVOID)(ULONG_PTR)Data[i].Ptr, Data[i].Size, sizeof(UCHAR));
                RtlCopyMemory(Destination, (PVOID)(ULONG_PTR)Data[i].Ptr, Data[i].Size);
                Destination += Data[i].Size;
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Captured, ETWP_TAG);
            return Status;
        }
        ASSERT(Destination == Captured + DataLength);
    }

    Logger = EtwpEnterLogger((USHORT)(ULONG_PTR)TraceHandle);
    if (!Logger)
    {
        if (Captured)
            ExFreePoolWithTag(Captured, ETWP_TAG);
        return STATUS_INVALID_HANDLE;
    }

    if (Reserved > Logger->BufferSize - sizeof(WMI_BUFFER_HEADER))
    {
        Status = STATUS_BUFFER_OVERFLOW;
    }
    else if (Logger->PoolType == PagedPool && KeGetCurrentIrql() > APC_LEVEL)
    {
        InterlockedIncrement((PLONG)&Logger->EventsLost);
        Status = STATUS_NO_MEMORY;
    }
    else
    {
        Status = EtwpReserveRecord(Logger, Reserved, &Buffer, (PUCHAR *)&Record, &TimeStamp);
    }

    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(Record, Reserved);
        Record->Size = (USHORT)Total;
        Record->HeaderType = ((Header.Flags & ETW_EVENT_WRITE_NARROW) || sizeof(PVOID) == sizeof(ULONG)) ?
                             TRACE_HEADER_TYPE_EVENT_HEADER32 : TRACE_HEADER_TYPE_EVENT_HEADER64;
        Record->MarkerFlags = (TRACE_HEADER_FLAG | TRACE_HEADER_EVENT_TRACE) >> 24;
        Record->Flags = (ExtendedLength ? ETW_EVENT_FLAG_EXTENDED_INFO : 0) |
                        ((Header.Flags & ETW_EVENT_WRITE_STRING_ONLY) ? ETW_EVENT_FLAG_STRING_ONLY : 0);
        Record->ThreadId = HandleToUlong(PsGetCurrentThreadId());
        Record->ProcessId = HandleToUlong(PsGetCurrentProcessId());
        Record->TimeStamp = TimeStamp;
        Record->ProviderId = Header.ProviderId;
        Record->Descriptor = Header.Descriptor;
        Record->ActivityId = Header.ActivityId;
        Destination = (PUCHAR)(Record + 1);
        if (ExtendedLength)
        {
            Item = (PETW_EVENT_EXTENDED_ITEM)Destination;
            Item->Size = (USHORT)ExtendedLength;
            Item->ExtType = ETW_EVENT_EXT_RELATED_ACTIVITYID;
            Item->Linkage = 0;
            Item->DataSize = sizeof(GUID);
            RtlCopyMemory(Item + 1, &Header.RelatedActivityId, sizeof(GUID));
            Destination += ExtendedLength;
        }
        ASSERT(Captured != NULL || PreviousMode == KernelMode || DataLength == 0);
        if (Captured)
        {
            RtlCopyMemory(Destination, Captured, DataLength);
            Destination += DataLength;
        }
        else
        {
            for (i = 0; i < Header.DataCount; i++)
            {
                if (!Data[i].Size)
                    continue;
                RtlCopyMemory(Destination, (PVOID)(ULONG_PTR)Data[i].Ptr, Data[i].Size);
                Destination += Data[i].Size;
            }
        }
        ASSERT(Destination == (PUCHAR)Record + Total);

        InterlockedIncrement((PLONG)&Logger->EventsLogged);
        InterlockedDecrement(&Buffer->ReferenceCount);
    }

    EtwpLeaveLogger(Logger);
    if (Captured)
        ExFreePoolWithTag(Captured, ETWP_TAG);
    return Status;
}

NTSTATUS
NTAPI
NtTraceEvent(
    _In_opt_ HANDLE TraceHandle,
    _In_ ULONG Flags,
    _In_ ULONG TraceHeaderLength,
    _In_ PEVENT_TRACE_HEADER TraceHeader)
{
    if ((Flags & ETW_NT_TRACE_TYPE_MASK) == ETW_NT_FLAGS_TRACE_HEADER)
        return EtwpTraceClassicEvent(TraceHandle, TraceHeaderLength, TraceHeader, ExGetPreviousMode());
    if ((Flags & ETW_NT_TRACE_TYPE_MASK) == ETW_NT_FLAGS_TRACE_EVENT)
        return EtwpTraceEventRecord(TraceHandle, TraceHeaderLength, TraceHeader, ExGetPreviousMode());

    UNIMPLEMENTED;
    return STATUS_NOT_IMPLEMENTED;
}

static
NTSTATUS
EtwpReturnActivityId(
    _Out_writes_bytes_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    NTSTATUS Status = STATUS_SUCCESS;
    GUID ActivityId;

    if (OutBufferLen != sizeof(ActivityId))
        return STATUS_INVALID_PARAMETER;

    EtwpCreateActivityId(&ActivityId);
    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForWrite(OutBuffer, sizeof(ActivityId), sizeof(UCHAR));
        RtlCopyMemory(OutBuffer, &ActivityId, sizeof(ActivityId));
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtTraceControl(
    _In_ ULONG FunctionCode,
    _In_reads_bytes_opt_(InBufferLen) PVOID InBuffer,
    _In_ ULONG InBufferLen,
    _Out_writes_bytes_opt_(OutBufferLen) PVOID OutBuffer,
    _In_ ULONG OutBufferLen,
    _Out_ PULONG ReturnSize)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    UNICODE_STRING LoggerName, LogFileName;
    WMI_LOGGER_INFORMATION Info;
    PETWP_LOGGER Logger = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    if (FunctionCode == EtwActivityIdCreate)
        return EtwpReturnActivityId(OutBuffer, OutBufferLen, PreviousMode);
    if (FunctionCode == EtwRegisterGuidsCode)
        return EtwpRegisterGuid(InBuffer, InBufferLen, OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
    if (FunctionCode == EtwEnumTraceGuidListCode)
        return EtwpEnumTraceGuidList(InBuffer, InBufferLen, OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
    if (FunctionCode == EtwGetTraceGuidInfoCode)
        return EtwpGetTraceGuidInfo(InBuffer, InBufferLen, OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
    if (FunctionCode == EtwQueryRegistrationStateCode)
        return EtwpQueryRegistrationState(InBuffer, InBufferLen, OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
    if (FunctionCode == EtwAckRegistrationStateCode)
        return EtwpAckRegistrationState(InBuffer, InBufferLen, PreviousMode);
    if (FunctionCode == EtwQueryProfileSourcesCode)
        return EtwpQueryProfileSources(OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
    if (FunctionCode == EtwEnableGuidCode)
        return EtwpEnableGuid(InBuffer, InBufferLen, PreviousMode);
    if (FunctionCode == EtwSetPeriodicCaptureCode)
        return EtwpSetPeriodicCapture(InBuffer, InBufferLen, PreviousMode);
    if (FunctionCode == EtwRealtimeConnectCode)
        return EtwpRealtimeConnect(InBuffer, InBufferLen, OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
    if (FunctionCode == EtwRealtimeReceiveCode)
        return EtwpRealtimeReceive(InBuffer, InBufferLen, OutBuffer, OutBufferLen, ReturnSize, PreviousMode);
    if (FunctionCode == EtwRealtimeCancelCode)
        return EtwpRealtimeCancel(InBuffer, InBufferLen, PreviousMode);

    if (FunctionCode < EtwStartLoggerCode || FunctionCode > EtwFlushLoggerCode)
    {
        UNIMPLEMENTED;
        return STATUS_NOT_IMPLEMENTED;
    }

    if (!InBuffer || InBufferLen < sizeof(Info) || !OutBuffer || OutBufferLen < sizeof(Info))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(InBuffer, sizeof(Info), sizeof(ULONG));
            ProbeForWrite(OutBuffer, sizeof(Info), sizeof(ULONG));
            if (ReturnSize)
                ProbeForWriteUlong(ReturnSize);
        }
        RtlCopyMemory(&Info, InBuffer, sizeof(Info));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    Status = EtwpCaptureString(&Info.LoggerName64, PreviousMode, &LoggerName);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = EtwpCaptureString(&Info.LogFileName64, PreviousMode, &LogFileName);
    if (!NT_SUCCESS(Status))
    {
        if (LoggerName.Buffer)
            ExFreePoolWithTag(LoggerName.Buffer, ETWP_TAG);
        return Status;
    }

    if (FunctionCode == EtwStartLoggerCode)
    {
        Status = EtwpStartLogger(&Info, &LoggerName, &LogFileName, PreviousMode, &Logger);
    }
    else
    {
        Status = EtwpFindLogger(&Info, &LoggerName, &Logger);
        if (NT_SUCCESS(Status))
            Status = EtwpCheckControlAccess(PreviousMode, Logger->EnableFlags != 0);

        if (!NT_SUCCESS(Status))
            NOTHING;
        else if (Logger->EnableFlags && FunctionCode == EtwUpdateLoggerCode)
            Status = STATUS_NOT_SUPPORTED;
        else if (FunctionCode == EtwStopLoggerCode)
            Status = EtwpStopLogger(Logger);
        else if (FunctionCode == EtwUpdateLoggerCode)
            Status = EtwpUpdateLogger(Logger, &Info, &LogFileName);
        else if (FunctionCode == EtwFlushLoggerCode)
            EtwpFlushBuffers(Logger, TRUE);
    }

    if (NT_SUCCESS(Status))
    {
        EtwpQueryLogger(Logger, &Info);

        KeWaitForSingleObject(&Logger->FileLock, Executive, KernelMode, FALSE, NULL);
        _SEH2_TRY
        {
            EtwpReturnString(&Logger->LoggerName, PreviousMode, &Info.LoggerName64);
            EtwpReturnString(&Logger->LogFileName, PreviousMode, &Info.LogFileName64);
            RtlCopyMemory(OutBuffer, &Info, sizeof(Info));
            if (ReturnSize)
                *ReturnSize = sizeof(Info);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        KeReleaseMutex(&Logger->FileLock, FALSE);
    }

    if (Logger)
        EtwpDereferenceLogger(Logger);
    if (LoggerName.Buffer)
        ExFreePoolWithTag(LoggerName.Buffer, ETWP_TAG);
    if (LogFileName.Buffer)
        ExFreePoolWithTag(LogFileName.Buffer, ETWP_TAG);

    return Status;
}
