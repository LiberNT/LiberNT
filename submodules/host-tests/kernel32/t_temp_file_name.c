/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GetTempFileName with names that are taken, being deleted or denied
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include "dll/win32/kernel32/client/file/filenames.c"
#include <hostcheck.h>

typedef enum { FREE, TAKEN, DIRECTORY, PENDING, GONE, DENIED, BROKEN } STATE;

static struct { ULONG Count; STATE State; } Names;
static DWORD LastError, Tick;
static ULONG Creates, Closes;
static WCHAR Created[8][MAX_PATH];

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
DWORD WINAPI GetTickCount(VOID) { return Tick; }
VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME Time) { Time->dwLowDateTime = Tick; Time->dwHighDateTime = 0; }
BOOL WINAPI CloseHandle(HANDLE Handle) { Closes++; return TRUE; }

static BOOL IsName(PCWSTR Path) { return wcsstr(Path, L".tmp") != NULL; }

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    static const DWORD Errors[] = { NO_ERROR, ERROR_FILE_EXISTS, ERROR_ACCESS_DENIED, ERROR_ACCESS_DENIED,
                                    ERROR_ACCESS_DENIED, ERROR_ACCESS_DENIED, ERROR_DISK_FULL };
    ULONG Index = Creates++;

    HOST_CHECK(IsName(Name) && Disposition == CREATE_NEW);
    if (Index < RTL_NUMBER_OF(Created))
        wcscpy(Created[Index], Name);
    LastError = Index < Names.Count ? Errors[Names.State] : NO_ERROR;
    return LastError ? INVALID_HANDLE_VALUE : (HANDLE)&Names;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Name)
{
    if (!IsName(Name))
        return FILE_ATTRIBUTE_DIRECTORY;
    if (Names.State == DIRECTORY)
        return FILE_ATTRIBUTE_DIRECTORY;
    LastError = Names.State == PENDING ? ERROR_ACCESS_DENIED : ERROR_FILE_NOT_FOUND;
    return INVALID_FILE_ATTRIBUTES;
}

static UINT Get(STATE State, ULONG Count, PWSTR Name)
{
    Names.State = State;
    Names.Count = Count;
    Creates = Closes = 0;
    LastError = NO_ERROR;
    memset(Created, 0, sizeof(Created));
    return GetTempFileNameW(L"C:\\t", L"abc", 0, Name);
}

int main(void)
{
    static const struct { PCSTR Name; STATE State; ULONG Taken, Offset, Creates; } Cases[] =
    {
        { "free", FREE, 0, 0, 1 }, { "a file", TAKEN, 1, 1, 2 }, { "files", TAKEN, 300, 300, 301 },
        { "a directory", DIRECTORY, 1, 1, 2 }, { "directories", DIRECTORY, 300, 300, 301 },
        { "a file being deleted", PENDING, 1, 1, 2 }, { "files being deleted", PENDING, 300, 300, 301 },
        { "a file that was just deleted", GONE, 1, 0, 2 },
    };
    ULONG i, Calls = 0;
    WCHAR Name[MAX_PATH], Expected[MAX_PATH];
    UINT Id;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Tick = 0x12340100 + i * 0x500;
        Calls = i == 0 ? 0 : Calls + Cases[i - 1].Offset + 1;
        Id = Get(Cases[i].State, Cases[i].Taken, Name);
        HOST_CHECK_MSG(Id == (USHORT)(Tick + Calls + Cases[i].Offset), "%s: id %x, expected %x, error %u", Cases[i].Name, Id,
                       (USHORT)(Tick + Calls + Cases[i].Offset), LastError);
        HOST_CHECK_MSG(Creates == Cases[i].Creates && Closes == 1, "%s: %u creates, %u closes", Cases[i].Name, Creates, Closes);
        if (Id == 0)
            continue;
        BasepFormatTempId(Expected, (USHORT)Id);
        HOST_CHECK(wcsncmp(Name, L"C:\\t\\abc", 8) == 0 && wcscmp(Name + 8, Expected) == 0);
    }

    Calls += Cases[i - 1].Offset + 1;

    /* the name that was refused does not exist, so no other one will do */
    Id = Get(DENIED, MAXULONG, Name);
    HOST_CHECK_MSG(Id == 0 && LastError == ERROR_ACCESS_DENIED, "denied: id %x, error %u", Id, LastError);
    HOST_CHECK_MSG(Creates == 2 && wcscmp(Created[0], Created[1]) == 0, "denied: %u creates", Creates);
    Calls++;
    Id = Get(BROKEN, MAXULONG, Name);
    HOST_CHECK_MSG(Id == 0 && LastError == ERROR_DISK_FULL && Creates == 1, "full: id %x, error %u", Id, LastError);
    Calls++;

    /* 0 stands for a failure */
    Tick = 0x10000 - Calls;
    Id = Get(FREE, 0, Name);
    HOST_CHECK_MSG(Id == 1 && Creates == 1, "past the last id: %x", Id);

    Id = Get(TAKEN, MAXULONG, Name);
    HOST_CHECK_MSG(Id == 0 && LastError == ERROR_FILE_EXISTS, "all taken: id %x, error %u", Id, LastError);
    return HOST_CHECK_DONE();
}
