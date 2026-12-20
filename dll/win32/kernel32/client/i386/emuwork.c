/*
 * PROJECT:     LiberNT System Libraries
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Emulator work notifications on a host without WoW64
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <k32.h>

PVOID
WINAPI
BasepOpenEmulatorWork(
    _In_ HANDLE Process)
{
    UNREFERENCED_PARAMETER(Process);
    return NULL;
}

VOID
WINAPI
BasepCloseEmulatorWork(
    _In_opt_ PVOID WorkList)
{
    UNREFERENCED_PARAMETER(WorkList);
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
    UNREFERENCED_PARAMETER(WorkList);
    UNREFERENCED_PARAMETER(Id);
    UNREFERENCED_PARAMETER(Address);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(ArgumentCount);
    UNREFERENCED_PARAMETER(Argument0);
    UNREFERENCED_PARAMETER(Argument1);
}

NTSTATUS
WINAPI
BasepSuspendWow64Thread(
    _In_ HANDLE Thread,
    _Out_ PULONG PreviousSuspendCount)
{
    ULONG_PTR Wow64Peb = 0;
    NTSTATUS Status;

    *PreviousSuspendCount = 0;

    Status = NtQueryInformationProcess(NtCurrentProcess(),
                                       ProcessWow64Information,
                                       &Wow64Peb,
                                       sizeof(Wow64Peb),
                                       NULL);
    if (!NT_SUCCESS(Status) || !Wow64Peb)
        return STATUS_NOT_IMPLEMENTED;

    return NtSuspendThread(Thread, PreviousSuspendCount);
}

NTSYSAPI
NTSTATUS
NTAPI
NtWow64ReadVirtualMemory64(
    _In_ HANDLE ProcessHandle,
    _In_ ULONG64 BaseAddress,
    _Out_writes_bytes_(BufferSize) PVOID Buffer,
    _In_ ULONG64 BufferSize,
    _Out_opt_ PULONG64 NumberOfBytesRead);

NTSYSAPI
NTSTATUS
NTAPI
NtWow64WriteVirtualMemory64(
    _In_ HANDLE ProcessHandle,
    _In_ ULONG64 BaseAddress,
    _In_reads_bytes_(BufferSize) const VOID *Buffer,
    _In_ ULONG64 BufferSize,
    _Out_opt_ PULONG64 NumberOfBytesWritten);

static
BOOLEAN
BasepIsWow64Process(VOID)
{
    ULONG_PTR Wow64Peb = 0;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(NtCurrentProcess(),
                                       ProcessWow64Information,
                                       &Wow64Peb,
                                       sizeof(Wow64Peb),
                                       NULL);
    return NT_SUCCESS(Status) && Wow64Peb;
}

ULONG
WINAPI
BasepNativePointerSize(VOID)
{
    return BasepIsWow64Process() ? sizeof(ULONG64) : sizeof(PVOID);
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
    if (BasepIsWow64Process())
        return NtWow64ReadVirtualMemory64(Process, Address, Buffer, Size, NULL);
    if (Address > MAXULONG_PTR)
        return STATUS_INVALID_PARAMETER;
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
    if (BasepIsWow64Process())
        return NtWow64WriteVirtualMemory64(Process, Address, Buffer, Size, NULL);
    if (Address > MAXULONG_PTR)
        return STATUS_INVALID_PARAMETER;
    return NtWriteVirtualMemory(Process, (PVOID)(ULONG_PTR)Address, (PVOID)Buffer, Size, NULL);
}
