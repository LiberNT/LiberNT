/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Uniscribe line-break classes at the first and last character boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static int FailMalloc;

static void *test_malloc(size_t Size)
{
    if (FailMalloc)
        return NULL;
    return malloc(Size);
}

#define malloc test_malloc
#include "subsystems/win/win32k/gdi32full/uniscribe/breaking.c"
#undef malloc
#include "subsystems/win/win32k/gdi32full/uniscribe/linebreak.c"
#include <hostwine.h>

static int ExerciseOne(WCHAR Ch)
{
    SCRIPT_LOGATTR Attr;
    SCRIPT_ANALYSIS Analysis = {0};

    BREAK_line(&Ch, 1, &Analysis, &Attr);
    return 0;
}

static int ExerciseAllocationFailure(WCHAR Ch)
{
    SCRIPT_LOGATTR Attr;
    SCRIPT_ANALYSIS Analysis = {0};
    HRESULT Result;

    FailMalloc = TRUE;
    Result = BREAK_line(&Ch, 1, &Analysis, &Attr);
    return Result == E_OUTOFMEMORY ? 0 : 2;
}

static int RunChild(int (*Func)(WCHAR), WCHAR Ch)
{
    pid_t Pid = fork();
    int Status;

    if (Pid == 0)
        _exit(Func(Ch));
    if (Pid < 0 || waitpid(Pid, &Status, 0) != Pid)
        return -1;
    if (WIFEXITED(Status) && WEXITSTATUS(Status) == 0)
        return 0;
    return 1;
}

int main(void)
{
    SCRIPT_LOGATTR Attrs[2];
    SCRIPT_ANALYSIS Analysis = {0};
    WCHAR Text[] = {'A', 'B'};

    HOST_CHECK(RunChild(ExerciseOne, L'(') == 0);
    HOST_CHECK(RunChild(ExerciseOne, L'"') == 0);
    HOST_CHECK(RunChild(ExerciseOne, 0x3005) == 0);
    HOST_CHECK(RunChild(ExerciseOne, 0x2014) == 0);
    HOST_CHECK(RunChild(ExerciseAllocationFailure, L'A') == 0);

    memset(Attrs, 0, sizeof(Attrs));
    BREAK_line(Text, 2, &Analysis, Attrs);
    HOST_CHECK(Attrs[0].fCharStop);
    HOST_CHECK(Attrs[1].fCharStop);

    return HOST_CHECK_DONE();
}
