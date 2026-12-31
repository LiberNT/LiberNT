/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode services the runtime library is built on
 * COPYRIGHT:   Copyright 2026 LiberNT
 * PROGRAMMERS: Alex Ionescu (alex@relsoft.net)
 */

#include <ntdll.h>
#include <libernt/chpe.h>

#ifdef WOW64_I386_RUNTIME
#include <libernt/wow64shared.h>
#define EXPLICIT_64BIT
#include <ndk/peb_teb.h>
#undef EXPLICIT_64BIT
#endif

#define NDEBUG
#include <debug.h>

#define RTLP_ERRNO_TLS_SLOT 16

PVOID MmHighestUserAddress = (PVOID)MI_HIGHEST_USER_ADDRESS;
PTEB LdrpTopLevelDllBeingLoadedTeb;

C_ASSERT(RTLP_ERRNO_TLS_SLOT < RTL_NUMBER_OF_FIELD(TEB, TlsSlots));

KPROCESSOR_MODE
NTAPI
RtlpGetMode(VOID)
{
    return UserMode;
}

/* A value that is never zero and differs between processes and starts of the system */
ULONG
NTAPI
RtlpGetRandomSeed(VOID)
{
    LARGE_INTEGER Counter;

    NtQueryPerformanceCounter(&Counter, NULL);
    return (SharedUserData->Cookie ^ SharedUserData->SystemTime.LowPart ^ Counter.LowPart) | 1;
}

#if DBG
VOID
FASTCALL
CHECK_PAGED_CODE_RTL(
    _In_ char *File,
    _In_ int Line)
{
    UNREFERENCED_PARAMETER(File);
    UNREFERENCED_PARAMETER(Line);
}
#endif

BOOLEAN
NTAPI
RtlpCheckForActiveDebugger(VOID)
{
    return NtCurrentPeb()->BeingDebugged;
}

BOOLEAN
NTAPI
RtlpKernelDebuggerEnabled(VOID)
{
    return (SharedUserData->KdDebuggerEnabled & 1) != 0;
}

BOOLEAN
NTAPI
RtlpWaitCouldDeadlock(VOID)
{
    return LdrpShutdownInProgress && LdrpShutdownThreadId == NtCurrentTeb()->RealClientId.UniqueThread;
}

BOOLEAN
NTAPI
RtlIsThreadWithinLoaderCallout(VOID)
{
    return LdrpTopLevelDllBeingLoadedTeb == NtCurrentTeb();
}

PVOID
NTAPI
RtlpAllocateMemory(
    _In_ SIZE_T Bytes,
    _In_ ULONG Tag)
{
    UNREFERENCED_PARAMETER(Tag);
    return RtlAllocateHeap(RtlGetProcessHeap(), 0, Bytes);
}

VOID
NTAPI
RtlpFreeMemory(
    _In_ PVOID Memory,
    _In_ ULONG Tag)
{
    UNREFERENCED_PARAMETER(Tag);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Memory);
}

/* The Nt entries report the range to the emulator of an x64 process; the Zw entries bypass it */
NTSTATUS
NTAPI
RtlpAllocateExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG AllocationType)
{
    return NtAllocateVirtualMemory(NtCurrentProcess(), BaseAddress, 0, Size, AllocationType, PAGE_EXECUTE_READWRITE);
}

NTSTATUS
NTAPI
RtlpFreeExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG FreeType)
{
    return NtFreeVirtualMemory(NtCurrentProcess(), BaseAddress, Size, FreeType);
}

NTSTATUS
NTAPI
RtlpProtectExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG NewProtection,
    _Out_ PULONG OldProtection)
{
    return NtProtectVirtualMemory(NtCurrentProcess(), BaseAddress, Size, NewProtection, OldProtection);
}

NTSTATUS
NTAPI
RtlpSafeCopyMemory(
    _Out_writes_bytes_all_(Length) VOID UNALIGNED *Destination,
    _In_reads_bytes_(Length) CONST VOID UNALIGNED *Source,
    _In_ SIZE_T Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        RtlCopyMemory(Destination, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

int *
__cdecl
_errno(void)
{
    return (int *)&NtCurrentTeb()->TlsSlots[RTLP_ERRNO_TLS_SLOT];
}

PPEB
NTAPI
RtlGetCurrentPeb(VOID)
{
    return NtCurrentPeb();
}

ULONG
NTAPI
RtlGetNtGlobalFlags(VOID)
{
    return NtCurrentPeb()->NtGlobalFlag;
}

VOID
NTAPI
RtlAcquirePebLock(VOID)
{
    ASSERT(NtCurrentPeb()->FastPebLock != NULL);
    RtlEnterCriticalSection(NtCurrentPeb()->FastPebLock);
}

LOGICAL
NTAPI
RtlTryAcquirePebLock(VOID)
{
    ASSERT(NtCurrentPeb()->FastPebLock != NULL);
    return RtlTryEnterCriticalSection(NtCurrentPeb()->FastPebLock);
}

VOID
NTAPI
RtlReleasePebLock(VOID)
{
    ASSERT(NtCurrentPeb()->FastPebLock != NULL);
    RtlLeaveCriticalSection(NtCurrentPeb()->FastPebLock);
}

ULONG
NTAPI
RtlGetTickCount(VOID)
{
    volatile KSYSTEM_TIME *TickCount = &SharedUserData->TickCount;
    ULONG Low;
    LONG High;

    do
    {
        High = ReadAcquire(&TickCount->High1Time);
        Low = ReadULongAcquire(&TickCount->LowPart);
    } while (High != ReadNoFence(&TickCount->High2Time));

    return (ULONG)((UInt32x32To64(Low, SharedUserData->TickCountMultiplier) >> 24) +
                   UInt32x32To64((ULONG)High << 8, SharedUserData->TickCountMultiplier));
}

VOID
NTAPI
RtlpGetStackLimits(
    _Out_ PULONG_PTR LowLimit,
    _Out_ PULONG_PTR HighLimit)
{
    PTEB Teb = NtCurrentTeb();
    ULONG_PTR Current = (ULONG_PTR)&Teb;
    PCHPE_V2_CPU_AREA_INFO CpuArea;

    *LowLimit = (ULONG_PTR)Teb->NtTib.StackLimit;
    *HighLimit = (ULONG_PTR)Teb->NtTib.StackBase;
    ASSERT(*LowLimit < *HighLimit);
    if (sizeof(PVOID) != sizeof(ULONG64) || (Current >= *LowLimit && Current < *HighLimit))
        return;

    CpuArea = *(PCHPE_V2_CPU_AREA_INFO *)((PUCHAR)Teb + CHPE_TEB_CPU_AREA_OFFSET);
    if (CpuArea && Current >= CpuArea->EmulatorStackLimit && Current < CpuArea->EmulatorStackBase)
    {
        *LowLimit = (ULONG_PTR)CpuArea->EmulatorStackLimit;
        *HighLimit = (ULONG_PTR)CpuArea->EmulatorStackBase;
    }
}

BOOLEAN
NTAPI
RtlpHandleDpcStackException(
    _In_ PEXCEPTION_REGISTRATION_RECORD RegistrationFrame,
    _In_ ULONG_PTR RegistrationFrameEnd,
    _Inout_ PULONG_PTR StackLow,
    _Inout_ PULONG_PTR StackHigh)
{
    UNREFERENCED_PARAMETER(RegistrationFrame);
    UNREFERENCED_PARAMETER(RegistrationFrameEnd);
    UNREFERENCED_PARAMETER(StackLow);
    UNREFERENCED_PARAMETER(StackHigh);
    return FALSE;
}

VOID
NTAPI
RtlpCheckLogException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT ContextRecord,
    _In_ PVOID ContextData,
    _In_ ULONG Size)
{
    UNREFERENCED_PARAMETER(ExceptionRecord);
    UNREFERENCED_PARAMETER(ContextRecord);
    UNREFERENCED_PARAMETER(ContextData);
    UNREFERENCED_PARAMETER(Size);
}

PVOID
NTAPI
RtlPcToFileHeader(
    _In_ PVOID PcValue,
    _Out_ PVOID *BaseOfImage)
{
    BOOLEAN Shared = !LdrpOwnsLoaderLock();
    PLDR_DATA_TABLE_ENTRY Module;
    PVOID ImageBase = NULL;

    if (Shared)
        RtlAcquireSRWLockShared(&LdrpModuleDatatableLock);
    Module = LdrpFindImageByAddress(PcValue);
    if (Module != NULL)
        ImageBase = Module->DllBase;
    if (Shared)
        RtlReleaseSRWLockShared(&LdrpModuleDatatableLock);

    *BaseOfImage = ImageBase;
    return ImageBase;
}

NTSTATUS
NTAPI
RtlWow64EnableFsRedirectionEx(
    _In_ PVOID Wow64FsEnableRedirection,
    _Out_ PVOID *OldFsRedirectionLevel)
{
#ifdef WOW64_I386_RUNTIME
    TEB64 *NativeTeb = UlongToPtr(NtCurrentTeb()->GdiBatchCount);
    PVOID OldLevel;

    if (!NativeTeb) return STATUS_NOT_IMPLEMENTED;

    _SEH2_TRY
    {
        OldLevel = (PVOID)(ULONG_PTR)NativeTeb->TlsSlots[WOW64_TLS_FILESYSREDIR];
        NativeTeb->TlsSlots[WOW64_TLS_FILESYSREDIR] = (ULONG_PTR)Wow64FsEnableRedirection;
        *OldFsRedirectionLevel = OldLevel;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return STATUS_SUCCESS;
#else
    return STATUS_NOT_IMPLEMENTED;
#endif
}

NTSTATUS
NTAPI
RtlWow64EnableFsRedirection(
    _In_ BOOLEAN Wow64FsEnableRedirection)
{
    PVOID OldValue;

    return RtlWow64EnableFsRedirectionEx((PVOID)(ULONG_PTR)!Wow64FsEnableRedirection, &OldValue);
}
