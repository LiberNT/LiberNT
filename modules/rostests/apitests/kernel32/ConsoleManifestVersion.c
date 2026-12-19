/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check version reporting when a console application gets its own console.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void CheckVersion(PCWSTR Path, DWORD Flags)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD ExitCode;
    BOOL Started;

    Started = CreateProcessW(Path, NULL, NULL, NULL, FALSE, Flags, NULL, NULL, &Startup, &Process);
    ok(Started, "CreateProcessW(%#lx) failed with %lu\n", Flags, GetLastError());
    if (!Started)
        return;

    CloseHandle(Process.hThread);
    if (WaitForSingleObject(Process.hProcess, INFINITE) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(Process.hProcess, &ExitCode))
    {
        ok(FALSE, "Could not read the child result for flags %#lx: %lu\n", Flags, GetLastError());
    }
    else
    {
        ok(!(ExitCode & 1), "Version query failed with flags %#lx (exit %#lx)\n", Flags, ExitCode);
        ok(!(ExitCode & 2), "GetVersionExW differs from the native version with flags %#lx (exit %#lx)\n", Flags, ExitCode);
        ok(!(ExitCode & 4), "VerifyVersionInfoW rejected Windows 10 with flags %#lx (exit %#lx)\n", Flags, ExitCode);
        ok(!(ExitCode & ~7u), "Child exited abnormally with flags %#lx (exit %#lx)\n", Flags, ExitCode);
    }
    CloseHandle(Process.hProcess);
}

START_TEST(ConsoleManifestVersion)
{
    WCHAR Path[MAX_PATH], *Name;
    DWORD Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));

    Name = Length && Length < ARRAYSIZE(Path) ? wcsrchr(Path, L'\\') : NULL;
    if (!Name || FAILED(StringCchCopyW(Name + 1, ARRAYSIZE(Path) - (Name + 1 - Path), L"kernel32_consoleversion.exe")))
    {
        ok(FALSE, "Could not locate the console test helper\n");
        return;
    }
    CheckVersion(Path, 0);
    CheckVersion(Path, CREATE_NEW_CONSOLE);
}
