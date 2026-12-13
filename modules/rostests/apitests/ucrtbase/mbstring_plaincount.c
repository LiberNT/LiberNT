/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain multibyte byte and character counts
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <sys/stat.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include "mbstring_locale_testlib.h"

static const unsigned char Strings[][12] =
{
    { 0x00 },
    { 'a', 'b', 'c', 0x00 },
    { 'a', 0x82, 0xa0, 'b', 0x82, 0xa1, 'c', 0x00 },
    { 'a', 0x82, 0x00 },
    { 0x81, 0x20, 'a', 0x00 },
    { 0xa1, 0xdf, 'a', 0x00 },
    { 0x40, 0x7e, 'a', 0x00 },
    { 0xe0, 0xfc, 'a', 0x00 },
    { 0xfd, 0xfe, 'a', 0x00 }
};

typedef struct { unsigned int String; unsigned int Count; unsigned int IsNull; size_t ByteCount; size_t CharCount; int ByteError; int CharError; } PCT_ROW;
static const PCT_ROW Rows[] =
{
    { 0, 0, 0, 0, 0, 7, 7 },
    { 0, 1, 0, 0, 0, 7, 7 },
    { 0, 2, 0, 0, 0, 7, 7 },
    { 0, 3, 0, 0, 0, 7, 7 },
    { 0, 4, 0, 0, 0, 7, 7 },
    { 0, 5, 0, 0, 0, 7, 7 },
    { 0, 6, 0, 0, 0, 7, 7 },
    { 0, 7, 0, 0, 0, 7, 7 },
    { 0, 8, 0, 0, 0, 7, 7 },
    { 0, 10, 0, 0, 0, 7, 7 },
    { 1, 0, 0, 0, 0, 7, 7 },
    { 1, 1, 0, 1, 1, 7, 7 },
    { 1, 2, 0, 2, 2, 7, 7 },
    { 1, 3, 0, 3, 3, 7, 7 },
    { 1, 4, 0, 3, 3, 7, 7 },
    { 1, 5, 0, 3, 3, 7, 7 },
    { 1, 6, 0, 3, 3, 7, 7 },
    { 1, 7, 0, 3, 3, 7, 7 },
    { 1, 8, 0, 3, 3, 7, 7 },
    { 1, 10, 0, 3, 3, 7, 7 },
    { 2, 0, 0, 0, 0, 7, 7 },
    { 2, 1, 0, 1, 1, 7, 7 },
    { 2, 2, 0, 2, 2, 7, 7 },
    { 2, 3, 0, 3, 3, 7, 7 },
    { 2, 4, 0, 4, 4, 7, 7 },
    { 2, 5, 0, 5, 5, 7, 7 },
    { 2, 6, 0, 6, 6, 7, 7 },
    { 2, 7, 0, 7, 7, 7, 7 },
    { 2, 8, 0, 7, 7, 7, 7 },
    { 2, 10, 0, 7, 7, 7, 7 },
    { 3, 0, 0, 0, 0, 7, 7 },
    { 3, 1, 0, 1, 1, 7, 7 },
    { 3, 2, 0, 2, 2, 7, 7 },
    { 3, 3, 0, 2, 2, 7, 7 },
    { 3, 4, 0, 2, 2, 7, 7 },
    { 3, 5, 0, 2, 2, 7, 7 },
    { 3, 6, 0, 2, 2, 7, 7 },
    { 3, 7, 0, 2, 2, 7, 7 },
    { 3, 8, 0, 2, 2, 7, 7 },
    { 3, 10, 0, 2, 2, 7, 7 },
    { 4, 0, 0, 0, 0, 7, 7 },
    { 4, 1, 0, 1, 1, 7, 7 },
    { 4, 2, 0, 2, 2, 7, 7 },
    { 4, 3, 0, 3, 3, 7, 7 },
    { 4, 4, 0, 3, 3, 7, 7 },
    { 4, 5, 0, 3, 3, 7, 7 },
    { 4, 6, 0, 3, 3, 7, 7 },
    { 4, 7, 0, 3, 3, 7, 7 },
    { 4, 8, 0, 3, 3, 7, 7 },
    { 4, 10, 0, 3, 3, 7, 7 },
    { 5, 0, 0, 0, 0, 7, 7 },
    { 5, 1, 0, 1, 1, 7, 7 },
    { 5, 2, 0, 2, 2, 7, 7 },
    { 5, 3, 0, 3, 3, 7, 7 },
    { 5, 4, 0, 3, 3, 7, 7 },
    { 5, 5, 0, 3, 3, 7, 7 },
    { 5, 6, 0, 3, 3, 7, 7 },
    { 5, 7, 0, 3, 3, 7, 7 },
    { 5, 8, 0, 3, 3, 7, 7 },
    { 5, 10, 0, 3, 3, 7, 7 },
    { 6, 0, 0, 0, 0, 7, 7 },
    { 6, 1, 0, 1, 1, 7, 7 },
    { 6, 2, 0, 2, 2, 7, 7 },
    { 6, 3, 0, 3, 3, 7, 7 },
    { 6, 4, 0, 3, 3, 7, 7 },
    { 6, 5, 0, 3, 3, 7, 7 },
    { 6, 6, 0, 3, 3, 7, 7 },
    { 6, 7, 0, 3, 3, 7, 7 },
    { 6, 8, 0, 3, 3, 7, 7 },
    { 6, 10, 0, 3, 3, 7, 7 },
    { 7, 0, 0, 0, 0, 7, 7 },
    { 7, 1, 0, 1, 1, 7, 7 },
    { 7, 2, 0, 2, 2, 7, 7 },
    { 7, 3, 0, 3, 3, 7, 7 },
    { 7, 4, 0, 3, 3, 7, 7 },
    { 7, 5, 0, 3, 3, 7, 7 },
    { 7, 6, 0, 3, 3, 7, 7 },
    { 7, 7, 0, 3, 3, 7, 7 },
    { 7, 8, 0, 3, 3, 7, 7 },
    { 7, 10, 0, 3, 3, 7, 7 },
    { 8, 0, 0, 0, 0, 7, 7 },
    { 8, 1, 0, 1, 1, 7, 7 },
    { 8, 2, 0, 2, 2, 7, 7 },
    { 8, 3, 0, 3, 3, 7, 7 },
    { 8, 4, 0, 3, 3, 7, 7 },
    { 8, 5, 0, 3, 3, 7, 7 },
    { 8, 6, 0, 3, 3, 7, 7 },
    { 8, 7, 0, 3, 3, 7, 7 },
    { 8, 8, 0, 3, 3, 7, 7 },
    { 8, 10, 0, 3, 3, 7, 7 },
    { 0, 0, 1, 0, 0, 7, 7 },
};

#define PLAINCOUNT_TRACE_ENV "UCRTBASE_MBPLAINCOUNT_TRACE"

static int WriteTraceLine(int Fd, const char *Line)
{
    int Length = (int)strlen(Line);
    return _write(Fd, Line, Length) == Length;
}

static void RunPlainCountChild(const char *TracePath)
{
    char Line[160];
    int Fd = _open(TracePath, _O_CREAT | _O_TRUNC | _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    int LocaleSet = 0;
    int MbcpSet = 0;
    int TraceOk = 1;
    int i;

    if (Fd < 0)
        ExitProcess(2);

    LocaleSet = setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL;
    if (LocaleSet)
        MbcpSet = _setmbcp(0) == 0;
    snprintf(Line, sizeof(Line), "setup:%d:%d:%d:%d\n",
             LocaleSet, MbcpSet,
             (LocaleSet && MbcpSet) ? _getmbcp() : -1,
             (LocaleSet && MbcpSet) ? _ismbblead(0x82) : -1);
    TraceOk &= WriteTraceLine(Fd, Line);
    if (LocaleSet && MbcpSet)
    {
        for (i = 0; i < (int)(sizeof(Rows) / sizeof(Rows[0])); ++i)
        {
            const unsigned char *String;
            size_t ByteCount;
            size_t CharCount;
            int ByteError;
            int CharError;

            String = Rows[i].IsNull ? NULL : Strings[Rows[i].String];
            errno = 7;
            ByteCount = _mbsnbcnt(String, Rows[i].Count);
            ByteError = errno;
            errno = 7;
            CharCount = _mbsnccnt(String, Rows[i].Count);
            CharError = errno;
            snprintf(Line, sizeof(Line), "row:%d:%u:%d:%u:%d\n",
                     i, (unsigned int)ByteCount, ByteError,
                     (unsigned int)CharCount, CharError);
            TraceOk &= WriteTraceLine(Fd, Line);
        }
    }

    snprintf(Line, sizeof(Line), "done\n");
    TraceOk &= WriteTraceLine(Fd, Line);
    if (_close(Fd) != 0)
        TraceOk = 0;
    ExitProcess(TraceOk ? 0 : 1);
}

static int ParseSetupTrace(const char *Trace, int *LocaleSet, int *MbcpSet,
                           int *Mbcp, int *Lead)
{
    const char *Line = strstr(Trace, "setup:");
    if (!Line)
        return 0;
    return sscanf(Line, "setup:%d:%d:%d:%d", LocaleSet, MbcpSet, Mbcp, Lead) == 4;
}

static int ParseDoneTrace(const char *Trace)
{
    return strstr(Trace, "done\n") != NULL;
}

static int ParseRowTrace(const char *Trace, int Row, unsigned int *ByteCount, int *ByteError,
                         unsigned int *CharCount, int *CharError)
{
    char Prefix[24];
    const char *Line;
    int ParsedRow = -1;

    snprintf(Prefix, sizeof(Prefix), "row:%d:", Row);
    Line = strstr(Trace, Prefix);
    if (!Line)
        return 0;
    if (sscanf(Line, "row:%d:%u:%d:%u:%d", &ParsedRow, ByteCount, ByteError, CharCount, CharError) != 5)
        return 0;
    return ParsedRow == Row;
}

static int CreatePlainCountTrace(char *TracePath)
{
    DWORD Length = GetTempPathA(MAX_PATH, TracePath);
    unsigned int Attempt;

    if (Length == 0 || Length >= MAX_PATH)
        return 0;
    for (Attempt = 0; Attempt < 16; ++Attempt)
    {
        int Fd;
        int Needed = snprintf(TracePath + Length, MAX_PATH - Length,
                              "ucrtbase-plaincount-%lu-%u.trace", GetCurrentProcessId(), Attempt);
        if (Needed < 0 || Length + (DWORD)Needed >= MAX_PATH)
            return 0;
        Fd = _open(TracePath, _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                   _S_IREAD | _S_IWRITE);
        if (Fd >= 0)
        {
            _close(Fd);
            return 1;
        }
    }
    return 0;
}

START_TEST(mbstring_plaincount)
{
    char **Argv;
    char ExePath[MAX_PATH];
    char CommandLine[MAX_PATH * 2];
    char TracePath[MAX_PATH];
    char Trace[16384];
    STARTUPINFOA Startup;
    PROCESS_INFORMATION Process;
    DWORD Length;
    DWORD Wait = WAIT_FAILED;
    DWORD ExitCode = 1;
    int OriginalMbcp = _getmbcp();
    int OriginalLower = _mbctolower(0xc4);
    int TraceFd = -1;
    int TraceLength = -1;
    int SetupParsed = 0;
    int DoneParsed = 0;
    int LocaleSet = 0;
    int MbcpSet = 0;
    int Mbcp = -1;
    int Lead = -1;
    BOOL Created;
    int TraceCreated;
    int EnvironmentSet;
    int i;

    if (winetest_get_mainargs(&Argv) >= 3 && strcmp(Argv[2], "child") == 0)
    {
        const char *ChildTracePath = getenv(PLAINCOUNT_TRACE_ENV);

        if (!ChildTracePath)
            ExitProcess(2);
        RunPlainCountChild(ChildTracePath);
    }

    memset(Trace, 0, sizeof(Trace));
    Length = GetModuleFileNameA(NULL, ExePath, ARRAY_SIZE(ExePath));
    ok(Length != 0 && Length < ARRAY_SIZE(ExePath),
       "plaincount child: executable path length %lu\n", Length);
    if (Length == 0 || Length >= ARRAY_SIZE(ExePath))
        return;
    TraceCreated = CreatePlainCountTrace(TracePath);
    ok(TraceCreated, "plaincount child: trace path creation failed\n");
    if (!TraceCreated)
        return;

    memset(&Startup, 0, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    memset(&Process, 0, sizeof(Process));
    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" mbstring_plaincount child", ExePath);
    EnvironmentSet = SetEnvironmentVariableA(PLAINCOUNT_TRACE_ENV, TracePath);
    ok(EnvironmentSet, "plaincount child: trace environment setup failed\n");
    if (!EnvironmentSet)
    {
        _unlink(TracePath);
        return;
    }
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    SetEnvironmentVariableA(PLAINCOUNT_TRACE_ENV, NULL);
    ok(Created, "plaincount child: CreateProcess failed\n");
    if (!Created)
    {
        _unlink(TracePath);
        return;
    }

    Wait = WaitForSingleObject(Process.hProcess, 10000);
    ok(Wait == WAIT_OBJECT_0, "plaincount child: process wait result %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, 1);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    if (GetExitCodeProcess(Process.hProcess, &ExitCode))
        ok(ExitCode == 0, "plaincount child: process exit %lu\n", ExitCode);
    else
        ok(FALSE, "plaincount child: exit code query failed\n");
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    TraceFd = _open(TracePath, _O_RDONLY | _O_BINARY);
    ok(TraceFd >= 0, "plaincount child: trace open failed\n");
    if (TraceFd >= 0)
    {
        TraceLength = _read(TraceFd, Trace, sizeof(Trace) - 1);
        _close(TraceFd);
    }
    _unlink(TracePath);
    ok(TraceLength > 0 && TraceLength < (int)sizeof(Trace),
       "plaincount child: trace length %d\n", TraceLength);
    if (TraceLength <= 0)
        return;

    SetupParsed = ParseSetupTrace(Trace, &LocaleSet, &MbcpSet, &Mbcp, &Lead);
    ok(SetupParsed, "plaincount child: setup trace missing\n");
    if (!SetupParsed)
        return;
    ok(LocaleSet, "Japanese locale is unavailable\n");
    ok(MbcpSet, "single-byte multibyte code page selection failed\n");
    if (LocaleSet && MbcpSet)
    {
        ok(Mbcp == 0, "_getmbcp returned %d\n", Mbcp);
        ok(Lead == 0, "plain lead classification changed\n");
        for (i = 0; i < (int)(sizeof(Rows) / sizeof(Rows[0])); ++i)
        {
            unsigned int ByteCount = 0;
            unsigned int CharCount = 0;
            int ByteError = 0;
            int CharError = 0;
            int RowParsed = ParseRowTrace(Trace, i, &ByteCount, &ByteError, &CharCount, &CharError);

            ok(RowParsed, "row %d trace missing\n", i);
            if (!RowParsed)
                continue;
            ok(ByteCount == Rows[i].ByteCount, "row %d byte count %u expected %u\n", i, ByteCount, (unsigned int)Rows[i].ByteCount);
            ok(ByteError == Rows[i].ByteError, "row %d byte errno %d expected %d\n", i, ByteError, Rows[i].ByteError);
            ok(CharCount == Rows[i].CharCount, "row %d char count %u expected %u\n", i, CharCount, (unsigned int)Rows[i].CharCount);
            ok(CharError == Rows[i].CharError, "row %d char errno %d expected %d\n", i, CharError, Rows[i].CharError);
        }
    }

    DoneParsed = ParseDoneTrace(Trace);
    ok(DoneParsed, "plaincount child: completion trace missing\n");
    ok(_getmbcp() == OriginalMbcp, "parent multibyte code page changed from %d to %d\n",
       OriginalMbcp, _getmbcp());
    ok(_mbctolower(0xc4) == OriginalLower,
       "parent single-byte mapping changed from 0x%x to 0x%x\n",
       OriginalLower, _mbctolower(0xc4));
}
