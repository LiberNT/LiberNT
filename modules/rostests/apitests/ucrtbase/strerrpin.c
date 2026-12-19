/*
 * PROJECT:     LiberNT ucrtbase apitests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin strerror/perror exact message behavior of Windows 11.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <locale.h>
#include <wchar.h>

/* measured on Windows 11 (ucrtbase.dll) 2026-12; candidate matched bit-for-bit.
   corroborating stderr measurement: perror("ptest") with errno 2 writes
   "ptest: No such file or directory\n" (prefix-colon form), perror(NULL)
   writes the bare message, perror with errno 0 writes "zeroe: No error\n";
   the message content is pinned exactly through the _strerror rows below. */

typedef struct _SE_CASE
{
    const char *Name;
    int Errnum;
    int Error;
    const char *Msg;
} SE_CASE;

static const SE_CASE SeCases[] =
{
    { "std-0", 0, 0, "No error" },
    { "std-1", 1, 0, "Operation not permitted" },
    { "std-2", 2, 0, "No such file or directory" },
    { "std-3", 3, 0, "No such process" },
    { "std-4", 4, 0, "Interrupted function call" },
    { "std-5", 5, 0, "Input/output error" },
    { "std-6", 6, 0, "No such device or address" },
    { "std-7", 7, 0, "Arg list too long" },
    { "std-8", 8, 0, "Exec format error" },
    { "std-9", 9, 0, "Bad file descriptor" },
    { "std-10", 10, 0, "No child processes" },
    { "std-11", 11, 0, "Resource temporarily unavailable" },
    { "std-12", 12, 0, "Not enough space" },
    { "std-13", 13, 0, "Permission denied" },
    { "std-14", 14, 0, "Bad address" },
    { "std-15", 15, 0, "Unknown error" },
    { "std-16", 16, 0, "Resource device" },
    { "std-17", 17, 0, "File exists" },
    { "std-18", 18, 0, "Improper link" },
    { "std-19", 19, 0, "No such device" },
    { "std-20", 20, 0, "Not a directory" },
    { "std-21", 21, 0, "Is a directory" },
    { "std-22", 22, 0, "Invalid argument" },
    { "std-23", 23, 0, "Too many open files in system" },
    { "std-24", 24, 0, "Too many open files" },
    { "std-25", 25, 0, "Inappropriate I/O control operation" },
    { "std-26", 26, 0, "Unknown error" },
    { "std-27", 27, 0, "File too large" },
    { "std-28", 28, 0, "No space left on device" },
    { "std-29", 29, 0, "Invalid seek" },
    { "std-30", 30, 0, "Read-only file system" },
    { "std-31", 31, 0, "Too many links" },
    { "std-32", 32, 0, "Broken pipe" },
    { "std-33", 33, 0, "Domain error" },
    { "std-34", 34, 0, "Result too large" },
    { "std-35", 35, 0, "Unknown error" },
    { "std-36", 36, 0, "Resource deadlock avoided" },
    { "std-37", 37, 0, "Unknown error" },
    { "std-38", 38, 0, "Filename too long" },
    { "std-39", 39, 0, "No locks available" },
    { "std-40", 40, 0, "Function not implemented" },
    { "std-41", 41, 0, "Directory not empty" },
    { "std-42", 42, 0, "Illegal byte sequence" },
    { "std-43", 43, 0, "Unknown error" },
    { "neg1", -1, 0, "Unknown error" },
    { "big99", 99, 0, "Unknown error" },
    { "big1000", 1000, 0, "Unknown error" },
};

static const SE_CASE WeCases[] =
{
    { "wstd-0", 0, 0, "No error" },
    { "wstd-1", 1, 0, "Operation not permitted" },
    { "wstd-2", 2, 0, "No such file or directory" },
    { "wstd-3", 3, 0, "No such process" },
    { "wstd-4", 4, 0, "Interrupted function call" },
    { "wstd-5", 5, 0, "Input/output error" },
    { "w-range34", 34, 0, "Result too large" },
    { "w-unknown", 99, 0, "Unknown error" },
};

static const SE_CASE UeCases[] =
{
    { "prefix-user", 0, 2, "myprefix: No such file or directory\n" },
    { "prefix-null", 0, 2, "No such file or directory\n" },
    { "prefix-empty", 0, 2, "No such file or directory\n" },
};


static void CheckSe(const SE_CASE *row)
{
    char *ret;
    int ierr;

    errno = 0;
    ret = strerror(row->Errnum);
    ierr = errno;
    ok(!strcmp(ret, row->Msg), "%s: got [%s], expected [%s]\n", row->Name, ret, row->Msg);
    ok(ierr == row->Error, "%s: errno %d, expected %d\n", row->Name, ierr, row->Error);
}

static void CheckWe(const SE_CASE *row)
{
    wchar_t *ret;
    char narrow[256];
    int i;
    int ierr;

    errno = 0;
    ret = _wcserror(row->Errnum);
    ierr = errno;
    for (i = 0; i < 255 && ret[i]; i++)
        narrow[i] = (char)ret[i];
    narrow[i] = 0;
    ok(!strcmp(narrow, row->Msg), "%s: got [%s], expected [%s]\n", row->Name, narrow, row->Msg);
    ok(ierr == row->Error, "%s: errno %d, expected %d\n", row->Name, ierr, row->Error);
}

static void CheckUe(const SE_CASE *row)
{
    const char *prefix = strstr(row->Name, "null") ? NULL :
                         strstr(row->Name, "empty") ? "" : "myprefix";
    char *ret;
    int ierr;

    errno = row->Error;
    ret = _strerror(prefix);
    ierr = errno;
    ok(!strcmp(ret, row->Msg), "%s: got [%s], expected [%s]\n", row->Name, ret, row->Msg);
    ok(ierr == row->Error, "%s: errno %d, expected %d\n", row->Name, ierr, row->Error);
}

START_TEST(strerrpin)
{
    size_t i;

    setlocale(LC_ALL, "C");
    for (i = 0; i < sizeof(SeCases) / sizeof(SeCases[0]); i++)
        CheckSe(&SeCases[i]);
    for (i = 0; i < sizeof(WeCases) / sizeof(WeCases[0]); i++)
        CheckWe(&WeCases[i]);
    for (i = 0; i < sizeof(UeCases) / sizeof(UeCases[0]); i++)
        CheckUe(&UeCases[i]);
}
