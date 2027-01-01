/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stand-ins that the tests of monohost.dll share; include it behind the tested file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostcheck.h>
#include <sys/wait.h>
#include <unistd.h>

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *h, const char *f, const char *u, const int l,
                const char *t, ...) { return 0; }
const char *wine_dbgstr_wn(const WCHAR *s, int n) { return ""; }
const char *wine_dbg_sprintf(const char *f, ...) { return ""; }

INT WINAPI lstrlenW(LPCWSTR s) { INT n = 0; while (s[n]) n++; return n; }
LPWSTR WINAPI lstrcpyW(LPWSTR d, LPCWSTR s) { memcpy(d, s, (lstrlenW(s) + 1) * sizeof(WCHAR)); return d; }
LPWSTR WINAPI lstrcatW(LPWSTR d, LPCWSTR s) { lstrcpyW(d + lstrlenW(d), s); return d; }

/* One text of a given length, in one of a few buffers */
static const WCHAR *
Text(const WCHAR *Before, int Length, const WCHAR *After)
{
    static WCHAR Buffers[4][1100];
    static int Next;
    WCHAR *Buffer = Buffers[Next++ % 4], *End;

    lstrcpyW(Buffer, Before);
    for (End = Buffer + lstrlenW(Buffer); End < Buffer + Length; End++)
        *End = 'n';
    lstrcpyW(End, After);
    return Buffer;
}

/* Each case in a process of its own, as a write past a buffer ends it */
static void
Run(const char *What, void (*Case)(int), int First, int Last)
{
    int i, Status;
    pid_t Child;

    for (i = First; i <= Last; i++)
    {
        fflush(NULL);
        Child = fork();
        if (Child == 0)
        {
            HostCheckFailures = 0;
            Case(i);
            _exit(HostCheckFailures != 0);
        }
        HOST_CHECK(Child > 0 && waitpid(Child, &Status, 0) == Child);
        HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s, %d", What, i);
    }
}
