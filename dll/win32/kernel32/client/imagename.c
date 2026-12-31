/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The path of the image a process runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

/* Returns a heap block that starts with the name */
static NTSTATUS
BasepQueryImageName(
    _In_ HANDLE Process,
    _In_ BOOL Native,
    _Outptr_ PUNICODE_STRING *Name)
{
    PROCESSINFOCLASS Class = Native ? ProcessImageFileName : ProcessImageFileNameWin32;
    ULONG Size = sizeof(UNICODE_STRING) + MAX_PATH * sizeof(WCHAR), Needed;
    PUNICODE_STRING Buffer;
    NTSTATUS Status;

    for (;;)
    {
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (!Buffer)
            return STATUS_NO_MEMORY;
        Needed = 0;
        Status = NtQueryInformationProcess(Process, Class, Buffer, Size, &Needed);
        if (NT_SUCCESS(Status))
        {
            ASSERT(!(Buffer->Length % sizeof(WCHAR)));
            *Name = Buffer;
            return Status;
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        if (Status != STATUS_INFO_LENGTH_MISMATCH || Needed <= Size)
            return Status;
        Size = Needed;
    }
}

BOOL
WINAPI
QueryFullProcessImageNameW(
    HANDLE hProcess,
    DWORD dwFlags,
    LPWSTR lpExeName,
    PDWORD lpdwSize)
{
    PUNICODE_STRING Name;
    NTSTATUS Status;
    ULONG Length;

    if ((dwFlags & ~PROCESS_NAME_NATIVE) || *lpdwSize > (MAXULONG - sizeof(UNICODE_STRING)) / sizeof(WCHAR))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = BasepQueryImageName(hProcess, dwFlags & PROCESS_NAME_NATIVE, &Name);
    if (NT_SUCCESS(Status))
    {
        Length = Name->Length / sizeof(WCHAR);
        if (Length < *lpdwSize)
        {
            RtlCopyMemory(lpExeName, Name->Buffer, Name->Length);
            lpExeName[Length] = UNICODE_NULL;
            *lpdwSize = Length;
        }
        else
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    }
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

BOOL
WINAPI
QueryFullProcessImageNameA(
    HANDLE hProcess,
    DWORD dwFlags,
    LPSTR lpExeName,
    PDWORD lpdwSize)
{
    PUNICODE_STRING Name;
    NTSTATUS Status;
    ULONG Length;

    if ((dwFlags & ~PROCESS_NAME_NATIVE) || *lpdwSize > (MAXULONG - sizeof(UNICODE_STRING)) / sizeof(WCHAR))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = BasepQueryImageName(hProcess, dwFlags & PROCESS_NAME_NATIVE, &Name);
    if (NT_SUCCESS(Status))
    {
        RtlUnicodeToMultiByteSize(&Length, Name->Buffer, Name->Length);
        if (Length < *lpdwSize && !lpExeName)
        {
            Status = STATUS_INVALID_PARAMETER;
        }
        else if (Length < *lpdwSize)
        {
            RtlUnicodeToMultiByteN(lpExeName, Length, NULL, Name->Buffer, Name->Length);
            lpExeName[Length] = ANSI_NULL;
            *lpdwSize = Length;
        }
        else
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    }
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}
