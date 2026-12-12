/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate explicit stdio stream locking
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <wchar.h>
#include <windows.h>

typedef struct _LOCK_THREAD_DATA
{
    FILE *Stream;
    HANDLE Started;
    HANDLE Contend;
    HANDLE BeforeAcquire;
    HANDLE Acquired;
    HANDLE AllowUnlock;
    HANDLE Released;
    HANDLE Thread;
    int AcquireErrno;
    unsigned long AcquireDosError;
    unsigned int MainLocks;
} LOCK_THREAD_DATA;

static const char ExpectedChildTrace[] =
    "child-start\n"
    "sentinel:1\n"
    "tmpfile:ok\n"
    "fixture:ok\n"
    "events:ok\n"
    "main-recursive:7:7\n"
    "nolock:120:0:7:7\n"
    "thread-create:ok\n"
    "thread-start:0\n"
    "before-acquire:0\n"
    "contention-timing:258\n"
    "acquired:0:7:7\n"
    "released:0\n"
    "post-lock:7:7\n"
    "join:0\n"
    "thread-exit:0\n"
    "close:0\n"
    "done\n";

static unsigned long DosError(void)
{
    unsigned long Value = 0;
    _get_doserrno(&Value);
    return Value;
}

static void ResetState(void)
{
    errno = 7;
    _set_doserrno(7);
}

typedef struct _SAVED_ENVIRONMENT_VARIABLE
{
    wchar_t *Value;
    DWORD Length;
    int Exists;
} SAVED_ENVIRONMENT_VARIABLE;

static const wchar_t SentinelName[] = L"UCRTBASE_LOCKFILE_SENTINEL";
static const wchar_t SentinelValue[] = L"euro-\x20ac";

static int SaveEnvironmentVariable(const wchar_t *Name, SAVED_ENVIRONMENT_VARIABLE *Saved)
{
    DWORD Capacity = 64;
    DWORD Copied;

    memset(Saved, 0, sizeof(*Saved));
    for (;;)
    {
        wchar_t *Buffer = malloc(Capacity * sizeof(wchar_t));

        if (!Buffer)
            return 0;
        SetLastError(0);
        Copied = GetEnvironmentVariableW(Name, Buffer, Capacity);
        if (Copied == 0)
        {
            if (GetLastError() == ERROR_ENVVAR_NOT_FOUND)
            {
                free(Buffer);
                return 1;
            }
            if (GetLastError() == ERROR_SUCCESS)
            {
                Buffer[0] = L'\0';
                Saved->Value = Buffer;
                Saved->Exists = 1;
                return 1;
            }
            free(Buffer);
            return 0;
        }
        if (Copied < Capacity)
        {
            Saved->Value = Buffer;
            Saved->Length = Copied;
            Saved->Exists = 1;
            return 1;
        }
        free(Buffer);
        Capacity = Copied + 1;
    }
}

static int RestoreEnvironmentVariable(const wchar_t *Name, SAVED_ENVIRONMENT_VARIABLE *Saved)
{
    int Ok;

    if (Saved->Exists)
        Ok = SetEnvironmentVariableW(Name, Saved->Value);
    else
        Ok = SetEnvironmentVariableW(Name, NULL);
    free(Saved->Value);
    memset(Saved, 0, sizeof(*Saved));
    return Ok;
}

static void WriteTrace(int TraceFd, const char *Text)
{
    if (TraceFd >= 0)
        _write(TraceFd, Text, (unsigned int)strlen(Text));
}

static void TraceFormat(int TraceFd, const char *Format, ...)
{
    char Text[256];
    va_list Arguments;
    int Length;

    va_start(Arguments, Format);
    Length = vsnprintf(Text, sizeof(Text), Format, Arguments);
    va_end(Arguments);
    if (Length < 0)
        return;
    if ((size_t)Length >= sizeof(Text))
        Length = sizeof(Text) - 1;
    _write(TraceFd, Text, (unsigned int)Length);
}

static size_t WriteTraceEnvironmentEntry(wchar_t *Destination, const char *TracePath, int PathChars)
{
    static const wchar_t TracePrefix[] = L"UCRTBASE_LOCKFILE_TRACE=";
    const size_t TracePrefixLength = sizeof(TracePrefix) / sizeof(TracePrefix[0]) - 1;

    memcpy(Destination, TracePrefix, TracePrefixLength * sizeof(*Destination));
    MultiByteToWideChar(CP_ACP, 0, TracePath, -1, Destination + TracePrefixLength, PathChars);
    return TracePrefixLength + (size_t)PathChars;
}

static int CompareEntryWithTraceName(const wchar_t *Entry)
{
    static const wchar_t TraceName[] = L"UCRTBASE_LOCKFILE_TRACE";
    const size_t TraceNameLength = sizeof(TraceName) / sizeof(TraceName[0]) - 1;
    const wchar_t *Equals = wcschr(Entry, L'=');
    size_t EntryLength = Equals ? (size_t)(Equals - Entry) : wcslen(Entry);

    return CompareStringOrdinal(Entry, (int)EntryLength, TraceName, (int)TraceNameLength, TRUE);
}

static wchar_t *BuildChildEnvironment(const char *TracePath)
{
    static const wchar_t TracePrefix[] = L"UCRTBASE_LOCKFILE_TRACE=";
    const size_t TracePrefixLength = sizeof(TracePrefix) / sizeof(TracePrefix[0]) - 1;
    wchar_t *Original;
    wchar_t *Block = NULL;
    const wchar_t *Cursor;
    size_t Total = 1;
    size_t Offset = 0;
    size_t Length;
    int PathChars;
    int TraceInserted = 0;

    Original = GetEnvironmentStringsW();
    if (!Original)
        return NULL;

    PathChars = MultiByteToWideChar(CP_ACP, 0, TracePath, -1, NULL, 0);
    if (PathChars <= 0)
    {
        FreeEnvironmentStringsW(Original);
        return NULL;
    }

    for (Cursor = Original; *Cursor; Cursor += wcslen(Cursor) + 1)
    {
        if (_wcsnicmp(Cursor, TracePrefix, TracePrefixLength) != 0)
            Total += wcslen(Cursor) + 1;
    }
    Total += TracePrefixLength + (size_t)PathChars;

    Block = malloc(Total * sizeof(*Block));
    if (Block)
    {
        for (Cursor = Original; *Cursor; Cursor += wcslen(Cursor) + 1)
        {
            if (_wcsnicmp(Cursor, TracePrefix, TracePrefixLength) != 0)
            {
                if (!TraceInserted && CompareEntryWithTraceName(Cursor) == CSTR_GREATER_THAN)
                {
                    Offset += WriteTraceEnvironmentEntry(Block + Offset, TracePath, PathChars);
                    TraceInserted = 1;
                }
                Length = wcslen(Cursor) + 1;
                memcpy(Block + Offset, Cursor, Length * sizeof(*Block));
                Offset += Length;
            }
        }
        if (!TraceInserted)
            Offset += WriteTraceEnvironmentEntry(Block + Offset, TracePath, PathChars);
        Block[Offset] = L'\0';
    }

    FreeEnvironmentStringsW(Original);
    return Block;
}

static DWORD WINAPI LockThreadProc(LPVOID Parameter)
{
    LOCK_THREAD_DATA *Data = Parameter;

    SetEvent(Data->Started);
    if (WaitForSingleObject(Data->Contend, INFINITE) != WAIT_OBJECT_0)
    {
        SetEvent(Data->Released);
        return 1;
    }

    ResetState();
    SetEvent(Data->BeforeAcquire);
    _lock_file(Data->Stream);
    Data->AcquireErrno = errno;
    Data->AcquireDosError = DosError();
    SetEvent(Data->Acquired);
    if (WaitForSingleObject(Data->AllowUnlock, INFINITE) == WAIT_OBJECT_0)
        _unlock_file(Data->Stream);
    SetEvent(Data->Released);
    return 0;
}

static void CloseFixtureEvents(LOCK_THREAD_DATA *Data)
{
    if (Data->Started)
        CloseHandle(Data->Started);
    if (Data->Contend)
        CloseHandle(Data->Contend);
    if (Data->BeforeAcquire)
        CloseHandle(Data->BeforeAcquire);
    if (Data->Acquired)
        CloseHandle(Data->Acquired);
    if (Data->AllowUnlock)
        CloseHandle(Data->AllowUnlock);
    if (Data->Released)
        CloseHandle(Data->Released);
}

static void RunLockFileChild(const char *TracePath)
{
    LOCK_THREAD_DATA *Data = NULL;
    FILE *Stream = NULL;
    DWORD Wait;
    DWORD ExitCode = 1;
    int TraceFd = _open(TracePath, _O_CREAT | _O_TRUNC | _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    int Error;
    int WriteResult;
    int FlushResult;
    int CloseResult;
    int EventsOk;
    int AbandonWorker = FALSE;
    unsigned long ThreadDosError;

    if (TraceFd < 0)
        return;
    {
        const wchar_t *Sentinel = _wgetenv(SentinelName);

        WriteTrace(TraceFd, "child-start\n");
        TraceFormat(TraceFd, "sentinel:%d\n",
                    Sentinel != NULL && wcscmp(Sentinel, SentinelValue) == 0 ? 1 : 0);
    }

    Stream = tmpfile();
    TraceFormat(TraceFd, "tmpfile:%s\n", Stream != NULL ? "ok" : "null");
    if (!Stream)
        goto Done;

    Data = calloc(1, sizeof(*Data));
    TraceFormat(TraceFd, "fixture:%s\n", Data != NULL ? "ok" : "null");
    if (!Data)
        goto Done;
    Data->Stream = Stream;

    Data->Started = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->Contend = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->BeforeAcquire = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->Acquired = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->AllowUnlock = CreateEventA(NULL, TRUE, FALSE, NULL);
    Data->Released = CreateEventA(NULL, TRUE, FALSE, NULL);
    EventsOk = Data->Started != NULL && Data->Contend != NULL && Data->BeforeAcquire != NULL &&
               Data->Acquired != NULL && Data->AllowUnlock != NULL && Data->Released != NULL;
    TraceFormat(TraceFd, "events:%s\n", EventsOk ? "ok" : "bad");
    if (!EventsOk)
        goto Done;

    ResetState();
    _lock_file(Stream);
    Data->MainLocks++;
    _lock_file(Stream);
    Data->MainLocks++;
    _unlock_file(Stream);
    Data->MainLocks--;
    Error = errno;
    ThreadDosError = DosError();
    TraceFormat(TraceFd, "main-recursive:%d:%lu\n", Error, ThreadDosError);

    WriteResult = _fputc_nolock('x', Stream);
    FlushResult = _fflush_nolock(Stream);
    Error = errno;
    ThreadDosError = DosError();
    TraceFormat(TraceFd, "nolock:%d:%d:%d:%lu\n", WriteResult, FlushResult, Error, ThreadDosError);

    Data->Thread = CreateThread(NULL, 0, LockThreadProc, Data, 0, NULL);
    TraceFormat(TraceFd, "thread-create:%s\n", Data->Thread != NULL ? "ok" : "bad");
    if (!Data->Thread)
        goto Done;

    Wait = WaitForSingleObject(Data->Started, 5000);
    TraceFormat(TraceFd, "thread-start:%lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Done;

    SetEvent(Data->Contend);
    Wait = WaitForSingleObject(Data->BeforeAcquire, 5000);
    TraceFormat(TraceFd, "before-acquire:%lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Done;

    Wait = WaitForSingleObject(Data->Acquired, 50);
    TraceFormat(TraceFd, "contention-timing:%lu\n", Wait);

    _unlock_file(Stream);
    Data->MainLocks--;
    Wait = WaitForSingleObject(Data->Acquired, 5000);
    TraceFormat(TraceFd, "acquired:%lu:%d:%lu\n", Wait, Data->AcquireErrno, Data->AcquireDosError);
    if (Wait != WAIT_OBJECT_0)
        goto Done;

    SetEvent(Data->AllowUnlock);
    Wait = WaitForSingleObject(Data->Released, 5000);
    TraceFormat(TraceFd, "released:%lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Done;

    ResetState();
    _lock_file(Stream);
    Data->MainLocks++;
    _unlock_file(Stream);
    Data->MainLocks--;
    Error = errno;
    ThreadDosError = DosError();
    TraceFormat(TraceFd, "post-lock:%d:%lu\n", Error, ThreadDosError);

Done:
    if (Data)
    {
        while (Data->MainLocks != 0)
        {
            _unlock_file(Stream);
            Data->MainLocks--;
        }
        if (Data->Contend)
            SetEvent(Data->Contend);
        if (Data->AllowUnlock)
            SetEvent(Data->AllowUnlock);
        if (Data->Thread)
        {
            Wait = WaitForSingleObject(Data->Thread, 5000);
            TraceFormat(TraceFd, "join:%lu\n", Wait);
            if (Wait == WAIT_OBJECT_0)
            {
                if (GetExitCodeThread(Data->Thread, &ExitCode))
                    TraceFormat(TraceFd, "thread-exit:%lu\n", ExitCode);
                else
                    TraceFormat(TraceFd, "thread-exit:bad\n");
                CloseHandle(Data->Thread);
            }
            else
            {
                AbandonWorker = TRUE;
                WriteTrace(TraceFd, "worker-live\n");
            }
        }
        if (!AbandonWorker)
        {
            CloseFixtureEvents(Data);
            free(Data);
        }
    }
    if (!AbandonWorker && Stream)
    {
        CloseResult = _fclose_nolock(Stream);
        TraceFormat(TraceFd, "close:%d\n", CloseResult);
    }
    WriteTrace(TraceFd, "done\n");
    _close(TraceFd);
}

START_TEST(stdio_lock_file_child)
{
    const char *TracePath = getenv("UCRTBASE_LOCKFILE_TRACE");

    if (!TracePath)
        return;
    RunLockFileChild(TracePath);
}

static void RunLockFileCase(void)
{
    char ExePath[MAX_PATH];
    char CommandLine[MAX_PATH * 2];
    char TracePath[MAX_PATH];
    wchar_t *ChildEnvironment;
    char Trace[4096] = { 0 };
    STARTUPINFOA Startup;
    PROCESS_INFORMATION Process;
    SECURITY_ATTRIBUTES Security;
    HANDLE NullHandle;
    DWORD Length;
    DWORD Wait = WAIT_FAILED;
    DWORD ExitCode = 1;
    unsigned int Attempt;
    int TraceFd;
    int TraceLength;
    int ChildFailed = TRUE;
    BOOL Created;
    SAVED_ENVIRONMENT_VARIABLE SentinelSave;

    Length = GetModuleFileNameA(NULL, ExePath, ARRAY_SIZE(ExePath));
    ok(Length != 0 && Length < ARRAY_SIZE(ExePath),
       "lock child: executable path length %lu\n", Length);
    if (Length == 0 || Length >= ARRAY_SIZE(ExePath))
        return;

    Length = GetTempPathA(ARRAY_SIZE(TracePath), TracePath);
    ok(Length != 0 && Length < ARRAY_SIZE(TracePath),
       "lock child: temporary path length %lu\n", Length);
    if (Length == 0 || Length >= ARRAY_SIZE(TracePath))
        return;

    TraceFd = -1;
    for (Attempt = 0; Attempt < 16 && TraceFd < 0; ++Attempt)
    {
        int Needed = snprintf(TracePath + Length, ARRAY_SIZE(TracePath) - Length,
                              "ucrtbase-lockfile-%lu-%lu-%u.trace",
                              GetCurrentProcessId(), GetTickCount(), Attempt);
        ok(Needed >= 0 && Length + (DWORD)Needed < ARRAY_SIZE(TracePath),
           "lock child: trace path length %d after temporary length %lu\n", Needed, Length);
        if (Needed < 0 || Length + (DWORD)Needed >= ARRAY_SIZE(TracePath))
            return;
        TraceFd = _open(TracePath, _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                        _S_IREAD | _S_IWRITE);
    }
    ok(TraceFd >= 0, "lock child: exclusive trace creation failed\n");
    if (TraceFd < 0)
        return;
    _close(TraceFd);

    memset(&Security, 0, sizeof(Security));
    Security.nLength = sizeof(Security);
    Security.bInheritHandle = TRUE;
    NullHandle = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &Security, OPEN_EXISTING, 0, NULL);
    ok(NullHandle != INVALID_HANDLE_VALUE,
       "lock child: NUL redirection handle open failed\n");
    if (NullHandle == INVALID_HANDLE_VALUE)
    {
        _unlink(TracePath);
        return;
    }

    memset(&Startup, 0, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = NullHandle;
    Startup.hStdError = NullHandle;
    memset(&Process, 0, sizeof(Process));
    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" stdio_lock_file_child", ExePath);
    if (!SaveEnvironmentVariable(SentinelName, &SentinelSave))
    {
        ok(FALSE, "lock child: sentinel environment save failed\n");
        CloseHandle(NullHandle);
        _unlink(TracePath);
        return;
    }
    if (!SetEnvironmentVariableW(SentinelName, SentinelValue))
    {
        ok(FALSE, "lock child: sentinel environment setup failed\n");
        RestoreEnvironmentVariable(SentinelName, &SentinelSave);
        CloseHandle(NullHandle);
        _unlink(TracePath);
        return;
    }
    ChildEnvironment = BuildChildEnvironment(TracePath);
    if (!RestoreEnvironmentVariable(SentinelName, &SentinelSave))
        ok(FALSE, "lock child: sentinel environment restore failed\n");
    ok(ChildEnvironment != NULL, "lock child: environment block creation failed\n");
    if (!ChildEnvironment)
    {
        CloseHandle(NullHandle);
        _unlink(TracePath);
        return;
    }
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, CREATE_UNICODE_ENVIRONMENT, ChildEnvironment, NULL, &Startup, &Process);
    free(ChildEnvironment);
    CloseHandle(NullHandle);
    ok(Created, "lock child: CreateProcess failed\n");
    if (!Created)
    {
        _unlink(TracePath);
        return;
    }

    Wait = WaitForSingleObject(Process.hProcess, 15000);
    ok(Wait == WAIT_OBJECT_0,
       "lock child: process wait result %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, 1);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    if (GetExitCodeProcess(Process.hProcess, &ExitCode) && Wait == WAIT_OBJECT_0 && ExitCode == 0)
        ChildFailed = FALSE;
    ok(!ChildFailed, "lock child: process exit %lu after wait %lu\n", ExitCode, Wait);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    TraceFd = _open(TracePath, _O_RDONLY | _O_BINARY);
    ok(TraceFd >= 0, "lock child: trace open failed\n");
    if (TraceFd >= 0)
    {
        TraceLength = _read(TraceFd, Trace, sizeof(Trace) - 1);
        _close(TraceFd);
        if (TraceLength < 0)
            TraceLength = 0;
        Trace[TraceLength] = '\0';
        ok(strstr(Trace, "contention-timing:258\n") != NULL,
           "timing observation: worker acquisition did not complete within 50 ms while the main thread held the lock\n");
        ok(strcmp(Trace, ExpectedChildTrace) == 0,
           "lock child: expected trace %s, got %s\n", ExpectedChildTrace, Trace);
    }
    _unlink(TracePath);
}

START_TEST(stdio_lock_file)
{
    ResetState();
    _lock_file(stdout);
    _unlock_file(stdout);
    ok(errno == 7 && DosError() == 7,
       "stdout lock: expected errno/doserrno 7, got %d/%lu\n", errno, DosError());

    RunLockFileCase();
}
