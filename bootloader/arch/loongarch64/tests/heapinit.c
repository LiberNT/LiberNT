/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Start the RTL process heap in the single-threaded boot DLL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <heap.h>
#include <loongarch64/dispatch.h>

VOID NTAPI RtlpInitDeferredCriticalSection(VOID);
extern RTL_CRITICAL_SECTION FastPebLock;

BOOL
WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, PVOID Reserved)
{
    PPEB Peb = RtlGetCurrentPeb();
    PIMAGE_DOS_HEADER Dos;
    PIMAGE_NT_HEADERS Headers;
    RTL_HEAP_PARAMETERS Parameters = {0};
    RTL_LA_TABLE Table;

    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Reserved);
    ASSERT(Peb != NULL);
    if (Reason != DLL_PROCESS_ATTACH)
        return TRUE;
    if (Peb->ProcessHeap || !Peb->ProcessHeaps || !Peb->MaximumNumberOfHeaps ||
        !NtCurrentTeb()->ClientId.UniqueThread ||
        !RtlpLaDispatchImage((ULONG_PTR)Peb->ImageBaseAddress, &Table))
    {
        return FALSE;
    }
    Dos = Peb->ImageBaseAddress;
    Headers = (PIMAGE_NT_HEADERS)((PUCHAR)Dos + Dos->e_lfanew);
    Parameters.Length = sizeof(Parameters);
    RtlpInitDeferredCriticalSection();
    if (!NT_SUCCESS(RtlInitializeCriticalSection(&FastPebLock)))
        return FALSE;
    ASSERT(Peb->FastPebLock == NULL);
    Peb->FastPebLock = &FastPebLock;
    RtlInitializeHeapManager();
    Peb->ProcessHeap = RtlCreateHeap(HEAP_GROWABLE,
                                     NULL,
                                     Headers->OptionalHeader.SizeOfHeapReserve,
                                     Headers->OptionalHeader.SizeOfHeapCommit,
                                     NULL,
                                     &Parameters);
    if (!Peb->ProcessHeap)
        return FALSE;
    ASSERT(Peb->NumberOfHeaps == 1);
    ASSERT(Peb->ProcessHeaps[0] == Peb->ProcessHeap);
    return TRUE;
}
