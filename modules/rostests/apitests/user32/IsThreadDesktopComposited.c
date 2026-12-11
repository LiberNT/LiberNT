/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the desktop composition query
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "precomp.h"

typedef BOOL (WINAPI *IS_THREAD_DESKTOP_COMPOSITED)(VOID);

typedef struct
{
    HDESK Desktop;
    IS_THREAD_DESKTOP_COMPOSITED Query;
} DESKTOP_TEST;

static VOID
CheckComposition(IS_THREAD_DESKTOP_COMPOSITED Query, const char *Desktop)
{
    BOOL Composited;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Composited = Query();
    Error = GetLastError();
    trace("%s desktop composition: %d\n", Desktop, Composited);
    ok(Composited == FALSE || Composited == TRUE,
       "%s desktop returned %d\n", Desktop, Composited);
    ok(Error == 0xdeadbeef, "%s desktop changed last error to %lu\n", Desktop, Error);
}

static DWORD WINAPI
CheckPrivateDesktop(LPVOID Parameter)
{
    DESKTOP_TEST *Test = Parameter;
    BOOL Attached = SetThreadDesktop(Test->Desktop);

    ok(Attached, "SetThreadDesktop failed with %lu\n", GetLastError());
    if (Attached)
        CheckComposition(Test->Query, "Private");
    return 0;
}

START_TEST(IsThreadDesktopComposited)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    DESKTOP_TEST Test;
    HANDLE Thread;

    Test.Query = (IS_THREAD_DESKTOP_COMPOSITED)GetProcAddress(User32, "IsThreadDesktopComposited");
    ok(Test.Query != NULL, "IsThreadDesktopComposited is missing\n");
    if (!Test.Query)
        return;

    CheckComposition(Test.Query, "Current");

    Test.Desktop = CreateDesktopW(L"IsThreadDesktopCompositedTest", NULL, NULL, 0,
                                  DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS, NULL);
    ok(Test.Desktop != NULL, "CreateDesktopW failed with %lu\n", GetLastError());
    if (!Test.Desktop)
        return;

    Thread = CreateThread(NULL, 0, CheckPrivateDesktop, &Test, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    CloseDesktop(Test.Desktop);
}
