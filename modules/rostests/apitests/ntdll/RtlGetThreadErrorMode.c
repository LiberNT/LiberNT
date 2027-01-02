/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests RtlGetThreadErrorMode against RtlSetThreadErrorMode and the TEB
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef struct _ERROR_MODE_THREAD
{
    ULONG Before;
    ULONG After;
    NTSTATUS Status;
} ERROR_MODE_THREAD, *PERROR_MODE_THREAD;

static
DWORD
WINAPI
ErrorModeThread(
    _In_ PVOID Parameter)
{
    PERROR_MODE_THREAD Result = Parameter;

    Result->Before = RtlGetThreadErrorMode();
    Result->Status = RtlSetThreadErrorMode(RTL_SEM_NOGPFAULTERRORBOX, NULL);
    Result->After = RtlGetThreadErrorMode();
    return 0;
}

START_TEST(RtlGetThreadErrorMode)
{
    ERROR_MODE_THREAD Result = { 0xdeadbeef, 0xdeadbeef, 0xdeadbeef };
    ULONG OriginalMode, OldMode;
    BOOL Wow64 = FALSE;
    NTSTATUS Status;
    HANDLE Thread;
    DWORD Wait;

    if (!IsWow64Process(GetCurrentProcess(), &Wow64))
        Wow64 = FALSE;

    OriginalMode = RtlGetThreadErrorMode();
    if (!Wow64)
        ok(OriginalMode == NtCurrentTeb()->HardErrorMode, "Mode 0x%lx, TEB 0x%lx\n",
           OriginalMode, NtCurrentTeb()->HardErrorMode);

    Status = RtlSetThreadErrorMode(RTL_SEM_FAILCRITICALERRORS | RTL_SEM_NOGPFAULTERRORBOX | RTL_SEM_NOALIGNMENTFAULTEXCEPT, &OldMode);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(OldMode == OriginalMode, "Old mode 0x%lx, expected 0x%lx\n", OldMode, OriginalMode);
    ok_hex(RtlGetThreadErrorMode(), 0x70);
    if (!Wow64)
        ok_hex(NtCurrentTeb()->HardErrorMode, 0x70);

    Status = RtlSetThreadErrorMode(0x80, &OldMode);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER_1);
    ok_hex(RtlGetThreadErrorMode(), 0x70);

    Thread = CreateThread(NULL, 0, ErrorModeThread, &Result, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread)
    {
        Wait = WaitForSingleObject(Thread, 5000);
        ok(Wait == WAIT_OBJECT_0, "Thread wait returned %lu\n", Wait);
        CloseHandle(Thread);
        ok_ntstatus(Result.Status, STATUS_SUCCESS);
        ok_hex(Result.After, RTL_SEM_NOGPFAULTERRORBOX);
        trace("A new thread started with error mode 0x%lx\n", Result.Before);
    }
    ok_hex(RtlGetThreadErrorMode(), 0x70);

    Status = RtlSetThreadErrorMode(0, &OldMode);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_hex(OldMode, 0x70);
    ok_hex(RtlGetThreadErrorMode(), 0);
    if (!Wow64)
        ok_hex(NtCurrentTeb()->HardErrorMode, 0);

    RtlSetThreadErrorMode(OriginalMode, NULL);
}

START_TEST(RtlNtStatusToDosErrorNoTeb)
{
    static const struct
    {
        NTSTATUS Status;
        ULONG Error;
    } Cases[] =
    {
        {STATUS_SUCCESS, ERROR_SUCCESS},
        {STATUS_ACCESS_DENIED, ERROR_ACCESS_DENIED},
        {STATUS_OBJECT_NAME_NOT_FOUND, ERROR_FILE_NOT_FOUND},
        {STATUS_CANT_WAIT, ERROR_CANT_WAIT},
        {STATUS_PROTOCOL_NOT_SUPPORTED, ERROR_NOT_SUPPORTED},
        {STATUS_INVALID_PARAMETER, ERROR_INVALID_PARAMETER},
        {STATUS_FLT_FILTER_NOT_FOUND, (ULONG)ERROR_FLT_FILTER_NOT_FOUND},
        {STATUS_OBJECT_NOT_EXTERNALLY_BACKED, ERROR_OBJECT_NOT_EXTERNALLY_BACKED},
    };
    ULONG (NTAPI *Convert)(NTSTATUS);
    DWORD SavedError;
    NTSTATUS SavedStatus;

    Convert = (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlNtStatusToDosErrorNoTeb");
    if (!Convert)
    {
        skip("RtlNtStatusToDosErrorNoTeb is unavailable\n");
        return;
    }

    SavedError = GetLastError();
    SavedStatus = RtlGetLastNtStatus();
    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        ULONG Converted;
        DWORD Error;
        NTSTATUS Status;

        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_INVALID_HANDLE);
        SetLastError(ERROR_BUSY);
        Converted = Convert(Cases[Index].Status);
        Error = GetLastError();
        Status = RtlGetLastNtStatus();
        ok(Converted == Cases[Index].Error && Error == ERROR_BUSY && Status == STATUS_INVALID_HANDLE,
           "Case %u: returned %lu, last error %lu, last status %#lx\n",
           Index, Converted, Error, (ULONG)Status);
    }

    RtlSetLastWin32ErrorAndNtStatusFromNtStatus(SavedStatus);
    SetLastError(SavedError);
}

START_TEST(RtlSetLastWin32ErrorAndNtStatusFromNtStatus)
{
    static const struct
    {
        NTSTATUS Status;
        ULONG Error;
    } Cases[] =
    {
        {STATUS_INVALID_HANDLE, ERROR_INVALID_HANDLE},
        {STATUS_ACCESS_DENIED, ERROR_ACCESS_DENIED},
        {STATUS_OBJECT_NAME_NOT_FOUND, ERROR_FILE_NOT_FOUND},
        {STATUS_CANT_WAIT, ERROR_CANT_WAIT},
        {STATUS_PROTOCOL_NOT_SUPPORTED, ERROR_NOT_SUPPORTED},
        {STATUS_SUCCESS, ERROR_SUCCESS},
    };
    DWORD SavedError = GetLastError();
    NTSTATUS SavedStatus = RtlGetLastNtStatus();

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        DWORD Error;
        NTSTATUS Status;

        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(Cases[Index].Status);
        Error = GetLastError();
        Status = RtlGetLastNtStatus();
        ok(Error == Cases[Index].Error && Status == Cases[Index].Status,
           "Case %u: last error %lu, last status %#lx\n", Index, Error, (ULONG)Status);
    }

    RtlSetLastWin32ErrorAndNtStatusFromNtStatus(SavedStatus);
    SetLastError(SavedError);
}

START_TEST(RtlSetLastWin32Error)
{
    static const ULONG Errors[] =
    {
        ERROR_SUCCESS, ERROR_FILE_NOT_FOUND, ERROR_ALREADY_EXISTS, ERROR_NO_MORE_ITEMS,
    };
    ULONG SavedError = RtlGetLastWin32Error();
    NTSTATUS SavedStatus = RtlGetLastNtStatus();

    RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_ACCESS_DENIED);
    for (UINT Index = 0; Index < ARRAYSIZE(Errors); ++Index)
    {
        ULONG RtlError;
        DWORD Win32Error;
        NTSTATUS Status;

        RtlSetLastWin32Error(Errors[Index]);
        RtlError = RtlGetLastWin32Error();
        Win32Error = GetLastError();
        Status = RtlGetLastNtStatus();
        ok(RtlError == Errors[Index] && Win32Error == Errors[Index] && Status == STATUS_ACCESS_DENIED,
           "Case %u: Rtl error %lu, Win32 error %lu, NT status %#lx\n",
           Index, RtlError, Win32Error, (ULONG)Status);
    }

    RtlSetLastWin32ErrorAndNtStatusFromNtStatus(SavedStatus);
    RtlSetLastWin32Error(SavedError);
}
