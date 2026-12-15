/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how often the theme engine reads the colour scheme for the shell and style colours
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/lnttheme.h>

#define ACCENT_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent"
#define PRIVATE_KEY L"Software\\LntReadsTest"
#define OPTIONS_KEY LNT_THEME_OPTIONS_KEY L"\\org.libernt.test.reads"

static const char Scheme[] =
    "[Colors:Window]\nBackgroundNormal=240,241,242\nForegroundNormal=20,21,22\n\n"
    "[Colors:View]\nBackgroundNormal=250,251,252\nForegroundNormal=20,21,22\n\n"
    "[Colors:Selection]\nBackgroundNormal=0,110,220\nForegroundNormal=255,255,255\n\n"
    "[General]\nColorScheme=LntReads\nName=Reads\n\n[LiberNT:Shell]\nAccentFromSystem=true\n";
static const char OtherScheme[] =
    "[Colors:Window]\nBackgroundNormal=30,31,32\nForegroundNormal=220,221,222\n\n"
    "[Colors:View]\nBackgroundNormal=40,41,42\nForegroundNormal=220,221,222\n\n"
    "[General]\nColorScheme=LntReads\nName=Reads\n";

static HANDLE (WINAPI *RealCreateFileW)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static HRESULT (WINAPI *pShell)(PLNT_SHELL_COLORS);
static HRESULT (WINAPI *pStyleColor)(LNT_COLOR_SET, LNT_COLOR_ROLE, COLORREF *);
static WCHAR SchemePath[MAX_PATH];
static LONG Reads;

static HANDLE WINAPI
HookCreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                DWORD Flags, HANDLE Template)
{
    if (Name && !lstrcmpiW(Name, SchemePath))
        InterlockedIncrement(&Reads);
    return RealCreateFileW(Name, Access, Share, Security, Disposition, Flags, Template);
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

static BOOL
WriteColors(PCWSTR Path, const char *Text, DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;
    BOOL Ok;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, Text, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Ok;
}

static BOOL
WriteScheme(const char *Text, DWORD Size)
{
    return WriteColors(SchemePath, Text, Size);
}

static LONG
ReadsFor(PLNT_SHELL_COLORS Colors)
{
    Reads = 0;
    ZeroMemory(Colors, sizeof(*Colors));
    ok(pShell(Colors) == S_OK, "The selected colour scheme gives no shell colours\n");
    return Reads;
}

static VOID
TestReads(HKEY Theme, HKEY Accent)
{
    LNT_SHELL_COLORS First, Second;
    BYTE Palette[32];
    DWORD Level = LntSurfaceTintStrong;
    HKEY Options;
    LONG Count;

    FillMemory(Palette, sizeof(Palette), 0x40);
    RegSetValueExW(Accent, L"AccentPalette", 0, REG_BINARY, Palette, sizeof(Palette));
    ok(WriteScheme(Scheme, sizeof(Scheme) - 1), "The colour scheme could not be written, error %lu\n", GetLastError());
    RegSetValueExW(Theme, LNT_THEME_VALUE_COLORS, 0, REG_SZ, (const BYTE *)L"LntReads", sizeof(L"LntReads"));
    RegSetValueExW(Theme, LNT_THEME_VALUE_GLOBAL, 0, REG_SZ, (const BYTE *)L"org.libernt.test.reads",
                   sizeof(L"org.libernt.test.reads"));

    Count = ReadsFor(&First);
    ok(Count > 0, "The colour scheme was not read\n");
    ok(First.Window == RGB(240, 241, 242) && First.Accent == RGB(0x40, 0x40, 0x40) && !First.Dark,
       "The window is 0x%06lx, the accent 0x%06lx, dark %d\n", First.Window, First.Accent, First.Dark);
    Count = ReadsFor(&Second);
    ok(Count == 0, "The unchanged colour scheme was read %ld more times\n", Count);
    ok(!memcmp(&First, &Second, sizeof(First)), "The second answer differs from the first\n");

    FillMemory(Palette, sizeof(Palette), 0x80);
    RegSetValueExW(Accent, L"AccentPalette", 0, REG_BINARY, Palette, sizeof(Palette));
    ReadsFor(&Second);
    ok(Second.Accent == RGB(0x80, 0x80, 0x80), "After the accent changed it is still 0x%06lx\n", Second.Accent);
    RegDeleteValueW(Accent, L"AccentPalette");
    ReadsFor(&Second);
    ok(Second.Accent != RGB(0x80, 0x80, 0x80), "The accent is still the deleted one\n");

    ok(RegCreateKeyExW(HKEY_CURRENT_USER, OPTIONS_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Options, NULL) ==
           ERROR_SUCCESS, "The options of the test theme could not be created\n");
    RegSetValueExW(Options, L"SurfaceTint", 0, REG_DWORD, (const BYTE *)&Level, sizeof(Level));
    ReadsFor(&Second);
    ok(Second.Window != First.Window, "The surface tint did not change the window colour 0x%06lx\n", Second.Window);
    RegCloseKey(Options);
    RegDeleteTreeW(HKEY_CURRENT_USER, OPTIONS_KEY);
    ReadsFor(&Second);
    ok(Second.Window == First.Window, "Without the tint the window is 0x%06lx instead of 0x%06lx\n", Second.Window,
       First.Window);

    ok(WriteScheme(OtherScheme, sizeof(OtherScheme) - 1), "The colour scheme could not be replaced, error %lu\n",
       GetLastError());
    ReadsFor(&Second);
    ok(Second.Window == RGB(30, 31, 32) && Second.Dark, "The replaced scheme gives window 0x%06lx, dark %d\n",
       Second.Window, Second.Dark);
    RegDeleteValueW(Theme, LNT_THEME_VALUE_COLORS);
    ok(pShell(&Second) == S_FALSE, "Shell colours came without a selected colour scheme\n");
}

static LONG
StyleReadsFor(LNT_COLOR_SET Set, LNT_COLOR_ROLE Role, COLORREF Expected, PCSTR When)
{
    COLORREF Color = CLR_INVALID;

    Reads = 0;
    ok(pStyleColor(Set, Role, &Color) == S_OK && Color == Expected, "%s the style colour is 0x%06lx instead of 0x%06lx\n",
       When, Color, Expected);
    return Reads;
}

static VOID
TestStyleReads(HKEY Theme)
{
    WCHAR Folder[MAX_PATH], Colors[MAX_PATH];
    COLORREF Color;
    LONG Count;

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE\\plasma", Folder, _countof(Folder));
    CreateDirectoryW(Folder, NULL);
    lstrcatW(Folder, L"\\desktoptheme");
    CreateDirectoryW(Folder, NULL);
    lstrcatW(Folder, L"\\LntReads");
    CreateDirectoryW(Folder, NULL);
    lstrcpyW(Colors, Folder);
    lstrcatW(Colors, L"\\colors");
    ok(WriteScheme(Scheme, sizeof(Scheme) - 1), "The colour scheme could not be written, error %lu\n", GetLastError());
    RegSetValueExW(Theme, LNT_THEME_VALUE_COLORS, 0, REG_SZ, (const BYTE *)L"LntReads", sizeof(L"LntReads"));
    RegSetValueExW(Theme, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)L"LntReads", sizeof(L"LntReads"));

    Count = StyleReadsFor(LntColorSetWindow, LntBackgroundNormal, RGB(240, 241, 242), "At first");
    ok(Count > 0, "The colour scheme of the style was not read\n");
    Count = StyleReadsFor(LntColorSetWindow, LntBackgroundNormal, RGB(240, 241, 242), "Again");
    ok(Count == 0, "The unchanged colour scheme was read %ld more times for the style\n", Count);
    Count = StyleReadsFor(LntColorSetView, LntBackgroundNormal, RGB(250, 251, 252), "For views");
    ok(Count == 0, "The unchanged colour scheme was read %ld more times for another colour\n", Count);

    ok(WriteScheme(OtherScheme, sizeof(OtherScheme) - 1), "The colour scheme could not be replaced, error %lu\n",
       GetLastError());
    StyleReadsFor(LntColorSetWindow, LntBackgroundNormal, RGB(30, 31, 32), "With another scheme");
    ok(WriteColors(Colors, Scheme, sizeof(Scheme) - 1), "The style colours could not be written, error %lu\n",
       GetLastError());
    StyleReadsFor(LntColorSetWindow, LntBackgroundNormal, RGB(240, 241, 242), "With colours of its own");
    DeleteFileW(Colors);
    StyleReadsFor(LntColorSetWindow, LntBackgroundNormal, RGB(30, 31, 32), "Without colours of its own");
    RegDeleteValueW(Theme, LNT_THEME_VALUE_STYLE);
    ok(pStyleColor(LntColorSetWindow, LntBackgroundNormal, &Color) == S_FALSE,
       "A style colour came without a selected style\n");
    RemoveDirectoryW(Folder);
}

START_TEST(lntreads)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HKEY Private, Theme, Accent;

    pShell = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeGetShellColors") : NULL;
    ok(pShell != NULL, "lnttheme.dll misses LntThemeGetShellColors\n");
    pStyleColor = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeGetActiveStyleColor") : NULL;
    ok(pStyleColor != NULL, "lnttheme.dll misses LntThemeGetActiveStyleColor\n");
    if (!pShell || !pStyleColor)
        return;
    /* The shell writes the accent into the real key whenever it follows the wallpaper */
    if (RegCreateKeyExW(HKEY_CURRENT_USER, PRIVATE_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Private, NULL) !=
            ERROR_SUCCESS ||
        RegOverridePredefKey(HKEY_CURRENT_USER, Private) != ERROR_SUCCESS)
    {
        skip("The private registry key could not be used\n");
        return;
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Theme, NULL) !=
            ERROR_SUCCESS ||
        RegCreateKeyExW(HKEY_CURRENT_USER, ACCENT_KEY, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Accent, NULL) !=
            ERROR_SUCCESS)
    {
        RegOverridePredefKey(HKEY_CURRENT_USER, NULL);
        RegCloseKey(Private);
        RegDeleteTreeW(HKEY_CURRENT_USER, PRIVATE_KEY);
        skip("The theme and accent keys could not be opened\n");
        return;
    }
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", SchemePath, _countof(SchemePath));
    CreateDirectoryW(SchemePath, NULL);
    lstrcatW(SchemePath, L"\\color-schemes");
    CreateDirectoryW(SchemePath, NULL);
    lstrcatW(SchemePath, L"\\LntReads.colors");

    if (PatchImport(Engine, "CreateFileW", HookCreateFileW, (PVOID *)&RealCreateFileW))
    {
        TestReads(Theme, Accent);
        TestStyleReads(Theme);
        PatchImport(Engine, "CreateFileW", RealCreateFileW, NULL);
    }
    else
        ok(0, "lnttheme.dll does not import CreateFileW\n");

    DeleteFileW(SchemePath);
    RegCloseKey(Accent);
    RegCloseKey(Theme);
    RegOverridePredefKey(HKEY_CURRENT_USER, NULL);
    RegCloseKey(Private);
    RegDeleteTreeW(HKEY_CURRENT_USER, PRIVATE_KEY);
}
