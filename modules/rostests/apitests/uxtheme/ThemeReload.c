/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how often a process loads the visual style file when the theme changes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

#define THEME_MANAGER_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\ThemeManager"
#define WINDOW_COUNT 3

static HMODULE (WINAPI *RealLoadLibraryExW)(LPCWSTR, HANDLE, DWORD);
static WCHAR Style[MAX_PATH];
static LONG Loads;

static HMODULE WINAPI
HookLoadLibraryExW(LPCWSTR Name, HANDLE File, DWORD Flags)
{
    if (Name && !lstrcmpiW(Name, Style))
        InterlockedIncrement(&Loads);
    return RealLoadLibraryExW(Name, File, Flags);
}

static BOOL
PatchImport(HMODULE Module, PCSTR Name, PVOID New, PVOID *Old)
{
    PBYTE Base = (PBYTE)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_IMPORT_DESCRIPTOR Import =
        (PIMAGE_IMPORT_DESCRIPTOR)(Base +
                                   Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);

    for (; Import->Name; Import++)
    {
        PIMAGE_THUNK_DATA Names = (PIMAGE_THUNK_DATA)(Base + Import->OriginalFirstThunk);
        PIMAGE_THUNK_DATA Thunk = (PIMAGE_THUNK_DATA)(Base + Import->FirstThunk);

        for (; Names->u1.AddressOfData; Names++, Thunk++)
        {
            DWORD Protect;

            if (IMAGE_SNAP_BY_ORDINAL(Names->u1.Ordinal) ||
                lstrcmpA((PCSTR)((PIMAGE_IMPORT_BY_NAME)(Base + Names->u1.AddressOfData))->Name, Name))
            {
                continue;
            }
            if (!VirtualProtect(&Thunk->u1.Function, sizeof(PVOID), PAGE_READWRITE, &Protect))
                return FALSE;
            if (Old)
                *Old = (PVOID)Thunk->u1.Function;
            Thunk->u1.Function = (ULONG_PTR)New;
            VirtualProtect(&Thunk->u1.Function, sizeof(PVOID), Protect, &Protect);
            return TRUE;
        }
    }
    return FALSE;
}

static LONG
TellWindows(const HWND *Windows)
{
    Loads = 0;
    for (UINT i = 0; i < WINDOW_COUNT; i++)
        SendMessageW(Windows[i], WM_THEMECHANGED, 0, 0);
    return Loads;
}

static BOOL
Themed(HWND Window)
{
    HTHEME Theme = OpenThemeData(Window, L"BUTTON");
    BOOL Defined = Theme && IsThemePartDefined(Theme, BP_PUSHBUTTON, 0);

    if (Theme)
        CloseThemeData(Theme);
    return Defined;
}

static BOOL
TouchStyle(VOID)
{
    HANDLE File = CreateFileW(Style, FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ULARGE_INTEGER Time;
    FILETIME Written;
    BOOL Ok;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = GetFileTime(File, NULL, NULL, &Written);
    Time.LowPart = Written.dwLowDateTime;
    Time.HighPart = Written.dwHighDateTime;
    Time.QuadPart -= 36000000000ULL;
    Written.dwLowDateTime = Time.LowPart;
    Written.dwHighDateTime = Time.HighPart;
    Ok = Ok && SetFileTime(File, NULL, NULL, &Written);
    CloseHandle(File);
    return Ok;
}

START_TEST(ThemeReload)
{
    WCHAR System[MAX_PATH], Raw[MAX_PATH];
    HWND Windows[WINDOW_COUNT];
    DWORD Type, Size = sizeof(Raw);
    HMODULE Uxtheme;
    LONG Count;
    HKEY Key;

    if (!IsThemeActive() || !IsAppThemed())
    {
        skip("No visual style is active\n");
        return;
    }
    if (RegOpenKeyExW(HKEY_CURRENT_USER, THEME_MANAGER_KEY, 0, KEY_READ | KEY_WRITE, &Key) != ERROR_SUCCESS)
    {
        skip("The theme manager key could not be opened\n");
        return;
    }
    if (RegQueryValueExW(Key, L"DllName", NULL, &Type, (LPBYTE)Raw, &Size) != ERROR_SUCCESS ||
        GetCurrentThemeName(System, _countof(System), NULL, 0, NULL, 0) != S_OK)
    {
        skip("The visual style has no file\n");
        RegCloseKey(Key);
        return;
    }
    for (UINT i = 0; i < WINDOW_COUNT; i++)
    {
        Windows[i] = CreateWindowExW(0, L"STATIC", L"ThemeReload", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                                     GetModuleHandleW(NULL), NULL);
        ok(Windows[i] != NULL, "Window %u could not be created\n", i);
    }
    Uxtheme = GetModuleHandleW(L"uxtheme.dll");
    if (!PatchImport(Uxtheme, "LoadLibraryExW", HookLoadLibraryExW, (PVOID *)&RealLoadLibraryExW))
    {
        skip("uxtheme.dll does not load visual styles through LoadLibraryExW\n");
        goto Done;
    }

    GetTempPathW(_countof(Style), Style);
    lstrcatW(Style, L"LntReload.msstyles");
    ok(CopyFileW(System, Style, FALSE), "The visual style could not be copied, error %lu\n", GetLastError());
    RegSetValueExW(Key, L"DllName", 0, REG_SZ, (const BYTE *)Style, (lstrlenW(Style) + 1) * sizeof(WCHAR));

    Count = TellWindows(Windows);
    ok(Count == 1, "The process loaded the new visual style %ld times for %u windows\n", Count, WINDOW_COUNT);
    ok(Themed(Windows[0]), "The new visual style has no push button\n");

    Count = TellWindows(Windows);
    ok(Count == 0, "The process loaded the visual style it already uses %ld times\n", Count);
    ok(Themed(Windows[0]), "The visual style lost its push button\n");

    ok(TouchStyle(), "The time of the visual style could not be changed, error %lu\n", GetLastError());
    Count = TellWindows(Windows);
    ok(Count == 1, "The process loaded the replaced visual style %ld times for %u windows\n", Count, WINDOW_COUNT);
    ok(Themed(Windows[0]), "The replaced visual style has no push button\n");

    RegSetValueExW(Key, L"DllName", 0, Type, (const BYTE *)Raw, Size);
    TellWindows(Windows);
    ok(Themed(Windows[0]), "The original visual style has no push button\n");
    PatchImport(Uxtheme, "LoadLibraryExW", RealLoadLibraryExW, NULL);
Done:
    for (UINT i = 0; i < WINDOW_COUNT; i++)
        DestroyWindow(Windows[i]);
    DeleteFileW(Style);
    RegCloseKey(Key);
}
