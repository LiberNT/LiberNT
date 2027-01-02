/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that looking for the target of a shortcut leaves the error modes alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>
#include <semaphore.h>
#include "hostshell.h"
#include "dll/win32/windows.storage/linkresolve.cpp"

static UINT ProcessMode;
static unsigned int ProcessModeChanges;
static thread_local DWORD ThreadMode, LastError;
static pthread_mutex_t ModeLock = PTHREAD_MUTEX_INITIALIZER;

struct Caller
{
    PCWSTR Path;
    DWORD Before, Inside, After;
    DWORD Attributes, Error;
    HRESULT Result;
    unsigned int Probes;
    sem_t Entered, Leave;
    bool Hold;
};

static thread_local Caller *Current;

static int Slashes(PCWSTR Path)
{
    int Count = 0;

    for (; *Path; Path++)
        Count += *Path == '\\';
    return Count;
}

extern "C"
{
DWORD WINAPI GetLastError(void) { return LastError; }

UINT WINAPI GetErrorMode(void)
{
    UINT Mode;

    pthread_mutex_lock(&ModeLock);
    Mode = ProcessMode;
    pthread_mutex_unlock(&ModeLock);
    return Mode;
}

UINT WINAPI SetErrorMode(UINT Mode)
{
    UINT Old;

    pthread_mutex_lock(&ModeLock);
    Old = ProcessMode;
    ProcessMode = Mode;
    ProcessModeChanges++;
    pthread_mutex_unlock(&ModeLock);
    LastError = 0;
    return Old;
}

DWORD WINAPI GetThreadErrorMode(void) { return ThreadMode; }

BOOL WINAPI SetThreadErrorMode(DWORD Mode, LPDWORD Old)
{
    if (Old)
        *Old = ThreadMode;
    ThreadMode = Mode;
    LastError = 0;
    return TRUE;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR)
{
    if (!Current->Probes++)
    {
        Current->Inside = ThreadMode;
        if (Current->Hold)
        {
            sem_post(&Current->Entered);
            sem_wait(&Current->Leave);
        }
    }
    else
    {
        HOST_CHECK(ThreadMode == Current->Inside);
    }
    LastError = Current->Error;
    return Current->Attributes;
}

int WINAPI PathGetDriveNumberW(LPCWSTR Path) { return Path[0] && Path[1] == ':' ? Path[0] - 'A' : -1; }
BOOL WINAPI PathIsUNCW(LPCWSTR Path) { return Path[0] == '\\' && Path[1] == '\\'; }
BOOL WINAPI PathIsUNCServerW(LPCWSTR Path) { return PathIsUNCW(Path) && Slashes(Path) == 2; }
BOOL WINAPI PathIsUNCServerShareW(LPCWSTR Path) { return PathIsUNCW(Path) && Slashes(Path) == 3; }

LPWSTR WINAPI PathFindExtensionW(LPCWSTR Path)
{
    LPCWSTR Dot = NULL;

    for (; *Path; Path++)
        Dot = *Path == '\\' ? NULL : *Path == '.' ? Path : Dot;
    return (LPWSTR)(Dot ? Dot : Path);
}
}

static void *Run(void *Context)
{
    Caller *c = (Caller *)Context;
    WCHAR Path[MAX_PATH];

    Current = c;
    ThreadMode = c->Before;
    StringCchCopyW(Path, _countof(Path), c->Path);
    c->Result = CheckTarget(Path);
    c->After = ThreadMode;
    return NULL;
}

static void Start(Caller *c, pthread_t *Thread)
{
    c->Hold = true;
    sem_init(&c->Entered, 0, 0);
    sem_init(&c->Leave, 0, 0);
    pthread_create(Thread, NULL, Run, c);
    sem_wait(&c->Entered);
}

static void Finish(Caller *c, pthread_t Thread)
{
    sem_post(&c->Leave);
    pthread_join(Thread, NULL);
    sem_destroy(&c->Entered);
    sem_destroy(&c->Leave);
}

static void Overlap(PCWSTR Path, DWORD Attributes, DWORD Error, HRESULT Expected, UINT Mode, bool FirstLeavesFirst)
{
    Caller a = {}, b = {};
    pthread_t First, Second;

    a.Path = b.Path = Path;
    a.Attributes = b.Attributes = Attributes;
    a.Error = b.Error = Error;
    a.Before = 0;
    b.Before = SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX;
    ProcessMode = Mode;
    ProcessModeChanges = 0;

    Start(&a, &First);
    HOST_CHECK(GetErrorMode() == Mode);
    Start(&b, &Second);
    HOST_CHECK(GetErrorMode() == Mode);
    if (FirstLeavesFirst)
    {
        Finish(&a, First);
        HOST_CHECK(GetErrorMode() == Mode);
        Finish(&b, Second);
    }
    else
    {
        Finish(&b, Second);
        HOST_CHECK(GetErrorMode() == Mode);
        Finish(&a, First);
    }

    HOST_CHECK(GetErrorMode() == Mode);
    HOST_CHECK(ProcessModeChanges == 0);
    HOST_CHECK(a.Inside == SEM_FAILCRITICALERRORS);
    HOST_CHECK(b.Inside == (b.Before | SEM_FAILCRITICALERRORS));
    HOST_CHECK(a.After == a.Before);
    HOST_CHECK(b.After == b.Before);
    HOST_CHECK(a.Result == Expected);
    HOST_CHECK(b.Result == Expected);
}

static void Exits(DWORD Before)
{
    static const struct { PCWSTR Path; DWORD Attributes, Error; HRESULT Expected; } Cases[] =
    {
        { L"program.exe", INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_OK },
        { L"\\\\server", INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_OK },
        { L"\\\\server\\share", INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_OK },
        { L"C:\\a\\program.exe", 0x20, 0, S_OK },
        { L"C:\\a\\program.exe", INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE },
        { L"C:\\a\\program", INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE },
        { L"C:\\a\\program.exe", INVALID_FILE_ATTRIBUTES, ERROR_PATH_NOT_FOUND, S_FALSE },
        { L"C:\\a\\program.exe", INVALID_FILE_ATTRIBUTES, ERROR_ACCESS_DENIED, E_ACCESSDENIED },
        { L"\\\\server\\share\\program.exe", INVALID_FILE_ATTRIBUTES, ERROR_ACCESS_DENIED, S_OK },
        { L"\\\\server\\share\\program.exe", INVALID_FILE_ATTRIBUTES, ERROR_BAD_NETPATH, S_FALSE },
        { L"D:\\program.exe", INVALID_FILE_ATTRIBUTES, ERROR_NOT_READY, S_OK },
    };

    for (size_t i = 0; i < _countof(Cases); i++)
    {
        Caller c = {};

        c.Path = Cases[i].Path;
        c.Attributes = Cases[i].Attributes;
        c.Error = Cases[i].Error;
        c.Before = Before;
        ProcessMode = SEM_NOGPFAULTERRORBOX;
        ProcessModeChanges = 0;
        Run(&c);
        HOST_CHECK(c.Result == Cases[i].Expected);
        HOST_CHECK(c.After == Before);
        HOST_CHECK(!c.Probes || c.Inside == (Before | SEM_FAILCRITICALERRORS));
        HOST_CHECK(ProcessMode == SEM_NOGPFAULTERRORBOX);
        HOST_CHECK(ProcessModeChanges == 0);
    }
}

int main(int argc, char **argv)
{
    PCWSTR Program = L"C:\\a\\program.exe", NoExtension = L"C:\\a\\program";

    if (argc < 2 || !strcmp(argv[1], "overlap"))
    {
        Overlap(Program, INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE, 0, true);
        Overlap(Program, INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE, SEM_NOGPFAULTERRORBOX, false);
        Overlap(Program, 0x20, 0, S_OK, 0, true);
    }
    if (argc < 2 || !strcmp(argv[1], "extension"))
    {
        Overlap(NoExtension, INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE, 0, true);
        Overlap(NoExtension, INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE, SEM_NOGPFAULTERRORBOX, false);
    }
    if (argc < 2 || !strcmp(argv[1], "exits"))
    {
        Exits(0);
        Exits(SEM_FAILCRITICALERRORS);
        Exits(SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    }
    return HOST_CHECK_DONE();
}
