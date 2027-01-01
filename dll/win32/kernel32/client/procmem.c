/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to the memory and the code of another process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <wow64shared.h>

#define NDEBUG
#include <debug.h>

BOOL
WINAPI
ReadProcessMemory(
    HANDLE hProcess,
    LPCVOID lpBaseAddress,
    LPVOID lpBuffer,
    SIZE_T nSize,
    SIZE_T *lpNumberOfBytesRead)
{
    NTSTATUS Status = NtReadVirtualMemory(hProcess, (PVOID)lpBaseAddress, lpBuffer, nSize, lpNumberOfBytesRead);

    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/* Changes the protection of code and tells an emulator in the process about it */
static NTSTATUS
BasepProtectCode(
    _In_ HANDLE Process,
    _In_opt_ PVOID WorkList,
    _In_ PVOID Address,
    _In_ SIZE_T Size,
    _In_ ULONG Protect,
    _Out_ PULONG OldProtect)
{
    NTSTATUS Status;

    /* The page keeps its call targets, and an enclave page is not validated again */
    Protect |= PAGE_TARGETS_NO_UPDATE | PAGE_ENCLAVE_UNVALIDATED;
    BasepPostEmulatorWork(WorkList, CrossProcessPreVirtualProtect, Address, Size, 1, Protect, 0);
    Status = NtProtectVirtualMemory(Process, &Address, &Size, Protect, OldProtect);
    BasepPostEmulatorWork(WorkList, CrossProcessPostVirtualProtect, Address, Size, 2, Protect, Status);
    return Status;
}

BOOL
WINAPI
WriteProcessMemory(
    HANDLE hProcess,
    LPVOID lpBaseAddress,
    LPCVOID lpBuffer,
    SIZE_T nSize,
    SIZE_T *lpNumberOfBytesWritten)
{
    MEMORY_BASIC_INFORMATION Region;
    ULONG_PTR Start, End;
    ULONG OldProtect;
    NTSTATUS Status, Restored;
    PVOID WorkList;
    BOOL IsCode;

    Status = NtQueryVirtualMemory(hProcess, lpBaseAddress, MemoryBasicInformation, &Region, sizeof(Region), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    switch (Region.Protect & 0xFF)
    {
        case PAGE_READWRITE:
        case PAGE_WRITECOPY:
        case PAGE_EXECUTE_READWRITE:
        case PAGE_EXECUTE_WRITECOPY:
            IsCode = FALSE;
            break;
        case PAGE_EXECUTE:
        case PAGE_EXECUTE_READ:
            IsCode = TRUE;
            break;
        default:
            SetLastError(ERROR_NOACCESS);
            return FALSE;
    }

    /* Code is made writable for as long as the copy takes, as debuggers rely on */
    WorkList = BasepOpenEmulatorWork(hProcess);
    Start = ALIGN_DOWN_BY((ULONG_PTR)lpBaseAddress, PAGE_SIZE);
    End = min(ALIGN_UP_BY((ULONG_PTR)lpBaseAddress + nSize, PAGE_SIZE), (ULONG_PTR)Region.BaseAddress + Region.RegionSize);
    IsCode = IsCode && nSize != 0;
    if (IsCode)
    {
        ASSERT(End > Start);
        Status = BasepProtectCode(hProcess, WorkList, (PVOID)Start, End - Start,
                                  Region.Type == MEM_PRIVATE ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_WRITECOPY, &OldProtect);
    }
    if (NT_SUCCESS(Status))
    {
        Status = NtWriteVirtualMemory(hProcess, lpBaseAddress, (PVOID)lpBuffer, nSize, lpNumberOfBytesWritten);
        if (NT_SUCCESS(Status))
            BasepPostEmulatorWork(WorkList, CrossProcessFlushCache, lpBaseAddress, nSize, 0, 0, 0);
        if (IsCode)
        {
            Restored = BasepProtectCode(hProcess, WorkList, (PVOID)Start, End - Start, OldProtect, &OldProtect);
            if (NT_SUCCESS(Status))
                Status = Restored;
        }
    }
    BasepCloseEmulatorWork(WorkList);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    NtFlushInstructionCache(hProcess, lpBaseAddress, nSize);
    return TRUE;
}

BOOL
WINAPI
FlushInstructionCache(
    HANDLE hProcess,
    LPCVOID lpBaseAddress,
    SIZE_T dwSize)
{
    PVOID WorkList = BasepOpenEmulatorWork(hProcess);
    NTSTATUS Status;

    BasepPostEmulatorWork(WorkList, CrossProcessFlushCache, (PVOID)lpBaseAddress, dwSize, 0, 0, 0);
    BasepCloseEmulatorWork(WorkList);
    Status = NtFlushInstructionCache(hProcess, (PVOID)lpBaseAddress, dwSize);
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}
