/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI engine events, mutexes, conversions, probes and system queries for display drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _WIN32K_
#include "engp.h"
#include <stdlib.h>

#define W32K_TAG_EVENT 'NK3W'
#define W32K_TAG_FAST_MUTEX 'MK3W'

#define W32K_CP_ACP 0
#define W32K_CP_OEMCP 1

typedef struct _ENG_EVENT
{
    PKEVENT Event;
    BOOLEAN Mapped;
    KEVENT Storage;
} ENG_EVENT;

static EX_PUSH_LOCK W32kEngSafeSemaphoreLock;

ENGAPI
BOOL
APIENTRY
EngCreateEvent(
    _Out_ PEVENT *ppEvent)
{
    PEVENT Event;

    PAGED_CODE();

    Event = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Event), W32K_TAG_EVENT);
    *ppEvent = Event;
    if (Event == NULL)
        return FALSE;
    KeInitializeEvent(&Event->Storage, SynchronizationEvent, FALSE);
    Event->Event = &Event->Storage;
    return TRUE;
}

ENGAPI
BOOL
APIENTRY
EngDeleteEvent(
    _In_ PEVENT pEvent)
{
    if (pEvent == NULL || pEvent->Mapped)
        return FALSE;
    ASSERT(pEvent->Event == &pEvent->Storage);
    ExFreePoolWithTag(pEvent, W32K_TAG_EVENT);
    return TRUE;
}

ENGAPI
PEVENT
APIENTRY
EngMapEvent(
    _In_ HDEV hDev,
    _In_ HANDLE hUserObject,
    _Reserved_ PVOID Reserved1,
    _Reserved_ PVOID Reserved2,
    _Reserved_ PVOID Reserved3)
{
    PVOID Object;
    PEVENT Event;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(hDev);
    UNREFERENCED_PARAMETER(Reserved1);
    UNREFERENCED_PARAMETER(Reserved2);
    UNREFERENCED_PARAMETER(Reserved3);
    PAGED_CODE();

    Status = ObReferenceObjectByHandle(hUserObject, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode, &Object, NULL);
    if (!NT_SUCCESS(Status))
        return NULL;
    Event = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Event), W32K_TAG_EVENT);
    if (Event == NULL)
    {
        ObDereferenceObject(Object);
        return NULL;
    }
    Event->Event = Object;
    Event->Mapped = TRUE;
    return Event;
}

ENGAPI
BOOL
APIENTRY
EngUnmapEvent(
    _In_ PEVENT pEvent)
{
    PAGED_CODE();

    if (pEvent == NULL || !pEvent->Mapped)
        return FALSE;
    ASSERT(pEvent->Event != NULL);
    ObDereferenceObject(pEvent->Event);
    ExFreePoolWithTag(pEvent, W32K_TAG_EVENT);
    return TRUE;
}

/* A mapped event belongs to user mode and is only signalled, never waited on */
ENGAPI
BOOL
APIENTRY
EngWaitForSingleObject(
    _In_ PEVENT pEvent,
    _In_ PLARGE_INTEGER pTimeOut)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    if (pEvent == NULL || pEvent->Mapped)
        return FALSE;
    Status = KeWaitForSingleObject(pEvent->Event, Executive, KernelMode, FALSE, pTimeOut);
    return Status == STATUS_SUCCESS;
}

ENGAPI
LONG
APIENTRY
EngSetEvent(
    _In_ PEVENT pEvent)
{
    ASSERT(pEvent != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    return KeSetEvent(pEvent->Event, IO_NO_INCREMENT, FALSE);
}

ENGAPI
VOID
APIENTRY
EngClearEvent(
    _In_ PEVENT pEvent)
{
    ASSERT(pEvent != NULL);
    KeClearEvent(pEvent->Event);
}

ENGAPI
LONG
APIENTRY
EngReadStateEvent(
    _In_ PEVENT pEvent)
{
    ASSERT(pEvent != NULL);
    return KeReadStateEvent(pEvent->Event);
}

ENGAPI
HFASTMUTEX
APIENTRY
EngCreateFastMutex(VOID)
{
    PFAST_MUTEX Mutex;

    Mutex = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Mutex), W32K_TAG_FAST_MUTEX);
    if (Mutex == NULL)
        return NULL;
    ExInitializeFastMutex(Mutex);
    return (HFASTMUTEX)Mutex;
}

ENGAPI
VOID
APIENTRY
EngDeleteFastMutex(
    _In_ HFASTMUTEX hfm)
{
    PFAST_MUTEX Mutex = (PFAST_MUTEX)hfm;

    if (Mutex == NULL)
        return;
    ASSERT(Mutex->Owner == NULL);
    ExFreePoolWithTag(Mutex, W32K_TAG_FAST_MUTEX);
}

ENGAPI
VOID
APIENTRY
EngAcquireFastMutex(
    _In_ HFASTMUTEX hfm)
{
    ASSERT(hfm != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ExAcquireFastMutex((PFAST_MUTEX)hfm);
}

ENGAPI
VOID
APIENTRY
EngReleaseFastMutex(
    _In_ HFASTMUTEX hfm)
{
    ASSERT(hfm != NULL);
    ASSERT(((PFAST_MUTEX)hfm)->Owner == (PVOID)KeGetCurrentThread());
    ExReleaseFastMutex((PFAST_MUTEX)hfm);
}

/* The first initialization creates the semaphore and the last deletion destroys it; the count and the handle change together under one engine lock */
ENGAPI
BOOL
APIENTRY
EngInitializeSafeSemaphore(
    _Out_ ENGSAFESEMAPHORE *pssem)
{
    BOOL Result = TRUE;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&W32kEngSafeSemaphoreLock);
    ASSERT(pssem->lCount >= 0);
    if (pssem->lCount == 0)
    {
        ASSERT(pssem->hsem == NULL);
        pssem->hsem = EngCreateSemaphore();
        Result = pssem->hsem != NULL;
    }
    if (Result)
    {
        ASSERT(pssem->hsem != NULL);
        pssem->lCount++;
    }
    ExReleasePushLockExclusive(&W32kEngSafeSemaphoreLock);
    KeLeaveCriticalRegion();
    return Result;
}

ENGAPI
VOID
APIENTRY
EngDeleteSafeSemaphore(
    _Inout_ ENGSAFESEMAPHORE *pssem)
{
    HSEMAPHORE Semaphore = NULL;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&W32kEngSafeSemaphoreLock);
    ASSERT(pssem->lCount > 0);
    ASSERT(pssem->hsem != NULL);
    if (pssem->lCount > 0 && --pssem->lCount == 0)
    {
        Semaphore = pssem->hsem;
        pssem->hsem = NULL;
    }
    ExReleasePushLockExclusive(&W32kEngSafeSemaphoreLock);
    KeLeaveCriticalRegion();
    if (Semaphore != NULL)
        EngDeleteSemaphore(Semaphore);
}

/* The product rounds half away from zero; a zero divisor or a quotient outside the 32 bits gives -1 */
ENGAPI
INT
APIENTRY
EngMulDiv(
    _In_ INT a,
    _In_ INT b,
    _In_ INT c)
{
    LONGLONG Product = (LONGLONG)a * b;
    LONGLONG Divisor = c;
    LONGLONG Quotient;

    if (Divisor == 0)
        return -1;
    if (Divisor < 0)
    {
        Product = -Product;
        Divisor = -Divisor;
    }
    if (Product >= 0)
        Quotient = (Product + Divisor / 2) / Divisor;
    else
        Quotient = (Product - Divisor / 2) / Divisor;
    if (Quotient > MAXLONG || Quotient < MINLONG)
        return -1;
    return (INT)Quotient;
}

ENGAPI
VOID
APIENTRY
EngSort(
    _Inout_updates_bytes_(c * cjElem) PBYTE pjBuf,
    _In_ ULONG c,
    _In_ ULONG cjElem,
    _In_ SORTCOMP pfnComp)
{
    if (pjBuf == NULL || c < 2 || cjElem == 0)
        return;
    qsort(pjBuf, c, cjElem, pfnComp);
}

ENGAPI
VOID
APIENTRY
EngDebugBreak(VOID)
{
    DbgBreakPoint();
}

ENGAPI
VOID
APIENTRY
EngBugCheckEx(
    _In_ ULONG BugCheckCode,
    _In_ ULONG_PTR P1,
    _In_ ULONG_PTR P2,
    _In_ ULONG_PTR P3,
    _In_ ULONG_PTR P4)
{
    KeBugCheckEx(BugCheckCode, P1, P2, P3, P4);
}

ENGAPI
VOID
APIENTRY
EngDebugPrint(
    _In_z_ PCHAR StandardPrefix,
    _In_z_ PCHAR DebugMessage,
    _In_ va_list ap)
{
    /* FIXME: the debug filter component Windows prints these under is not measured; the video one is taken */
    vDbgPrintExWithPrefix(StandardPrefix, DPFLTR_IHVVIDEO_ID, DPFLTR_ERROR_LEVEL, DebugMessage, ap);
}

ENGAPI
VOID
APIENTRY
EngQueryLocalTime(
    _Out_ PENG_TIME_FIELDS ptf)
{
    LARGE_INTEGER SystemTime;
    LARGE_INTEGER LocalTime;
    TIME_FIELDS Fields;

    KeQuerySystemTime(&SystemTime);
    ExSystemTimeToLocalTime(&SystemTime, &LocalTime);
    RtlTimeToTimeFields(&LocalTime, &Fields);
    ptf->usYear = (USHORT)Fields.Year;
    ptf->usMonth = (USHORT)Fields.Month;
    ptf->usDay = (USHORT)Fields.Day;
    ptf->usHour = (USHORT)Fields.Hour;
    ptf->usMinute = (USHORT)Fields.Minute;
    ptf->usSecond = (USHORT)Fields.Second;
    ptf->usMilliseconds = (USHORT)Fields.Milliseconds;
    ptf->usWeekday = (USHORT)Fields.Weekday;
}

ENGAPI
VOID
APIENTRY
EngGetCurrentCodePage(
    _Out_ PUSHORT OemCodePage,
    _Out_ PUSHORT AnsiCodePage)
{
    RtlGetDefaultCodePage(AnsiCodePage, OemCodePage);
}

ENGAPI
VOID
APIENTRY
EngMultiByteToUnicodeN(
    _Out_writes_bytes_to_(MaxBytesInUnicodeString, *BytesInUnicodeString) LPWSTR UnicodeString,
    _In_ ULONG MaxBytesInUnicodeString,
    _Out_opt_ PULONG BytesInUnicodeString,
    _In_reads_bytes_(BytesInMultiByteString) PCHAR MultiByteString,
    _In_ ULONG BytesInMultiByteString)
{
    RtlMultiByteToUnicodeN(UnicodeString, MaxBytesInUnicodeString, BytesInUnicodeString, MultiByteString, BytesInMultiByteString);
}

ENGAPI
VOID
APIENTRY
EngUnicodeToMultiByteN(
    _Out_writes_bytes_to_(MaxBytesInMultiByteString, *BytesInMultiByteString) PCHAR MultiByteString,
    _In_ ULONG MaxBytesInMultiByteString,
    _Out_opt_ PULONG BytesInMultiByteString,
    _In_reads_bytes_(BytesInUnicodeString) PWSTR UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    RtlUnicodeToMultiByteN(MultiByteString, MaxBytesInMultiByteString, BytesInMultiByteString, UnicodeString, BytesInUnicodeString);
}

/* TRUE for the ANSI and OEM code pages of the system, the only conversion tables the kernel holds */
static
BOOLEAN
W32kEngKnownCodePage(
    _In_ UINT CodePage,
    _Out_ PBOOLEAN Oem)
{
    USHORT AnsiCodePage;
    USHORT OemCodePage;

    RtlGetDefaultCodePage(&AnsiCodePage, &OemCodePage);
    *Oem = FALSE;
    if (CodePage == W32K_CP_ACP || CodePage == AnsiCodePage)
        return TRUE;
    *Oem = TRUE;
    return CodePage == W32K_CP_OEMCP || CodePage == OemCodePage;
}

/* Answers the bytes written, or -1 */
ENGAPI
INT
APIENTRY
EngMultiByteToWideChar(
    _In_ UINT CodePage,
    _Out_writes_bytes_opt_(cjWideCharString) LPWSTR WideCharString,
    _In_ INT cjWideCharString,
    _In_reads_bytes_opt_(cjMultiByteString) LPSTR MultiByteString,
    _In_ INT cjMultiByteString)
{
    ULONG Written = 0;
    BOOLEAN Oem;
    NTSTATUS Status;

    if (WideCharString == NULL || MultiByteString == NULL || cjWideCharString < 0 || cjMultiByteString < 0)
        return -1;
    if (!W32kEngKnownCodePage(CodePage, &Oem))
    {
        /* FIXME: code pages other than the system ANSI and OEM ones are refused; no other conversion table is loaded */
        return -1;
    }
    if (Oem)
        Status = RtlOemToUnicodeN(WideCharString, (ULONG)cjWideCharString, &Written, MultiByteString, (ULONG)cjMultiByteString);
    else
        Status = RtlMultiByteToUnicodeN(WideCharString, (ULONG)cjWideCharString, &Written, MultiByteString, (ULONG)cjMultiByteString);
    if (!NT_SUCCESS(Status))
        return -1;
    ASSERT(Written <= (ULONG)cjWideCharString);
    return (INT)Written;
}

ENGAPI
INT
APIENTRY
EngWideCharToMultiByte(
    _In_ UINT CodePage,
    _In_reads_bytes_opt_(cjWideCharString) LPWSTR WideCharString,
    _In_ INT cjWideCharString,
    _Out_writes_bytes_opt_(cjMultiByteString) LPSTR MultiByteString,
    _In_ INT cjMultiByteString)
{
    ULONG Written = 0;
    BOOLEAN Oem;
    NTSTATUS Status;

    if (WideCharString == NULL || MultiByteString == NULL || cjWideCharString < 0 || cjMultiByteString < 0)
        return -1;
    if (!W32kEngKnownCodePage(CodePage, &Oem))
    {
        /* FIXME: code pages other than the system ANSI and OEM ones are refused; no other conversion table is loaded */
        return -1;
    }
    if (Oem)
        Status = RtlUnicodeToOemN(MultiByteString, (ULONG)cjMultiByteString, &Written, WideCharString, (ULONG)cjWideCharString);
    else
        Status = RtlUnicodeToMultiByteN(MultiByteString, (ULONG)cjMultiByteString, &Written, WideCharString, (ULONG)cjWideCharString);
    if (!NT_SUCCESS(Status))
        return -1;
    ASSERT(Written <= (ULONG)cjMultiByteString);
    return (INT)Written;
}

/* Both raise on an inaccessible range, as ProbeForRead and ProbeForWrite do */
ENGAPI
VOID
APIENTRY
EngProbeForRead(
    _In_reads_bytes_(Length) PVOID Address,
    _In_ SIZE_T Length,
    _In_ ULONG Alignment)
{
    ProbeForRead(Address, Length, Alignment);
}

ENGAPI
VOID
APIENTRY
EngProbeForReadAndWrite(
    _Inout_updates_bytes_(Length) PVOID Address,
    _In_ SIZE_T Length,
    _In_ ULONG Alignment)
{
    ProbeForWrite(Address, Length, Alignment);
}

ENGAPI
HANDLE
APIENTRY
EngSecureMem(
    _In_reads_bytes_(cjLength) PVOID Address,
    _In_ ULONG cjLength)
{
    PAGED_CODE();
    return MmSecureVirtualMemory(Address, cjLength, PAGE_READWRITE);
}

ENGAPI
VOID
APIENTRY
EngUnsecureMem(
    _In_ HANDLE hSecure)
{
    PAGED_CODE();
    if (hSecure != NULL)
        MmUnsecureVirtualMemory(hSecure);
}

/* Without a buffer the size it needs, else TRUE once the state is saved */
ENGAPI
ULONG
APIENTRY
EngSaveFloatingPointState(
    _Out_writes_bytes_opt_(cjBufferSize) PVOID pBuffer,
    _Inout_ ULONG cjBufferSize)
{
    if (pBuffer == NULL || cjBufferSize == 0)
        return (ULONG)ALIGN_UP_BY(sizeof(KFLOATING_SAVE), sizeof(ULONGLONG));
    if (cjBufferSize < sizeof(KFLOATING_SAVE))
        return 0;
    return NT_SUCCESS(KeSaveFloatingPointState((PKFLOATING_SAVE)pBuffer)) ? TRUE : FALSE;
}

ENGAPI
BOOL
APIENTRY
EngRestoreFloatingPointState(
    _In_reads_(_Inexpressible_(statesize)) PVOID pBuffer)
{
    if (pBuffer == NULL)
        return FALSE;
    return NT_SUCCESS(KeRestoreFloatingPointState((PKFLOATING_SAVE)pBuffer));
}

ENGAPI
BOOL
APIENTRY
EngQuerySystemAttribute(
    _In_ ENG_SYSTEM_ATTRIBUTE CapNum,
    _Out_ PDWORD pCapability)
{
    DWORD Features = 0;

    switch (CapNum)
    {
        case EngProcessorFeature:
            if (ExIsProcessorFeaturePresent(PF_MMX_INSTRUCTIONS_AVAILABLE))
                Features |= QSA_MMX;
            if (ExIsProcessorFeaturePresent(PF_XMMI_INSTRUCTIONS_AVAILABLE))
                Features |= QSA_SSE;
            if (ExIsProcessorFeaturePresent(PF_3DNOW_INSTRUCTIONS_AVAILABLE))
                Features |= QSA_3DNOW;
            if (ExIsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE))
                Features |= QSA_SSE2;
            if (ExIsProcessorFeaturePresent(PF_SSE3_INSTRUCTIONS_AVAILABLE))
                Features |= QSA_SSE3;
            *pCapability = Features;
            return TRUE;
        case EngNumberOfProcessors:
            *pCapability = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
            return TRUE;
        default:
            /* TODO: EngOptimumAvailableUserMemory and EngOptimumAvailableSystemMemory */
            return FALSE;
    }
}
