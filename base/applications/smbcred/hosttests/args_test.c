/*
 * PROJECT:     LiberNT SMB client prompt helper
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Host unit test of the command line split of smbcred.c (SMBCRED_HOST_TEST): the
 *              rules of CommandLineToArgvW, which the engine's launch line relies on
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Built and run on the host: cc -DSMBCRED_HOST_TEST -I.. args_test.c
 * One line per check; a non-zero exit when any check fails.
 */
#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>

#define SMBCRED_HOST_TEST
#include "../smbcred.c"

static int Failures = 0;

#define CHECK(Condition, Name) \
    do { if (Condition) printf("ok   %s\n", Name); else { Failures++; printf("FAIL %s\n", Name); } } while (0)

/* the line split into Args; the count, and 1 when the Count strings that follow are what came out */
static int
SplitIs(LPCWSTR Line, int Max, int Count, ...)
{
    WCHAR Copy[SMBCRED_MAX_COMMAND], *Args[SMBCRED_MAX_ARGS];
    va_list Expected;
    int Got = SplitCommandLine(Line, Copy, Args, Max), i, Same = Got == Count;

    va_start(Expected, Count);
    for (i = 0; Same && i < Count; i++)
        Same = wcscmp(Args[i], va_arg(Expected, LPCWSTR)) == 0;
    va_end(Expected);
    return Same;
}

int main(void)
{
    /* the engine's launch line (creds.c SmbcCredPrompt), with the answer file in quotes */
    CHECK(SplitIs(L"\"C:\\system32\\smbcred.exe\" --pipe \\\\.\\pipe\\smbc-cred-123-1 --server 10.0.2.2 --test \"C:\\ans.txt\"",
                  SMBCRED_MAX_ARGS, 7, L"C:\\system32\\smbcred.exe", L"--pipe", L"\\\\.\\pipe\\smbc-cred-123-1",
                  L"--server", L"10.0.2.2", L"--test", L"C:\\ans.txt"), "launch line: the program, three switches, the path with a quote dropped");
    CHECK(SplitIs(L"\"C:\\Program Files\\smbcred.exe\" --server srv", SMBCRED_MAX_ARGS, 3,
                  L"C:\\Program Files\\smbcred.exe", L"--server", L"srv"), "program name: in quotes, a blank inside is kept");
    CHECK(SplitIs(L"C:\\system32\\smbcred.exe --server srv", SMBCRED_MAX_ARGS, 3,
                  L"C:\\system32\\smbcred.exe", L"--server", L"srv"), "program name: without quotes, backslashes plain");
    CHECK(SplitIs(L"  \"x.exe\"   --server\tsrv  ", SMBCRED_MAX_ARGS, 3, L"x.exe", L"--server", L"srv"),
          "blanks and tabs around and between arguments are dropped");
    CHECK(SplitIs(L"\"x.exe\" --pipe \\\\.\\pipe\\smbc-cred-1-1", SMBCRED_MAX_ARGS, 3, L"x.exe", L"--pipe",
                  L"\\\\.\\pipe\\smbc-cred-1-1"), "a pipe name's backslashes are literal");

    /* the backslash rules before a quote, after the program name */
    CHECK(SplitIs(L"x a\\\"b", SMBCRED_MAX_ARGS, 2, L"x", L"a\"b"), "one backslash before a quote: a literal quote");
    CHECK(SplitIs(L"x a\\\\\"b", SMBCRED_MAX_ARGS, 2, L"x", L"a\\b"), "two backslashes before a quote: one backslash, the quote toggles");
    CHECK(SplitIs(L"x a\\\\\\\"b", SMBCRED_MAX_ARGS, 2, L"x", L"a\\\"b"), "three backslashes before a quote: one and a literal quote");
    CHECK(SplitIs(L"x a\\\\\\\\b", SMBCRED_MAX_ARGS, 2, L"x", L"a\\\\\\\\b"), "four backslashes not before a quote are four");
    CHECK(SplitIs(L"x a\\\\ ", SMBCRED_MAX_ARGS, 2, L"x", L"a\\\\"), "backslashes before a blank are literal");
    CHECK(SplitIs(L"x \"a b\"", SMBCRED_MAX_ARGS, 2, L"x", L"a b"), "a quoted blank is kept");
    CHECK(SplitIs(L"x \"a\"\"b\"", SMBCRED_MAX_ARGS, 2, L"x", L"a\"b"), "two quotes inside a quoted argument are a literal quote");
    CHECK(SplitIs(L"x \"\"\"a\"\"\"", SMBCRED_MAX_ARGS, 2, L"x", L"\"a\""), "three quotes each side: the inner pair is the literal");
    CHECK(SplitIs(L"x \"ab\"cd", SMBCRED_MAX_ARGS, 2, L"x", L"abcd"), "a quoted and an unquoted piece make one argument");
    CHECK(SplitIs(L"x \"abc", SMBCRED_MAX_ARGS, 2, L"x", L"abc"), "an unterminated quote ends at the line's end");
    CHECK(SplitIs(L"x \"\"", SMBCRED_MAX_ARGS, 2, L"x", L""), "two quotes alone are an empty argument");

    /* the count and the limit */
    {
        WCHAR Copy[SMBCRED_MAX_COMMAND], *Args[SMBCRED_MAX_ARGS];

        CHECK(SplitCommandLine(L"", Copy, Args, SMBCRED_MAX_ARGS) == 0, "an empty line has no argument");
        CHECK(SplitCommandLine(L"   ", Copy, Args, SMBCRED_MAX_ARGS) == 0, "blanks alone have no argument");
        CHECK(SplitCommandLine(L"x", Copy, Args, SMBCRED_MAX_ARGS) == 1, "a program name alone is one argument");
    }
    CHECK(SplitIs(L"x a b c", 2, 2, L"x", L"a"), "the array's limit stops the split");

    printf("%s: %d failures\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures ? 1 : 0;
}
