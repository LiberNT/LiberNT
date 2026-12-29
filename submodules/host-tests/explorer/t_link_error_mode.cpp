/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that looking for the target of a shortcut leaves the error modes alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

namespace
{
typedef int32_t HRESULT, BOOL;
typedef uint32_t DWORD, UINT, *LPDWORD;
typedef wchar_t WCHAR, *PWSTR, *LPWSTR;
typedef const wchar_t *PCWSTR, *LPCWSTR;

static_assert(sizeof(WCHAR) == 2, "the test needs a 16-bit WCHAR");

#define S_OK ((HRESULT)0)
#define S_FALSE ((HRESULT)1)
#define E_ACCESSDENIED ((HRESULT)0x80070005)
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define UNICODE_NULL ((WCHAR)0)
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#define SUCCEEDED(hr) ((hr) >= 0)
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_ACCESS_DENIED 5
#define ERROR_INVALID_DRIVE 15
#define ERROR_NOT_READY 21
#define ERROR_BAD_NETPATH 53
#define ERROR_BAD_NET_NAME 67
#define ERROR_INVALID_NAME 123
#define ERROR_BAD_PATHNAME 161
#define ERROR_NETWORK_UNREACHABLE 1231
#define ERROR_HOST_UNREACHABLE 1232
#define SEM_FAILCRITICALERRORS 1
#define SEM_NOGPFAULTERRORBOX 2
#define SEM_NOOPENFILEERRORBOX 0x8000
#define WHICH_DEFAULT 0x3f

UINT ProcessMode;
unsigned int ProcessModeChanges;
thread_local DWORD ThreadMode, LastError;
pthread_mutex_t Lock = PTHREAD_MUTEX_INITIALIZER;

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

thread_local Caller *Current;

size_t wcslen(PCWSTR s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

DWORD GetLastError() { return LastError; }

UINT GetErrorMode()
{
    pthread_mutex_lock(&Lock);
    UINT Mode = ProcessMode;
    pthread_mutex_unlock(&Lock);
    return Mode;
}

UINT SetErrorMode(UINT Mode)
{
    pthread_mutex_lock(&Lock);
    UINT Old = ProcessMode;
    ProcessMode = Mode;
    ProcessModeChanges++;
    pthread_mutex_unlock(&Lock);
    LastError = 0;
    return Old;
}

DWORD GetThreadErrorMode() { return ThreadMode; }

BOOL SetThreadErrorMode(DWORD Mode, LPDWORD Old)
{
    if (Old) *Old = ThreadMode;
    ThreadMode = Mode;
    LastError = 0;
    return TRUE;
}

DWORD GetFileAttributesW(PCWSTR)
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

int PathGetDriveNumberW(PCWSTR s) { return s[0] && s[1] == ':' ? s[0] - 'A' : -1; }
BOOL PathIsUNCW(PCWSTR s) { return s[0] == '\\' && s[1] == '\\'; }
int Slashes(PCWSTR s)
{
    int n = 0;
    for (; *s; s++) n += *s == '\\';
    return n;
}
BOOL PathIsUNCServerW(PCWSTR s) { return PathIsUNCW(s) && Slashes(s) == 2; }
BOOL PathIsUNCServerShareW(PCWSTR s) { return PathIsUNCW(s) && Slashes(s) == 3; }

PWSTR PathFindExtensionW(PCWSTR s)
{
    PCWSTR Dot = NULL;
    for (; *s; s++)
    {
        if (*s == '\\') Dot = NULL;
        else if (*s == '.') Dot = s;
    }
    return (PWSTR)(Dot ? Dot : s);
}

BOOL PathFileExistsDefExtW(PWSTR s, DWORD)
{
    UINT Old = SetErrorMode(SEM_FAILCRITICALERRORS);
    DWORD Attributes = GetFileAttributesW(s);
    SetErrorMode(Old);
    return Attributes != INVALID_FILE_ATTRIBUTES;
}

HRESULT StringCchCopyW(PWSTR d, size_t n, PCWSTR s)
{
    size_t i = 0;
    for (; s[i] && i + 1 < n; i++) d[i] = s[i];
    d[i] = 0;
    return s[i] ? (HRESULT)0x8007007a : S_OK;
}

#include "link_error_mode.inc"

void *Run(void *Context)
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

void Start(Caller *c, pthread_t *Thread)
{
    c->Hold = true;
    sem_init(&c->Entered, 0, 0);
    sem_init(&c->Leave, 0, 0);
    pthread_create(Thread, NULL, Run, c);
    sem_wait(&c->Entered);
}

void Finish(Caller *c, pthread_t Thread)
{
    sem_post(&c->Leave);
    pthread_join(Thread, NULL);
    sem_destroy(&c->Entered);
    sem_destroy(&c->Leave);
}

void Overlap(PCWSTR Path, DWORD Attributes, DWORD Error, HRESULT Expected, UINT Mode, bool FirstLeavesFirst)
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

void Exits(DWORD Before)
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
}

int main(int argc, char **argv)
{
    PCWSTR Program = L"C:\\a\\program.exe", NoExtension = L"C:\\a\\program";

    if (argc == 2 && !strcmp(argv[1], "overlap"))
    {
        Overlap(Program, INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE, 0, true);
        Overlap(Program, INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE, SEM_NOGPFAULTERRORBOX, false);
        Overlap(Program, 0x20, 0, S_OK, 0, true);
    }
    else if (argc == 2 && !strcmp(argv[1], "extension"))
    {
        Overlap(NoExtension, INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE, 0, true);
        Overlap(NoExtension, INVALID_FILE_ATTRIBUTES, ERROR_FILE_NOT_FOUND, S_FALSE, SEM_NOGPFAULTERRORBOX, false);
    }
    else if (argc == 2 && !strcmp(argv[1], "exits"))
    {
        Exits(0);
        Exits(SEM_FAILCRITICALERRORS);
        Exits(SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    }
    else
    {
        return 2;
    }

    printf("%u checks, %u failures\n", HostChecks, HostCheckFailures);
    return HostCheckFailures ? 1 : 0;
}
