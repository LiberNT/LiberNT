/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Exercise the process heap and the first native startup allocations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <ndk/mmfuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>
#include <string.h>
#include "heapreport.h"

static BOOLEAN
CheckProcessAttach(PPEB Peb)
{
    MEMORY_BASIC_INFORMATION Info;
    typedef BOOL (WINAPI *DLL_ENTRY)(HINSTANCE, DWORD, PVOID);
    PIMAGE_DOS_HEADER Dos;
    PIMAGE_NT_HEADERS Headers;
    DLL_ENTRY Entry;
    NTSTATUS Status;

    if (Peb->ProcessHeap || Peb->NumberOfHeaps || Peb->ProcessHeaps != (PVOID *)(Peb + 1))
        return FALSE;
    Status = NtQueryVirtualMemory(NtCurrentProcess(),
                                  (PVOID)RtlGetCurrentPeb,
                                  MemoryBasicInformation,
                                  &Info,
                                  sizeof(Info),
                                  NULL);
    if (!NT_SUCCESS(Status) || Info.Type != MEM_IMAGE || Info.AllocationBase == Peb->ImageBaseAddress)
        return FALSE;
    Dos = Info.AllocationBase;
    if (Dos->e_magic != IMAGE_DOS_SIGNATURE || (ULONG)Dos->e_lfanew > PAGE_SIZE - sizeof(*Headers))
        return FALSE;
    Headers = (PIMAGE_NT_HEADERS)((PUCHAR)Dos + Dos->e_lfanew);
    if (Headers->Signature != IMAGE_NT_SIGNATURE || !(Headers->FileHeader.Characteristics & IMAGE_FILE_DLL) ||
        !Headers->OptionalHeader.AddressOfEntryPoint ||
        Headers->OptionalHeader.AddressOfEntryPoint >= Headers->OptionalHeader.SizeOfImage)
    {
        return FALSE;
    }
    Entry = (DLL_ENTRY)((PUCHAR)Dos + Headers->OptionalHeader.AddressOfEntryPoint);
    return Entry((HINSTANCE)Dos, DLL_PROCESS_ATTACH, NULL) && Peb->ProcessHeap &&
           Peb->NumberOfHeaps == 1 && Peb->ProcessHeaps[0] == Peb->ProcessHeap;
}

static BOOLEAN
CheckHeapLock(PTEB Teb)
{
    RTL_CRITICAL_SECTION Lock;
    HANDLE Thread = Teb->ClientId.UniqueThread;

    if (!Thread || Thread != Teb->RealClientId.UniqueThread ||
        !NT_SUCCESS(RtlInitializeCriticalSection(&Lock)))
    {
        return FALSE;
    }
    if (!NT_SUCCESS(RtlEnterCriticalSection(&Lock)) || Lock.OwningThread != Thread ||
        Lock.RecursionCount != 1 ||
        !RtlTryEnterCriticalSection(&Lock) || Lock.RecursionCount != 2 ||
        !NT_SUCCESS(RtlLeaveCriticalSection(&Lock)) || Lock.RecursionCount != 1 ||
        Lock.OwningThread != Thread || !NT_SUCCESS(RtlLeaveCriticalSection(&Lock)) ||
        Lock.OwningThread || Lock.RecursionCount)
    {
        return FALSE;
    }
    return NT_SUCCESS(RtlDeleteCriticalSection(&Lock));
}

static BOOLEAN
CheckArguments(PPEB Peb)
{
    const SIZE_T Bytes = 512 * sizeof(PCHAR);
    HANDLE Heap = Peb->ProcessHeap;
    PCHAR *Arguments, *Larger;
    ANSI_STRING Command = {0};
    UNICODE_STRING RoundTrip = {0};
    BOOLEAN Passed = FALSE;
    ULONG Index;

    Arguments = RtlAllocateHeap(Heap, HEAP_ZERO_MEMORY, Bytes);
    if (!Arguments)
        return FALSE;
    if (((ULONG_PTR)Arguments & 15) || RtlSizeHeap(Heap, 0, Arguments) != Bytes)
        goto Exit;
    for (Index = 0; Index < 512; ++Index)
    {
        if (Arguments[Index])
            goto Exit;
    }
    if (!NT_SUCCESS(RtlUnicodeStringToAnsiString(&Command, &Peb->ProcessParameters->CommandLine, TRUE)) ||
        Command.Length != Peb->ProcessParameters->CommandLine.Length / sizeof(WCHAR) ||
        Command.Buffer[Command.Length] ||
        !NT_SUCCESS(RtlAnsiStringToUnicodeString(&RoundTrip, &Command, TRUE)) ||
        !RtlEqualUnicodeString(&RoundTrip, &Peb->ProcessParameters->CommandLine, FALSE))
    {
        goto Exit;
    }

    Arguments[0] = Command.Buffer;
    Arguments[511] = Command.Buffer + Command.Length;
    Larger = RtlReAllocateHeap(Heap, HEAP_ZERO_MEMORY, Arguments, 2 * Bytes);
    if (!Larger)
        goto Exit;
    Arguments = Larger;
    if (RtlSizeHeap(Heap, 0, Arguments) != 2 * Bytes || Arguments[0] != Command.Buffer ||
        Arguments[511] != Command.Buffer + Command.Length)
    {
        goto Exit;
    }
    for (Index = 512; Index < 1024; ++Index)
    {
        if (Arguments[Index])
            goto Exit;
    }
    Passed = TRUE;

Exit:
    if (RoundTrip.Buffer)
        RtlFreeUnicodeString(&RoundTrip);
    if (Command.Buffer)
        RtlFreeAnsiString(&Command);
    return RtlFreeHeap(Heap, 0, Arguments) && Passed;
}

static BOOLEAN
CheckFrontEnd(HANDLE Heap, KI_HEAP_REPORT *Report)
{
    PVOID Blocks[32] = {0};
    RTL_HEAP_WALK_ENTRY Entry = {0};
    ULONG Index, Compatibility = 0;
    SIZE_T Returned;
    BOOLEAN Passed = FALSE, Found = FALSE;
    NTSTATUS Status;

    Report->Heap = (ULONG_PTR)Heap;
    Report->FrontEnd = 0;
    for (Index = 0; Index < RTL_NUMBER_OF(Blocks); ++Index)
    {
        Blocks[Index] = RtlAllocateHeap(Heap, HEAP_ZERO_MEMORY, sizeof(ULONG64));
        if (!Blocks[Index] || *(PULONG64)Blocks[Index])
            goto Exit;
        *(PULONG64)Blocks[Index] = Index + 1;
    }
    Status = RtlQueryHeapInformation(Heap, HeapCompatibilityInformation, &Compatibility, sizeof(Compatibility), &Returned);
    if (!NT_SUCCESS(Status) || Compatibility != 2 || Returned != sizeof(Compatibility))
        goto Exit;
    while ((Status = RtlWalkHeap(Heap, &Entry)) == STATUS_SUCCESS)
    {
        if (!(Entry.Flags & RTL_HEAP_ENTRY_LFH))
            continue;
        if (Entry.Flags & RTL_HEAP_ENTRY_REGION)
        {
            if (Report->FrontEnd || Entry.DataAddress != Entry.Segment.FirstEntry)
                goto Exit;
            Report->FrontEnd = (ULONG_PTR)Entry.DataAddress;
            Report->Commit = Entry.Segment.CommittedSize;
            Report->Reserve = Report->Commit + Entry.Segment.UnCommittedSize;
            Report->Bytes = Entry.DataSize;
            if (Report->FrontEnd + Report->Reserve != (ULONG_PTR)Entry.Segment.LastEntry)
                goto Exit;
        }
        else if (Entry.DataAddress == Blocks[RTL_NUMBER_OF(Blocks) - 1])
        {
            Found = (Entry.Flags & RTL_HEAP_ENTRY_BUSY) && Entry.DataSize == sizeof(ULONG64);
        }
    }
    Passed = Status == STATUS_NO_MORE_ENTRIES && Found && Report->FrontEnd;

Exit:
    for (Index = 0; Index < RTL_NUMBER_OF(Blocks); ++Index)
    {
        if (!Blocks[Index])
            continue;
        if (*(PULONG64)Blocks[Index] != Index + 1)
            Passed = FALSE;
        if (!RtlFreeHeap(Heap, 0, Blocks[Index]))
            Passed = FALSE;
    }
    return Passed;
}

BOOLEAN
CheckNativeHeap(PTEB Teb, KI_HEAP_REPORT *Report)
{
    PPEB Peb = RtlGetCurrentPeb();
    HANDLE Heaps[2], Other;
    PVOID Callers[2];
    BOOLEAN Passed;

    if (RtlWalkFrameChain(Callers, RTL_NUMBER_OF(Callers), 0) != RTL_NUMBER_OF(Callers) ||
        Callers[0] == Callers[1] || !CheckProcessAttach(Peb) || !CheckHeapLock(Teb) ||
        !CheckArguments(Peb))
    {
        return 0;
    }
    Other = RtlCreateHeap(HEAP_GROWABLE, NULL, 0, 0, NULL, NULL);
    if (!Other)
        return 0;
    Passed = RtlGetProcessHeaps(2, Heaps) == 2 && Heaps[0] == Peb->ProcessHeap && Heaps[1] == Other;
    if (RtlDestroyHeap(Other) || !Passed || RtlGetProcessHeaps(2, Heaps) != 1 ||
        Heaps[0] != Peb->ProcessHeap || Peb->ProcessHeaps[1])
    {
        return 0;
    }
    return CheckFrontEnd(Peb->ProcessHeap, Report);
}
