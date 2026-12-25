/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate locale-lock ownership and recursion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

typedef void (__cdecl *LOCK_LOCALES_FN)(void);

typedef struct _LOCALE_LOCK_THREAD_DATA
{
    LOCK_LOCALES_FN LockLocalesFn;
    LOCK_LOCALES_FN UnlockLocalesFn;
    HANDLE Started;
    HANDLE Contend;
    HANDLE BeforeAcquire;
    HANDLE Acquired;
    HANDLE AllowUnlock;
    HANDLE Released;
    HANDLE Thread;
    int ScheduledContention;
    int AcquireErrno;
    unsigned long AcquireDosError;
    unsigned int MainLocks;
} LOCALE_LOCK_THREAD_DATA;

static const char LocaleLockTraceNameA[] = "UCRTBASE_THREADLOCALE_TRACE";
static const char LocaleLockSentinelNameA[] = "UCRTBASE_THREADLOCALE_SENTINEL";
static const wchar_t LocaleLockTraceName[] = L"UCRTBASE_THREADLOCALE_TRACE";
static const wchar_t LocaleLockSentinelName[] = L"UCRTBASE_THREADLOCALE_SENTINEL";
static const wchar_t LocaleLockSentinelValue[] = L"euro-\x20ac";

static const char ExpectedLocaleLockTrace[] =
    "child-start\n"
    "sentinel:1\n"
    "exports:ok\n"
    "fixture:ok\n"
    "events:ok\n"
    "schedule:ok\n"
    "thread-create:ok\n"
    "thread-start:0\n"
    "worker-schedule:ok\n"
    "main-recursive:7:7\n"
    "before-acquire:0\n"
    "pre-unlock-blocked:1\n"
    "partial-unlock-blocked:1\n"
    "acquired:0:7:7\n"
    "released:0\n"
    "post-lock:7:7\n"
    "join:0\n"
    "thread-exit:0\n"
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

static int CompareEntryName(const wchar_t *Entry, const wchar_t *Name)
{
    const wchar_t *Equals = wcschr(Entry, L'=');
    size_t EntryLength = Equals ? (size_t)(Equals - Entry) : wcslen(Entry);

    return CompareStringOrdinal(Entry, (int)EntryLength, Name, (int)wcslen(Name), TRUE);
}

static int ObserveAcquisitionBlocked(LOCALE_LOCK_THREAD_DATA *Data)
{
    DWORD AcquiredWait;
    DWORD ThreadWait;

    AcquiredWait = WaitForSingleObject(Data->Acquired, 0);
    if (AcquiredWait == WAIT_OBJECT_0)
        return 0;
    if (AcquiredWait != WAIT_TIMEOUT)
        return -1;
    ThreadWait = WaitForSingleObject(Data->Thread, 0);
    if (ThreadWait != WAIT_TIMEOUT)
        return -1;
    return Data->ScheduledContention ? 1 : -1;
}

static size_t WriteEnvironmentEntry(wchar_t *Destination, const wchar_t *Entry)
{
    size_t Length = wcslen(Entry) + 1;

    memcpy(Destination, Entry, Length * sizeof(*Destination));
    return Length;
}

static char *CopyEnvironmentValue(const char *Name)
{
    const char *Value = getenv(Name);
    char *Copy;

    if (!Value)
        return NULL;
    Copy = malloc(strlen(Value) + 1);
    if (Copy)
        memcpy(Copy, Value, strlen(Value) + 1);
    return Copy;
}

static void RestoreEnvironmentValue(const char *Name, char *Value)
{
    if (Value)
        SetEnvironmentVariableA(Name, Value);
    else
        SetEnvironmentVariableA(Name, NULL);
    free(Value);
}

static wchar_t *BuildChildEnvironment(const char *TracePath)
{
    wchar_t *Original;
    wchar_t *Block = NULL;
    wchar_t *TraceEntry = NULL;
    const wchar_t *Cursor;
    size_t Total = 1;
    size_t Offset = 0;
    size_t Length;
    size_t TraceChars;
    int PathChars;
    int TraceInserted = 0;
    int SentinelInserted = 0;

    Original = GetEnvironmentStringsW();
    if (!Original)
        return NULL;

    PathChars = MultiByteToWideChar(CP_ACP, 0, TracePath, -1, NULL, 0);
    if (PathChars <= 0)
    {
        FreeEnvironmentStringsW(Original);
        return NULL;
    }
    TraceChars = wcslen(LocaleLockTraceName) + 1 + (size_t)PathChars;
    TraceEntry = malloc(TraceChars * sizeof(*TraceEntry));
    if (!TraceEntry)
    {
        FreeEnvironmentStringsW(Original);
        return NULL;
    }
    memcpy(TraceEntry, LocaleLockTraceName, wcslen(LocaleLockTraceName) * sizeof(*TraceEntry));
    TraceEntry[wcslen(LocaleLockTraceName)] = L'=';
    MultiByteToWideChar(CP_ACP, 0, TracePath, -1,
                        TraceEntry + wcslen(LocaleLockTraceName) + 1, PathChars);

    for (Cursor = Original; *Cursor; Cursor += wcslen(Cursor) + 1)
    {
        if (CompareEntryName(Cursor, LocaleLockTraceName) != CSTR_EQUAL &&
            CompareEntryName(Cursor, LocaleLockSentinelName) != CSTR_EQUAL)
            Total += wcslen(Cursor) + 1;
    }
    Total += wcslen(TraceEntry) + 1;
    Total += wcslen(LocaleLockSentinelName) + 1 + wcslen(LocaleLockSentinelValue) + 1;

    Block = malloc(Total * sizeof(*Block));
    if (Block)
    {
        for (Cursor = Original; *Cursor; Cursor += wcslen(Cursor) + 1)
        {
            if (!SentinelInserted &&
                CompareEntryName(Cursor, LocaleLockSentinelName) == CSTR_GREATER_THAN)
            {
                memcpy(Block + Offset, LocaleLockSentinelName,
                       wcslen(LocaleLockSentinelName) * sizeof(*Block));
                Offset += wcslen(LocaleLockSentinelName);
                Block[Offset++] = L'=';
                memcpy(Block + Offset, LocaleLockSentinelValue,
                       (wcslen(LocaleLockSentinelValue) + 1) * sizeof(*Block));
                Offset += wcslen(LocaleLockSentinelValue) + 1;
                SentinelInserted = 1;
            }
            if (!TraceInserted &&
                CompareEntryName(Cursor, LocaleLockTraceName) == CSTR_GREATER_THAN)
            {
                Offset += WriteEnvironmentEntry(Block + Offset, TraceEntry);
                TraceInserted = 1;
            }
            if (CompareEntryName(Cursor, LocaleLockTraceName) != CSTR_EQUAL &&
                CompareEntryName(Cursor, LocaleLockSentinelName) != CSTR_EQUAL)
            {
                Length = wcslen(Cursor) + 1;
                memcpy(Block + Offset, Cursor, Length * sizeof(*Block));
                Offset += Length;
            }
        }
        if (!SentinelInserted)
        {
            memcpy(Block + Offset, LocaleLockSentinelName,
                   wcslen(LocaleLockSentinelName) * sizeof(*Block));
            Offset += wcslen(LocaleLockSentinelName);
            Block[Offset++] = L'=';
            memcpy(Block + Offset, LocaleLockSentinelValue,
                   (wcslen(LocaleLockSentinelValue) + 1) * sizeof(*Block));
            Offset += wcslen(LocaleLockSentinelValue) + 1;
        }
        if (!TraceInserted)
            Offset += WriteEnvironmentEntry(Block + Offset, TraceEntry);
        Block[Offset] = L'\0';
    }

    free(TraceEntry);
    FreeEnvironmentStringsW(Original);
    return Block;
}

static unsigned __stdcall LocaleLockThread(void *Argument)
{
    LOCALE_LOCK_THREAD_DATA *Data = Argument;

    SetEvent(Data->Started);
    if (WaitForSingleObject(Data->Contend, 5000) != WAIT_OBJECT_0)
    {
        SetEvent(Data->Released);
        return 1;
    }

    ResetState();
    SetEvent(Data->BeforeAcquire);
    Data->LockLocalesFn();
    Data->AcquireErrno = errno;
    Data->AcquireDosError = DosError();
    SetEvent(Data->Acquired);
    if (WaitForSingleObject(Data->AllowUnlock, 5000) == WAIT_OBJECT_0)
        Data->UnlockLocalesFn();
    SetEvent(Data->Released);
    return 0;
}

static void CloseFixtureEvents(LOCALE_LOCK_THREAD_DATA *Data)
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

static void RunLocaleLockChild(const char *TracePath)
{
    LOCALE_LOCK_THREAD_DATA *Data = NULL;
    HMODULE Ucrtbase;
    DWORD Wait;
    DWORD ExitCode = 1;
    int TraceFd = _open(TracePath, _O_CREAT | _O_TRUNC | _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    int Error;
    unsigned long ThreadDosError;
    int EventsOk;
    int Blocked;
    int AbandonWorker = 0;
    int ResumeOk = 0;
    int ScheduleOk = 0;
    DWORD_PTR ProcessAffinity = 0;
    DWORD_PTR SystemAffinity = 0;
    DWORD_PTR ThreadAffinity = 1;
    DWORD ResumeResult = 0;

    if (TraceFd < 0)
        return;
    {
        const wchar_t *Sentinel = _wgetenv(LocaleLockSentinelName);

        WriteTrace(TraceFd, "child-start\n");
        TraceFormat(TraceFd, "sentinel:%d\n",
                    Sentinel != NULL && wcscmp(Sentinel, LocaleLockSentinelValue) == 0 ? 1 : 0);
    }

    Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    if (Ucrtbase)
    {
        Data = calloc(1, sizeof(*Data));
        if (Data)
        {
            Data->LockLocalesFn = (LOCK_LOCALES_FN)GetProcAddress(Ucrtbase, "_lock_locales");
            Data->UnlockLocalesFn = (LOCK_LOCALES_FN)GetProcAddress(Ucrtbase, "_unlock_locales");
        }
    }
    TraceFormat(TraceFd, "exports:%s\n",
                Data && Data->LockLocalesFn && Data->UnlockLocalesFn ? "ok" : "bad");
    if (!Data || !Data->LockLocalesFn || !Data->UnlockLocalesFn)
        goto Done;
    TraceFormat(TraceFd, "fixture:ok\n");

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

    if (GetProcessAffinityMask(GetCurrentProcess(), &ProcessAffinity, &SystemAffinity) &&
        ProcessAffinity != 0)
        ThreadAffinity = ProcessAffinity & (0 - ProcessAffinity);
    ScheduleOk = SetThreadAffinityMask(GetCurrentThread(), ThreadAffinity) != 0 &&
                 SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL) &&
                 SetThreadPriorityBoost(GetCurrentThread(), TRUE);
    TraceFormat(TraceFd, "schedule:%s\n", ScheduleOk ? "ok" : "bad");
    if (!ScheduleOk)
        goto Done;

    Data->Thread = (HANDLE)_beginthreadex(NULL, 0, LocaleLockThread, Data,
                                          CREATE_SUSPENDED, NULL);
    if (Data->Thread)
    {
        ResumeResult = ResumeThread(Data->Thread);
        ResumeOk = ResumeResult != (DWORD)-1;
    }
    TraceFormat(TraceFd, "thread-create:%s\n",
                Data->Thread != NULL && ResumeOk ? "ok" : "bad");
    if (!Data->Thread || !ResumeOk)
        goto Done;

    Wait = WaitForSingleObject(Data->Started, 5000);
    TraceFormat(TraceFd, "thread-start:%lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Done;

    Data->ScheduledContention = ScheduleOk &&
                                SetThreadAffinityMask(Data->Thread, ThreadAffinity) != 0 &&
                                SetThreadPriority(Data->Thread, THREAD_PRIORITY_HIGHEST) &&
                                SetThreadPriorityBoost(Data->Thread, TRUE);
    TraceFormat(TraceFd, "worker-schedule:%s\n", Data->ScheduledContention ? "ok" : "bad");
    if (!Data->ScheduledContention)
        goto Done;

    ResetState();
    Data->LockLocalesFn();
    Data->MainLocks++;
    Data->LockLocalesFn();
    Data->MainLocks++;
    Error = errno;
    ThreadDosError = DosError();
    TraceFormat(TraceFd, "main-recursive:%d:%lu\n", Error, ThreadDosError);

    SetEvent(Data->Contend);
    Wait = WaitForSingleObject(Data->BeforeAcquire, 5000);
    TraceFormat(TraceFd, "before-acquire:%lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Done;

    Blocked = ObserveAcquisitionBlocked(Data);
    TraceFormat(TraceFd, "pre-unlock-blocked:%d\n", Blocked);

    Data->UnlockLocalesFn();
    Data->MainLocks--;
    Blocked = ObserveAcquisitionBlocked(Data);
    TraceFormat(TraceFd, "partial-unlock-blocked:%d\n", Blocked);

    Data->UnlockLocalesFn();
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
    Data->LockLocalesFn();
    Data->MainLocks++;
    Data->UnlockLocalesFn();
    Data->MainLocks--;
    Error = errno;
    ThreadDosError = DosError();
    TraceFormat(TraceFd, "post-lock:%d:%lu\n", Error, ThreadDosError);

Done:
    if (Data)
    {
        while (Data->MainLocks != 0)
        {
            Data->UnlockLocalesFn();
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
                AbandonWorker = 1;
                WriteTrace(TraceFd, "worker-live\n");
            }
        }
        if (!AbandonWorker)
        {
            CloseFixtureEvents(Data);
            free(Data);
        }
    }
    WriteTrace(TraceFd, "done\n");
    _close(TraceFd);
}

START_TEST(thread_locale_lock_child)
{
    const char *TracePath = getenv(LocaleLockTraceNameA);

    if (!TracePath)
        return;
    RunLocaleLockChild(TracePath);
}

static void RunLocaleLockCase(LOCK_LOCALES_FN LockLocalesFn, LOCK_LOCALES_FN UnlockLocalesFn)
{
    char ExePath[MAX_PATH];
    char CommandLine[MAX_PATH * 2];
    char TracePath[MAX_PATH];
    wchar_t *ChildEnvironment;
    char *SavedTraceValue;
    char *SavedSentinelValue;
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
    int StaleEnvironmentSet;
    int ChildFailed = TRUE;
    BOOL Created;

    (void)LockLocalesFn;
    (void)UnlockLocalesFn;

    Length = GetModuleFileNameA(NULL, ExePath, ARRAY_SIZE(ExePath));
    ok(Length != 0 && Length < ARRAY_SIZE(ExePath),
       "locale-lock child: executable path length %lu\n", Length);
    if (Length == 0 || Length >= ARRAY_SIZE(ExePath))
        return;

    Length = GetTempPathA(ARRAY_SIZE(TracePath), TracePath);
    ok(Length != 0 && Length < ARRAY_SIZE(TracePath),
       "locale-lock child: temporary path length %lu\n", Length);
    if (Length == 0 || Length >= ARRAY_SIZE(TracePath))
        return;

    TraceFd = -1;
    for (Attempt = 0; Attempt < 16 && TraceFd < 0; ++Attempt)
    {
        int Needed = snprintf(TracePath + Length, ARRAY_SIZE(TracePath) - Length,
                              "ucrtbase-threadlocale-%lu-%lu-%u.trace",
                              GetCurrentProcessId(), GetTickCount(), Attempt);
        ok(Needed >= 0 && Length + (DWORD)Needed < ARRAY_SIZE(TracePath),
           "locale-lock child: trace path length %d after temporary length %lu\n", Needed, Length);
        if (Needed < 0 || Length + (DWORD)Needed >= ARRAY_SIZE(TracePath))
            return;
        TraceFd = _open(TracePath, _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                        _S_IREAD | _S_IWRITE);
    }
    ok(TraceFd >= 0, "locale-lock child: exclusive trace creation failed\n");
    if (TraceFd < 0)
        return;
    _close(TraceFd);

    memset(&Security, 0, sizeof(Security));
    Security.nLength = sizeof(Security);
    Security.bInheritHandle = TRUE;
    NullHandle = CreateFileA("NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &Security, OPEN_EXISTING, 0, NULL);
    ok(NullHandle != INVALID_HANDLE_VALUE,
       "locale-lock child: NUL redirection handle open failed\n");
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
    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" thread_locale_lock_child", ExePath);
    SavedTraceValue = CopyEnvironmentValue(LocaleLockTraceNameA);
    SavedSentinelValue = CopyEnvironmentValue(LocaleLockSentinelNameA);
    StaleEnvironmentSet = SetEnvironmentVariableA(LocaleLockTraceNameA, "stale-review-trace") != 0;
    if (!SetEnvironmentVariableA(LocaleLockSentinelNameA, "stale-review-marker"))
        StaleEnvironmentSet = 0;
    ChildEnvironment = BuildChildEnvironment(TracePath);
    RestoreEnvironmentValue(LocaleLockTraceNameA, SavedTraceValue);
    RestoreEnvironmentValue(LocaleLockSentinelNameA, SavedSentinelValue);
    ok(StaleEnvironmentSet, "locale-lock child: inherited marker setup failed\n");
    ok(ChildEnvironment != NULL, "locale-lock child: environment block creation failed\n");
    if (!ChildEnvironment)
    {
        CloseHandle(NullHandle);
        _unlink(TracePath);
        return;
    }
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, CREATE_UNICODE_ENVIRONMENT,
                             ChildEnvironment, NULL, &Startup, &Process);
    free(ChildEnvironment);
    CloseHandle(NullHandle);
    ok(Created, "locale-lock child: CreateProcess failed\n");
    if (!Created)
    {
        _unlink(TracePath);
        return;
    }

    Wait = WaitForSingleObject(Process.hProcess, 15000);
    ok(Wait == WAIT_OBJECT_0,
       "locale-lock child: process wait result %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, 1);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    if (GetExitCodeProcess(Process.hProcess, &ExitCode) && Wait == WAIT_OBJECT_0 && ExitCode == 0)
        ChildFailed = FALSE;
    ok(!ChildFailed, "locale-lock child: process exit %lu after wait %lu\n", ExitCode, Wait);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    TraceFd = _open(TracePath, _O_RDONLY | _O_BINARY);
    ok(TraceFd >= 0, "locale-lock child: trace open failed\n");
    if (TraceFd >= 0)
    {
        TraceLength = _read(TraceFd, Trace, sizeof(Trace) - 1);
        _close(TraceFd);
        if (TraceLength < 0)
            TraceLength = 0;
        Trace[TraceLength] = '\0';
        ok(strstr(Trace, "pre-unlock-blocked:1\n") != NULL,
           "wait-chain observation: worker was not blocked in acquisition before any unlock\n");
        ok(strstr(Trace, "partial-unlock-blocked:1\n") != NULL,
           "wait-chain observation: worker did not remain blocked while one recursive lock remained\n");
        ok(strcmp(Trace, ExpectedLocaleLockTrace) == 0,
           "locale-lock child: expected trace %s, got %s\n", ExpectedLocaleLockTrace, Trace);
    }
    _unlink(TracePath);
}

START_TEST(thread_locale_lock)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    LOCK_LOCALES_FN LockLocalesFn;
    LOCK_LOCALES_FN UnlockLocalesFn;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    LockLocalesFn = (LOCK_LOCALES_FN)GetProcAddress(Ucrtbase, "_lock_locales");
    UnlockLocalesFn = (LOCK_LOCALES_FN)GetProcAddress(Ucrtbase, "_unlock_locales");
    ok(LockLocalesFn != NULL, "_lock_locales is not exported\n");
    ok(UnlockLocalesFn != NULL, "_unlock_locales is not exported\n");
    if (!LockLocalesFn || !UnlockLocalesFn)
        return;

    RunLocaleLockCase(LockLocalesFn, UnlockLocalesFn);
}
