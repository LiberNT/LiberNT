/*
 * PROJECT:     LiberNT System Libraries
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Emulator work notifications for processes run by a WoW64 CPU backend
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <k32.h>

PVOID
WINAPI
BasepOpenEmulatorWork(
    _In_ HANDLE Process)
{
    HANDLE Section;
    PVOID WorkList;

    RtlOpenCrossProcessEmulatorWorkConnection(Process, &Section, &WorkList);
    if (Section)
        NtClose(Section);
    return WorkList;
}

VOID
WINAPI
BasepCloseEmulatorWork(
    _In_opt_ PVOID WorkList)
{
    if (WorkList)
        NtUnmapViewOfSection(NtCurrentProcess(), WorkList);
}

VOID
WINAPI
BasepPostEmulatorWork(
    _In_opt_ PVOID WorkList,
    _In_ ULONG Id,
    _In_ PVOID Address,
    _In_ SIZE_T Size,
    _In_ ULONG ArgumentCount,
    _In_ ULONG Argument0,
    _In_ ULONG Argument1)
{
    PCROSS_PROCESS_WORK_LIST List = WorkList;
    PCROSS_PROCESS_WORK_ENTRY Entry;
    PVOID Unused;

    if (!List)
        return;

    Entry = RtlWow64PopCrossProcessWorkFromFreeList(&List->free_list);
    if (!Entry)
        return;

    Entry->id = Id;
    Entry->addr = (ULONG_PTR)Address;
    Entry->size = Size;
    if (ArgumentCount > 0)
        Entry->args[0] = Argument0;
    if (ArgumentCount > 1)
        Entry->args[1] = Argument1;
    RtlWow64PushCrossProcessWorkOntoWorkList(&List->work_list, Entry, &Unused);
}

NTSTATUS
WINAPI
BasepSuspendWow64Thread(
    _In_ HANDLE Thread,
    _Out_ PULONG PreviousSuspendCount)
{
    return RtlWow64SuspendThread(Thread, PreviousSuspendCount);
}

ULONG
WINAPI
BasepNativePointerSize(VOID)
{
    return sizeof(PVOID);
}

NTSTATUS
WINAPI
BasepReadNativeMemory(
    _In_ HANDLE Process,
    _In_ ULONG64 Address,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    ASSERT(Buffer != NULL);
    return NtReadVirtualMemory(Process, (PVOID)(ULONG_PTR)Address, Buffer, Size, NULL);
}

NTSTATUS
WINAPI
BasepWriteNativeMemory(
    _In_ HANDLE Process,
    _In_ ULONG64 Address,
    _In_reads_bytes_(Size) const VOID *Buffer,
    _In_ ULONG Size)
{
    ASSERT(Buffer != NULL);
    return NtWriteVirtualMemory(Process, (PVOID)(ULONG_PTR)Address, (PVOID)Buffer, Size, NULL);
}
