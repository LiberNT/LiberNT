/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FreeType name-table conversion across allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <hostcheck.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct _CPTABLEINFO CPTABLEINFO;

typedef unsigned short FT_UShort;
typedef unsigned int FT_UInt;
typedef unsigned char FT_Byte;

typedef struct FT_SfntName
{
    FT_UShort platform_id;
    FT_UShort encoding_id;
    FT_UShort language_id;
    FT_UShort name_id;
    FT_Byte *string;
    FT_UInt string_len;
} FT_SfntName;

#define TT_PLATFORM_APPLE_UNICODE 0
#define TT_PLATFORM_MACINTOSH 1
#define TT_PLATFORM_MICROSOFT 3

static BOOL FailMalloc;

static void *test_malloc(size_t Size)
{
    if (FailMalloc)
        return NULL;
    return malloc(Size);
}

static CPTABLEINFO *get_mac_code_page(const FT_SfntName *Name)
{
    return (CPTABLEINFO *)1;
}

DWORD win32u_mbtowc(CPTABLEINFO *Info, WCHAR *Dst, DWORD DstLen, const char *Src, DWORD SrcLen)
{
    DWORD Index;

    for (Index = 0; Index < DstLen && Index < SrcLen; Index++)
        Dst[Index] = (unsigned char)Src[Index];
    return Index;
}

#define malloc test_malloc
#include "freetype_copy_name.h"
#undef malloc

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
