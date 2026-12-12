/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT error-table and thread identity accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
    int Index;
    const char *Text;
} ERR_ROW;

static const ERR_ROW Rows[] =
{
    { 0, "No error" },
    { 1, "Operation not permitted" },
    { 2, "No such file or directory" },
    { 9, "Bad file descriptor" },
    { 12, "Not enough space" },
    { 13, "Permission denied" },
    { 22, "Invalid argument" },
    { 24, "Too many open files" },
    { 28, "No space left on device" },
    { 33, "Domain error" },
    { 34, "Result too large" },
    { 38, "Filename too long" },
    { 42, "Illegal byte sequence" },
    { 43, "Unknown error" },
};

START_TEST(global_misc_accessors)
{
    int *NErr = __sys_nerr();
    char **ErrList = __sys_errlist();
    unsigned long ThreadId;
    uintptr_t ThreadHandle;
    unsigned int Index;
    int Error;

    ok(NErr != NULL, "sys_nerr accessor returned null\n");
    ok(ErrList != NULL, "sys_errlist accessor returned null\n");
    if (!NErr || !ErrList)
        return;

    errno = 7;
    ok(__sys_nerr() == NErr, "sys_nerr pointer unstable\n");
    ok(__sys_errlist() == ErrList, "sys_errlist pointer unstable\n");
    Error = errno;
    ok(Error == 7, "error accessor errno %d\n", Error);
    ok(*NErr == 43, "sys_nerr %d expected 43 with index 43 as the trailing unknown-error entry\n", *NErr);

    if (*NErr == 43)
    {
        for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
        {
            ok(ErrList[Rows[Index].Index] != NULL, "error %d null\n", Rows[Index].Index);
            if (ErrList[Rows[Index].Index])
                ok(!strcmp(ErrList[Rows[Index].Index], Rows[Index].Text),
                   "error %d text %s expected %s\n", Rows[Index].Index, ErrList[Rows[Index].Index], Rows[Index].Text);
        }
    }

    errno = 7;
    ThreadId = __threadid();
    ThreadHandle = __threadhandle();
    Error = errno;
    ok(ThreadId == GetCurrentThreadId(), "threadid %lu expected %lu\n", ThreadId, GetCurrentThreadId());
    ok(ThreadHandle == (uintptr_t)GetCurrentThread(), "threadhandle %p expected %p\n", (void *)ThreadHandle, GetCurrentThread());
    ok(__threadid() == ThreadId, "threadid unstable\n");
    ok(__threadhandle() == ThreadHandle, "threadhandle unstable\n");
    ok(Error == 7, "thread accessor errno %d\n", Error);
}
