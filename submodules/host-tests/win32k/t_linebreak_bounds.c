/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Uniscribe line-break classes at the first and last character boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <hostcheck.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define TRACE(...) do { } while (0)
typedef struct tag_SCRIPT_STATE {
  WORD uBidiLevel		:5;
  WORD fOverrideDirection	:1;
  WORD fInhibitSymSwap		:1;
  WORD fCharShape		:1;
  WORD fDigitSubstitute		:1;
  WORD fInhibitLigate		:1;
  WORD fDisplayZWG		:1;
  WORD fArabicNumContext	:1;
  WORD fGcpClusters		:1;
  WORD fReserved		:1;
  WORD fEngineReserved		:2;
} SCRIPT_STATE;

typedef struct tag_SCRIPT_ANALYSIS {
  WORD eScript			:10;
  WORD fRTL			:1;
  WORD fLayoutRTL		:1;
  WORD fLinkBefore		:1;
  WORD fLinkAfter		:1;
  WORD fLogicalOrder		:1;
  WORD fNoGlyphIndex		:1;
  SCRIPT_STATE 	s;
} SCRIPT_ANALYSIS;

typedef struct tag_SCRIPT_LOGATTR {
  BYTE    fSoftBreak      :1;
  BYTE    fWhiteSpace     :1;
  BYTE    fCharStop       :1;
  BYTE    fWordStop       :1;
  BYTE    fInvalid        :1;
  BYTE    fReserved       :3;
} SCRIPT_LOGATTR;

#define TRACE_ON(channel) 0
#define get_table_entry_32(table, ch) test_linebreak_class(ch)

static short test_linebreak_class(WCHAR Ch);
static const unsigned short wine_linebreak_table[1] = {0};
static BOOL FailMalloc;

static void *test_malloc(size_t Size)
{
    if (FailMalloc)
        return NULL;
    return malloc(Size);
}

#define malloc test_malloc
#include "linebreak_code.h"
#undef malloc

static short test_linebreak_class(WCHAR Ch)
{
    switch (Ch)
    {
    case L'(':
        return b_OP;
    case L'"':
        return b_QU;
    case 0x3005:
        return b_NS;
    case 0x2014:
        return b_B2;
    case L' ':
        return b_SP;
    default:
        return b_AL;
    }
}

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
