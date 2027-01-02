/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FreeType name-table conversion across allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#undef __APPLE__

static int FailMalloc;

static void *test_malloc(size_t Size)
{
    if (FailMalloc)
        return NULL;
    return malloc(Size);
}

#define malloc test_malloc
#include "subsystems/win/win32k/fontdrvhost/freetype.c"
#undef malloc
#include <hostwine.h>

CPTABLEINFO *get_cptable(WORD CodePage)
{
    static CPTABLEINFO Table;

    HOST_CHECK(CodePage == 10000);
    return &Table;
}

DWORD win32u_mbtowc(CPTABLEINFO *Info, WCHAR *Dst, DWORD DstLen, const char *Src, DWORD SrcLen)
{
    DWORD Index;

    for (Index = 0; Index < DstLen && Index < SrcLen; Index++)
        Dst[Index] = (unsigned char)Src[Index];
    return Index;
}

static int ExerciseMicrosoftFailure(void)
{
    static FT_Byte Bytes[] = {0, 'A'};
    FT_SfntName Name = {TT_PLATFORM_MICROSOFT, 0, 0, 0, Bytes, sizeof(Bytes)};
    WCHAR *Result;

    FailMalloc = TRUE;
    Result = copy_name_table_string(&Name);
    return Result == NULL ? 0 : 2;
}

static int ExerciseMacintoshFailure(void)
{
    static FT_Byte Bytes[] = {'A'};
    FT_SfntName Name = {TT_PLATFORM_MACINTOSH, 0, 0, 0, Bytes, sizeof(Bytes)};
    WCHAR *Result;

    FailMalloc = TRUE;
    Result = copy_name_table_string(&Name);
    return Result == NULL ? 0 : 2;
}

static int RunChild(int (*Func)(void))
{
    pid_t Pid = fork();
    int Status;

    if (Pid == 0)
        _exit(Func());
    if (Pid < 0 || waitpid(Pid, &Status, 0) != Pid)
        return -1;
    if (WIFEXITED(Status) && WEXITSTATUS(Status) == 0)
        return 0;
    return 1;
}

int main(void)
{
    static FT_Byte Bytes[] = {0, 'A', 0, 'B'};
    FT_SfntName Name = {TT_PLATFORM_MICROSOFT, 0, 0, 0, Bytes, sizeof(Bytes)};
    WCHAR *Result;

    HOST_CHECK(RunChild(ExerciseMicrosoftFailure) == 0);
    HOST_CHECK(RunChild(ExerciseMacintoshFailure) == 0);

    FailMalloc = FALSE;
    Result = copy_name_table_string(&Name);
    HOST_CHECK(Result != NULL);
    if (Result)
    {
        HOST_CHECK(Result[0] == 'A');
        HOST_CHECK(Result[1] == 'B');
        HOST_CHECK(Result[2] == 0);
        free(Result);
    }

    return HOST_CHECK_DONE();
}
