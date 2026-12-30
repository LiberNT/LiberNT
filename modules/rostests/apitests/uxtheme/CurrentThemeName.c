/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test for the names GetCurrentThemeName reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

#define THEME_MANAGER L"Software\\Microsoft\\Windows\\CurrentVersion\\ThemeManager"

static
VOID
CheckNames(PCSTR State)
{
    WCHAR File[MAX_PATH] = L"", Color[64] = L"", Size[64] = L"";
    PCWSTR Name;
    HRESULT Result;

    Result = GetCurrentThemeName(File, _countof(File), Color, _countof(Color), Size, _countof(Size));
    ok(Result == S_OK, "%s: GetCurrentThemeName returned 0x%08lx\n", State, Result);
    Name = wcsrchr(File, L'\\');
    ok(Name && !lstrcmpiW(Name + 1, L"aero.msstyles"), "%s: file %S\n", State, File);
    ok(!lstrcmpW(Color, L"NormalColor"), "%s: color '%S'\n", State, Color);
    ok(!lstrcmpW(Size, L"NormalSize"), "%s: size '%S'\n", State, Size);
}

static
VOID
CheckChild(PCWSTR State)
{
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;

    GetModuleFileNameW(NULL, Path, _countof(Path));
    swprintf(CommandLine, _countof(CommandLine), L"\"%ls\" CurrentThemeName %ls", Path, State);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
        return;
    }
    winetest_wait_child_process(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(CurrentThemeName)
{
    static const PCWSTR Values[] = { L"ColorName", L"SizeName" };
    WCHAR Saved[_countof(Values)][64];
    DWORD Types[_countof(Values)], Bytes[_countof(Values)];
    LONG Errors[_countof(Values)];
    char **Arguments;
    HKEY Key;
    ULONG Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        CheckNames(Arguments[2]);
        return;
    }
    if (!IsThemeActive())
    {
        skip("No visual style is active\n");
        return;
    }

    CheckNames("active");

    if (RegOpenKeyExW(HKEY_CURRENT_USER, THEME_MANAGER, 0, KEY_READ | KEY_WRITE, &Key))
    {
        ok(FALSE, "The theme settings cannot be opened\n");
        return;
    }
    for (Index = 0; Index < _countof(Values); ++Index)
    {
        Bytes[Index] = sizeof(Saved[Index]);
        Errors[Index] = RegQueryValueExW(Key, Values[Index], NULL, &Types[Index], (PBYTE)Saved[Index], &Bytes[Index]);
        ok(Errors[Index] == ERROR_SUCCESS, "Value %S: error %ld\n", Values[Index], Errors[Index]);
        RegSetValueExW(Key, Values[Index], 0, REG_SZ, (const BYTE *)L"Unknown Name", sizeof(L"Unknown Name"));
    }

    CheckChild(L"unknown");

    for (Index = 0; Index < _countof(Values); ++Index)
    {
        if (Errors[Index] == ERROR_SUCCESS)
            RegSetValueExW(Key, Values[Index], 0, Types[Index], (const BYTE *)Saved[Index], Bytes[Index]);
        else
            RegDeleteValueW(Key, Values[Index]);
    }
    RegCloseKey(Key);
}
