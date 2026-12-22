/*
 * PROJECT:     LiberNT Windows Storage
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The size and file system of a drive, without waiting for a server
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <shlobj.h>
#include <debug.h>
#include "drivestate.h"

#define DRIVE_STATE_LIFETIME_MS 10000

typedef struct _REMOTE_DRIVE
{
    WCHAR Target[512];
    DRIVE_STATE State;
    ULONGLONG AnsweredAt;
    USHORT Serial;
    BOOLEAN Known;
    BOOLEAN Pending;
} REMOTE_DRIVE, *PREMOTE_DRIVE;

static SRWLOCK DriveLock = SRWLOCK_INIT;
static REMOTE_DRIVE RemoteDrives[26];

static BOOL
QueryVolume(_In_ PCWSTR Drive, _Out_ PDRIVE_STATE State)
{
    ULARGE_INTEGER Free, Total;

    ZeroMemory(State, sizeof(*State));
    if (!GetVolumeInformationW(Drive, NULL, 0, NULL, NULL, NULL, State->FileSystem, ARRAYSIZE(State->FileSystem)))
        return FALSE;
    if (GetDiskFreeSpaceExW(Drive, &Free, &Total, NULL))
    {
        State->FreeBytes = Free.QuadPart;
        State->TotalBytes = Total.QuadPart;
    }
    return TRUE;
}

static VOID
QueryRemoteDrive(_In_ ULONG Index, _In_ USHORT Serial)
{
    PREMOTE_DRIVE Entry = &RemoteDrives[Index];
    WCHAR Drive[] = { (WCHAR)(L'A' + Index), L':', L'\\', 0 };
    DRIVE_STATE State;
    BOOLEAN Known, Changed = FALSE;

    Known = QueryVolume(Drive, &State) != FALSE;
    AcquireSRWLockExclusive(&DriveLock);
    if (Entry->Serial == Serial)
    {
        ASSERT(Entry->Pending);
        Changed = Entry->Known != Known || memcmp(&Entry->State, &State, sizeof(State)) != 0;
        Entry->State = State;
        Entry->Known = Known;
        Entry->AnsweredAt = GetTickCount64();
        Entry->Pending = FALSE;
    }
    ReleaseSRWLockExclusive(&DriveLock);
    if (Changed)
        SHChangeNotify(SHCNE_FREESPACE, SHCNF_DWORD, UlongToPtr(1UL << Index), NULL);
}

static DWORD WINAPI
RemoteDriveThread(_In_ PVOID Parameter)
{
    ULONG Request = PtrToUlong(Parameter);
    HMODULE Module;

    QueryRemoteDrive(LOWORD(Request), HIWORD(Request));
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (PCWSTR)RemoteDriveThread, &Module))
        FreeLibraryAndExitThread(Module, 0);
    return 0;
}

static BOOL
StartRemoteDriveThread(_In_ ULONG Index, _In_ USHORT Serial)
{
    HMODULE Module;
    HANDLE Thread;

    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (PCWSTR)RemoteDriveThread, &Module))
        return FALSE;
    Thread = CreateThread(NULL, 0, RemoteDriveThread, UlongToPtr(MAKELONG(Index, Serial)), 0, NULL);
    if (Thread == NULL)
    {
        FreeLibrary(Module);
        return FALSE;
    }
    CloseHandle(Thread);
    return TRUE;
}

BOOL
ShellGetDriveState(_In_ PCWSTR Drive, _Out_ PDRIVE_STATE State)
{
    WCHAR Letter[] = { Drive[0], L':', 0 }, Target[ARRAYSIZE(RemoteDrives->Target)];
    ULONG Index = (Drive[0] | 0x20) - L'a';
    PREMOTE_DRIVE Entry;
    BOOLEAN Known, Start;
    USHORT Serial;

    ZeroMemory(State, sizeof(*State));
    if (Index >= ARRAYSIZE(RemoteDrives))
        return FALSE;
    if (GetDriveTypeW(Drive) != DRIVE_REMOTE)
        return QueryVolume(Drive, State);
    if (!QueryDosDeviceW(Letter, Target, ARRAYSIZE(Target)))
        return FALSE;

    Entry = &RemoteDrives[Index];
    AcquireSRWLockExclusive(&DriveLock);
    if (wcscmp(Entry->Target, Target) != 0)
    {
        /* the letter leads elsewhere: a question that is still open is about the old place */
        wcscpy(Entry->Target, Target);
        ZeroMemory(&Entry->State, sizeof(Entry->State));
        Entry->Known = FALSE;
        Entry->Pending = FALSE;
        Entry->Serial++;
    }
    Start = !Entry->Pending && (!Entry->Known || GetTickCount64() - Entry->AnsweredAt >= DRIVE_STATE_LIFETIME_MS);
    if (Start)
        Entry->Pending = TRUE;
    Known = Entry->Known;
    *State = Entry->State;
    Serial = Entry->Serial;
    ReleaseSRWLockExclusive(&DriveLock);

    if (Start && !StartRemoteDriveThread(Index, Serial))
    {
        AcquireSRWLockExclusive(&DriveLock);
        if (Entry->Serial == Serial)
            Entry->Pending = FALSE;
        ReleaseSRWLockExclusive(&DriveLock);
    }
    return Known;
}
