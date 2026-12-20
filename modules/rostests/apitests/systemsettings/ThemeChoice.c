/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Theme row of Personalization lists the installed KDE global themes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>
#include <libernt/lnttheme.h>

static BOOL
WriteText(PCWSTR Path, PCSTR Text)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;
    BOOL Ok;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, Text, lstrlenA(Text), &Written, NULL) && Written == (DWORD)lstrlenA(Text);
    CloseHandle(File);
    return Ok;
}

static BOOL
InstallFixtureTheme(VOID)
{
    static const PCWSTR Folders[] = { L"", L"\\plasma", L"\\plasma\\look-and-feel",
                                      L"\\plasma\\look-and-feel\\org.lnttest.settings",
                                      L"\\plasma\\look-and-feel\\org.lnttest.settings\\contents" };
    WCHAR Root[MAX_PATH], Path[MAX_PATH];

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    for (UINT i = 0; i < _countof(Folders); i++)
    {
        wsprintfW(Path, L"%s%s", Root, Folders[i]);
        CreateDirectoryW(Path, NULL);
    }
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.settings\\metadata.json", Root);
    if (!WriteText(Path, "{\n \"KPlugin\": { \"Id\": \"org.lnttest.settings\", \"Name\": \"Settings Fixture\" }\n}\n"))
        return FALSE;
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.settings\\contents\\defaults", Root);
    return WriteText(Path, "[kdeglobals][General]\nColorScheme=None\n");
}

static BOOL
ReadDebugText(HANDLE Process, const OUTPUT_DEBUG_STRING_INFO *Info, PWSTR Text, DWORD Count)
{
    SIZE_T Read = 0;
    DWORD Length = min(Info->nDebugStringLength, Count - 1);

    Text[0] = 0;
    if (Info->fUnicode)
    {
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Text, Length * sizeof(WCHAR), &Read))
            return FALSE;
        Text[Read / sizeof(WCHAR)] = 0;
    }
    else
    {
        CHAR Ansi[1024];

        Length = min(Length, (DWORD)sizeof(Ansi) - 1);
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Ansi, Length, &Read))
            return FALSE;
        Ansi[Read] = 0;
        MultiByteToWideChar(CP_ACP, 0, Ansi, -1, Text, Count);
    }
    return TRUE;
}

static DWORD
ChooseTheme(PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization Theme \"%s\"", Path, Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static BOOL
ReadThemeActive(WCHAR *Value, DWORD Length)
{
    DWORD Size = Length * sizeof(WCHAR);

    Value[0] = 0;
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\ThemeManager",
                        L"ThemeActive", RRF_RT_REG_SZ, NULL, Value, &Size) == ERROR_SUCCESS;
}

START_TEST(ThemeChoice)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2], Text[1024], Previous[MAX_PATH] = L"", Seen[1024] = L"";
    DWORD PreviousSize = sizeof(Previous);
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    BOOL HadPrevious, Exited = FALSE, Found = FALSE;
    HKEY Key;

    ok(InstallFixtureTheme(), "The fixture global theme could not be installed\n");
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    HadPrevious = RegQueryValueExW(Key, LNT_THEME_VALUE_GLOBAL, NULL, NULL, (LPBYTE)Previous, &PreviousSize) ==
                  ERROR_SUCCESS;
    RegSetValueExW(Key, LNT_THEME_VALUE_GLOBAL, 0, REG_SZ, (const BYTE *)L"org.lnttest.settings",
                   sizeof(L"org.lnttest.settings"));

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-dump", Path);
    if (CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
    {
        while (!Exited && WaitForDebugEvent(&Event, INFINITE))
        {
            DWORD Status = DBG_CONTINUE;

            if (Event.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT && Event.dwProcessId == Info.dwProcessId &&
                ReadDebugText(Info.hProcess, &Event.u.DebugString, Text, _countof(Text)) &&
                !wcsncmp(Text, L"SETDUMP: ", 9) && wcsstr(Text, L" | Theme | "))
            {
                lstrcpynW(Seen, Text, _countof(Seen));
                if (wcsstr(Text, L" | Theme | Settings Fixture"))
                    Found = TRUE;
            }
            else if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                     Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
                Status = DBG_EXCEPTION_NOT_HANDLED;
            else if (Event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT && Event.dwProcessId == Info.dwProcessId)
                Exited = TRUE;
            if (Event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && Event.u.CreateProcessInfo.hFile)
                CloseHandle(Event.u.CreateProcessInfo.hFile);
            if (Event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && Event.u.LoadDll.hFile)
                CloseHandle(Event.u.LoadDll.hFile);
            ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
        }
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    else
        ok(0, "systemsettings.exe did not start: %lu\n", GetLastError());
    ok(Found, "The Theme row does not show the installed global theme, it reads '%ls'\n", Seen);

    RegDeleteValueW(Key, LNT_THEME_VALUE_GLOBAL);
    ok(ChooseTheme(L"Settings Fixture") == 0, "Picking the installed global theme failed\n");
    PreviousSize = sizeof(Text);
    Text[0] = 0;
    ok(RegQueryValueExW(Key, LNT_THEME_VALUE_GLOBAL, NULL, NULL, (LPBYTE)Text, &PreviousSize) == ERROR_SUCCESS &&
           !lstrcmpW(Text, L"org.lnttest.settings"),
       "Picking the global theme recorded '%ls'\n", Text);
    ok(ChooseTheme(L"LiberNT") == 0, "Picking the LiberNT theme failed\n");
    PreviousSize = sizeof(Text);
    ok(RegQueryValueExW(Key, LNT_THEME_VALUE_GLOBAL, NULL, NULL, (LPBYTE)Text, &PreviousSize) == ERROR_FILE_NOT_FOUND,
       "The global theme is still selected after picking the LiberNT theme\n");

    ok(ChooseTheme(L"Classic") == 0, "Picking the Classic theme failed\n");
    ok(ReadThemeActive(Text, _countof(Text)) && !lstrcmpW(Text, L"0"),
       "Picking the Classic theme left ThemeActive '%ls'\n", Text);
    ok(ChooseTheme(L"LiberNT") == 0, "Picking the LiberNT theme after Classic failed\n");
    ok(ReadThemeActive(Text, _countof(Text)) && !lstrcmpW(Text, L"1"),
       "Picking the LiberNT theme after Classic left ThemeActive '%ls'\n", Text);

    if (HadPrevious)
        RegSetValueExW(Key, LNT_THEME_VALUE_GLOBAL, 0, REG_SZ, (const BYTE *)Previous,
                       (lstrlenW(Previous) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_GLOBAL);
    RegCloseKey(Key);
}

static const INT ProbeElements[] = { COLOR_3DFACE, COLOR_WINDOW, COLOR_BTNTEXT, COLOR_WINDOWTEXT };

static DWORD
ChooseRow(PCWSTR Title, PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization \"%s\" \"%s\"", Path, Title, Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static BOOL
RunInboxReader(PCWSTR Mode, CHAR *Text, DWORD Size)
{
    WCHAR Self[MAX_PATH], Reader[MAX_PATH], Output[MAX_PATH], Command[MAX_PATH * 3];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Read = 0;
    HANDLE File;
    BOOL Ok = FALSE;

    Text[0] = 0;
    GetModuleFileNameW(NULL, Self, _countof(Self));
    GetWindowsDirectoryW(Reader, _countof(Reader));
    lstrcatW(Reader, L"\\lntscreader.exe");
    GetWindowsDirectoryW(Output, _countof(Output));
    lstrcatW(Output, L"\\Temp\\lntscreader.txt");
    DeleteFileW(Output);
    if (!CopyFileW(Self, Reader, FALSE))
        return FALSE;
    wsprintfW(Command, L"\"%s\" ThemeSysColors %s \"%s\"", Reader, Mode, Output);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    if (CreateProcessW(Reader, Command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Info))
    {
        WaitForSingleObject(Info.hProcess, INFINITE);
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
        File = CreateFileW(Output, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (File != INVALID_HANDLE_VALUE)
        {
            Ok = ReadFile(File, Text, Size - 1, &Read, NULL);
            CloseHandle(File);
            Text[Read] = 0;
        }
    }
    DeleteFileW(Output);
    DeleteFileW(Reader);
    return Ok;
}

static BOOL
ReadInboxColors(COLORREF *Colors)
{
    CHAR Text[128];

    return RunInboxReader(L"reader", Text, sizeof(Text)) &&
           sscanf(Text, "%lx %lx %lx %lx", &Colors[0], &Colors[1], &Colors[2], &Colors[3]) == 4;
}

static BOOL
ReadInboxTable(COLORREF *Colors)
{
    CHAR Text[512], *Cursor = Text;
    INT Used;

    if (!RunInboxReader(L"readall", Text, sizeof(Text)))
        return FALSE;
    for (UINT i = 0; i <= COLOR_MENUBAR; i++)
    {
        if (sscanf(Cursor, "%lx%n", &Colors[i], &Used) != 1)
            return FALSE;
        Cursor += Used;
    }
    return TRUE;
}

static VOID
WriteAllColors(PCSTR Path)
{
    CHAR Text[512] = "";
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written;

    if (File == INVALID_HANDLE_VALUE)
        return;
    for (INT i = 0; i <= COLOR_MENUBAR; i++)
        wsprintfA(Text + lstrlenA(Text), "%06lx ", GetSysColor(i));
    WriteFile(File, Text, lstrlenA(Text), &Written, NULL);
    CloseHandle(File);
}

static VOID
WriteColors(PCSTR Path)
{
    CHAR Text[128];
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written;

    if (File == INVALID_HANDLE_VALUE)
        return;
    wsprintfA(Text, "%06lx %06lx %06lx %06lx", GetSysColor(ProbeElements[0]), GetSysColor(ProbeElements[1]),
              GetSysColor(ProbeElements[2]), GetSysColor(ProbeElements[3]));
    WriteFile(File, Text, lstrlenA(Text), &Written, NULL);
    CloseHandle(File);
}

static BOOL
IsDarkColor(COLORREF Color)
{
    return GetRValue(Color) < 0x60 && GetGValue(Color) < 0x60 && GetBValue(Color) < 0x60;
}

static BOOL
IsLightColor(COLORREF Color)
{
    return GetRValue(Color) > 0xA0 && GetGValue(Color) > 0xA0 && GetBValue(Color) > 0xA0;
}

START_TEST(ThemeSysColors)
{
    typedef HRESULT(WINAPI * PFN_LOAD)(HLNTCOLORS *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTCOLORS);
    typedef HRESULT(WINAPI * PFN_SYSCOLORS)(HLNTCOLORS, COLORREF *, UINT);
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    static const COLORREF Defaults[] = { RGB(240, 240, 240), RGB(255, 255, 255), RGB(0, 0, 0), RGB(0, 0, 0) };
    HMODULE Engine;
    PFN_LOAD pLoad;
    PFN_CLOSE pClose;
    PFN_SYSCOLORS pSysColors;
    PFN_APPLY pApply;
    PFN_CLEAR pClear;
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    COLORREF Colors[COLOR_MENUBAR + 1], Before[_countof(ProbeElements)], InboxBefore[_countof(ProbeElements)];
    COLORREF Inbox[_countof(ProbeElements)];
    HLNTCOLORS Scheme = NULL;
    BOOL HaveInbox;
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 4 && !strcmp(Argv[2], "reader"))
    {
        WriteColors(Argv[3]);
        return;
    }
    if (winetest_get_mainargs(&Argv) >= 4 && !strcmp(Argv[2], "readall"))
    {
        WriteAllColors(Argv[3]);
        return;
    }
    Engine = LoadLibraryW(L"lnttheme.dll");
    pLoad = Engine ? (PFN_LOAD)GetProcAddress(Engine, "LntThemeLoadActiveColorScheme") : NULL;
    pClose = Engine ? (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseColorScheme") : NULL;
    pSysColors = Engine ? (PFN_SYSCOLORS)GetProcAddress(Engine, "LntThemeGetSysColors") : NULL;
    pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    if (!pLoad || !pClose || !pSysColors || !pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(ChooseTheme(L"LiberNT") == 0, "Settings could not pick the LiberNT theme\n");
    ok(ChooseRow(L"Theme mode", L"Dark") == 0, "Settings could not pick the dark mode\n");
    for (UINT i = 0; i < _countof(ProbeElements); i++)
        Before[i] = GetSysColor(ProbeElements[i]);
    HaveInbox = ReadInboxColors(InboxBefore);
    ok(HaveInbox, "A program under the Windows directory could not report its colors\n");
    for (UINT i = 0; i < _countof(ProbeElements); i++)
    {
        ok(Before[i] == Defaults[i],
           "Under the dark LiberNT theme, system color %d is %06lx in another program instead of the default %06lx\n",
           ProbeElements[i], Before[i], Defaults[i]);
    }
    ok(!HaveInbox || (IsDarkColor(InboxBefore[0]) && IsDarkColor(InboxBefore[1]) && IsLightColor(InboxBefore[2]) &&
                      IsLightColor(InboxBefore[3])),
       "Under the dark LiberNT theme, an inbox program reads %06lx %06lx %06lx %06lx instead of the dark palette\n",
       InboxBefore[0], InboxBefore[1], InboxBefore[2], InboxBefore[3]);

    ok(ChooseTheme(L"Earzu Dark") == 0, "Settings could not pick Earzu Dark\n");
    ok(pLoad(&Scheme) == S_OK && pSysColors(Scheme, Colors, _countof(Colors)) == S_OK,
       "The active color scheme could not be read\n");
    if (Scheme)
    {
        BOOL HaveScheme = ReadInboxColors(Inbox);

        ok(HaveScheme, "A program under the Windows directory could not report its colors\n");
        for (UINT i = 0; i < _countof(ProbeElements); i++)
        {
            ok(GetSysColor(ProbeElements[i]) == Colors[ProbeElements[i]],
               "After Settings picked Earzu Dark, system color %d is %06lx in another program instead of the "
               "scheme's %06lx\n", ProbeElements[i], GetSysColor(ProbeElements[i]), Colors[ProbeElements[i]]);
            ok(!HaveScheme || Inbox[i] == Colors[ProbeElements[i]],
               "After Settings picked Earzu Dark, system color %d is %06lx in an inbox program instead of the "
               "scheme's %06lx\n", ProbeElements[i], Inbox[i], Colors[ProbeElements[i]]);
        }
        pClose(Scheme);
    }

    ok(ChooseTheme(L"LiberNT") == 0, "Settings could not pick the LiberNT theme\n");
    HaveInbox = HaveInbox && ReadInboxColors(Inbox);
    for (UINT i = 0; i < _countof(ProbeElements); i++)
    {
        ok(GetSysColor(ProbeElements[i]) == Before[i],
           "After Settings went back to LiberNT, system color %d is %06lx in another program instead of %06lx\n",
           ProbeElements[i], GetSysColor(ProbeElements[i]), Before[i]);
        ok(!HaveInbox || Inbox[i] == InboxBefore[i],
           "After Settings went back to LiberNT, system color %d is %06lx in an inbox program instead of %06lx\n",
           ProbeElements[i], Inbox[i], InboxBefore[i]);
    }
    {
        static const struct
        {
            INT Element;
            COLORREF Color;
        } Rest[] = { { COLOR_ACTIVEBORDER, RGB(32, 32, 32) },
                     { COLOR_INACTIVEBORDER, RGB(43, 43, 43) },
                     { COLOR_APPWORKSPACE, RGB(24, 24, 24) },
                     { COLOR_INFOBK + 1, RGB(43, 43, 43) } };
        COLORREF Themed[COLOR_MENUBAR + 1], Again[COLOR_MENUBAR + 1];
        BOOL Read = ReadInboxTable(Themed);

        ok(Read, "An inbox program could not report its color table\n");
        for (UINT i = 0; Read && i < _countof(Rest); i++)
            ok(Themed[Rest[i].Element] == Rest[i].Color, "Under the dark LiberNT theme, system color %d is %06lx in an "
               "inbox program instead of %06lx\n", Rest[i].Element, Themed[Rest[i].Element], Rest[i].Color);
        ok(ChooseTheme(L"Classic") == 0, "Settings could not pick the Classic theme\n");
        ok(ChooseTheme(L"LiberNT") == 0, "Settings could not pick the LiberNT theme again\n");
        ok(Read && ReadInboxTable(Again), "An inbox program could not report its color table again\n");
        for (UINT i = 0; Read && i <= COLOR_MENUBAR; i++)
            ok(Again[i] == Themed[i], "After Classic and back to LiberNT, system color %u is %06lx in an inbox program "
               "instead of %06lx\n", i, Again[i], Themed[i]);
        ok(ChooseTheme(L"Breeze") == 0, "Settings could not pick Breeze\n");
        ok(ChooseTheme(L"Classic") == 0, "Settings could not pick the Classic theme after Breeze\n");
        ok(ChooseTheme(L"LiberNT") == 0, "Settings could not pick the LiberNT theme after Breeze and Classic\n");
        ok(Read && ReadInboxTable(Again), "An inbox program could not report its color table after Breeze\n");
        for (UINT i = 0; Read && i <= COLOR_MENUBAR; i++)
            ok(Again[i] == Themed[i], "After Breeze, Classic and back to LiberNT, system color %u is %06lx in an inbox "
               "program instead of %06lx\n", i, Again[i], Themed[i]);
    }
    ok(pApply(L"org.libernt.earzudark") == S_OK, "Earzu Dark could not be applied from this program\n");
    ok(pClear() == S_OK, "The theme selection could not be cleared from this program\n");
    HaveInbox = HaveInbox && ReadInboxColors(Inbox);
    for (UINT i = 0; i < _countof(ProbeElements); i++)
    {
        ok(GetSysColor(ProbeElements[i]) == Before[i],
           "After this program applied and cleared Earzu Dark, system color %d is %06lx here instead of %06lx\n",
           ProbeElements[i], GetSysColor(ProbeElements[i]), Before[i]);
        ok(!HaveInbox || Inbox[i] == InboxBefore[i],
           "After a program outside the Windows directory applied and cleared Earzu Dark, system color %d is %06lx "
           "in an inbox program instead of %06lx\n", ProbeElements[i], Inbox[i], InboxBefore[i]);
    }
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}

static BOOL
ReadPalette(PCWSTR Key, PCWSTR Name, BYTE *Palette)
{
    DWORD Size = 32;

    return RegGetValueW(HKEY_CURRENT_USER, Key, Name, RRF_RT_REG_BINARY, NULL, Palette, &Size) == ERROR_SUCCESS &&
           Size == 32;
}

static COLORREF
PaletteColor(const BYTE *Palette, UINT Index)
{
    return RGB(Palette[Index * 4], Palette[Index * 4 + 1], Palette[Index * 4 + 2]);
}

static BOOL
InstallAccentFixture(VOID)
{
    static const PCWSTR Folders[] = { L"", L"\\plasma", L"\\plasma\\look-and-feel",
                                      L"\\plasma\\look-and-feel\\org.lnttest.accent",
                                      L"\\plasma\\look-and-feel\\org.lnttest.accent\\contents" };
    WCHAR Root[MAX_PATH], Path[MAX_PATH];

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    for (UINT i = 0; i < _countof(Folders); i++)
    {
        wsprintfW(Path, L"%s%s", Root, Folders[i]);
        CreateDirectoryW(Path, NULL);
    }
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.accent\\metadata.json", Root);
    if (!WriteText(Path, "{\n \"KPlugin\": { \"Id\": \"org.lnttest.accent\", \"Name\": \"Accent Fixture\" }\n}\n"))
        return FALSE;
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.accent\\contents\\defaults", Root);
    return WriteText(Path, "[kdeglobals][General]\nColorScheme=None\nAccentColor=200,40,100\n");
}

typedef HRESULT(WINAPI *PFN_THEME_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_THEME_CLEAR)(VOID);

START_TEST(ThemeAccent)
{
    static const WCHAR AccentKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent";
    static const BYTE WindowsPalette[32] = LNT_DEFAULT_ACCENT_PALETTE;
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_THEME_APPLY pApply = Engine ? (PFN_THEME_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_THEME_CLEAR pClear = Engine ? (PFN_THEME_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    BYTE SavedPalette[32], SavedOwned[32], Palette[32], User[32];
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    BOOL HadPalette, HadOwned;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    HadPalette = ReadPalette(AccentKey, L"AccentPalette", SavedPalette);
    HadOwned = ReadPalette(LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT, SavedOwned);

    RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY, WindowsPalette, sizeof(WindowsPalette));
    RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT);
    ok(InstallAccentFixture(), "The accent fixture theme could not be installed\n");
    ok(pApply(L"org.lnttest.accent") == S_OK, "The accent fixture theme could not be applied\n");
    ok(ReadPalette(AccentKey, L"AccentPalette", Palette) && PaletteColor(Palette, 3) == RGB(200, 40, 100),
       "A theme's AccentColor 200,40,100 became the system accent %u,%u,%u\n", Palette[12], Palette[13], Palette[14]);
    ok(PaletteColor(Palette, 1) == RGB(255, 142, 172),
       "Without a LiberNT dark accent the dark accent is %u,%u,%u instead of the spec derivation 255,142,172\n",
       Palette[4], Palette[5], Palette[6]);
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    ok(ReadPalette(AccentKey, L"AccentPalette", Palette) && PaletteColor(Palette, 3) == RGB(0, 113, 224) &&
           PaletteColor(Palette, 1) == RGB(121, 186, 255),
       "Under Earzu the system accent is %u,%u,%u (dark %u,%u,%u) instead of the azure preset 0,113,224 (121,186,255)\n",
       Palette[12], Palette[13], Palette[14], Palette[4], Palette[5], Palette[6]);
    ok(pApply(L"org.libernt.earzudark") == S_OK, "The Earzu Dark global theme could not be applied\n");
    ok(ReadPalette(AccentKey, L"AccentPalette", Palette) && PaletteColor(Palette, 3) == RGB(0, 113, 224) &&
           PaletteColor(Palette, 1) == RGB(121, 186, 255),
       "Under Earzu Dark the system accent is %u,%u,%u (dark %u,%u,%u) instead of the azure preset\n", Palette[12],
       Palette[13], Palette[14], Palette[4], Palette[5], Palette[6]);
    ok(pApply(L"org.kde.breeze.desktop") == S_OK, "The Breeze global theme could not be applied\n");
    ok(ReadPalette(AccentKey, L"AccentPalette", Palette) && !memcmp(Palette, WindowsPalette, sizeof(Palette)),
       "Leaving Earzu keeps its accent %u,%u,%u instead of the default azure 0,113,224\n", Palette[12], Palette[13],
       Palette[14]);

    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied after Breeze\n");
    ok(pClear() == S_OK, "The LiberNT theme could not be restored\n");
    ok(ReadPalette(AccentKey, L"AccentPalette", Palette) && !memcmp(Palette, WindowsPalette, sizeof(Palette)),
       "Back on LiberNT the accent is %u,%u,%u instead of the previous default\n", Palette[12], Palette[13],
       Palette[14]);
    ok(!ReadPalette(LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT, Palette), "The theme accent record outlives the theme\n");

    RegDeleteKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette");
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied without a palette\n");
    ok(ReadPalette(AccentKey, L"AccentPalette", Palette), "Earzu wrote no accent when none was set\n");
    ok(pClear() == S_OK, "The LiberNT theme could not be restored again\n");
    ok(!ReadPalette(AccentKey, L"AccentPalette", Palette),
       "Back on LiberNT an accent %u,%u,%u stays although none was set before Earzu\n", Palette[12], Palette[13],
       Palette[14]);

    memcpy(User, WindowsPalette, sizeof(User));
    User[12] = 0xD1;
    User[13] = 0x34;
    User[14] = 0x38;
    RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY, User, sizeof(User));
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied again\n");
    ok(ReadPalette(AccentKey, L"AccentPalette", Palette) && !memcmp(Palette, User, sizeof(Palette)),
       "Earzu replaced the user's accent 209,52,56 with %u,%u,%u\n", Palette[12], Palette[13], Palette[14]);
    ok(pClear() == S_OK, "The LiberNT theme could not be restored after the user's accent\n");
    ok(ReadPalette(AccentKey, L"AccentPalette", Palette) && !memcmp(Palette, User, sizeof(Palette)),
       "Back on LiberNT the user's accent 209,52,56 became %u,%u,%u\n", Palette[12], Palette[13], Palette[14]);

    if (HadPalette)
        RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY, SavedPalette, sizeof(SavedPalette));
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette");
    if (HadOwned)
        RegSetKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT, REG_BINARY, SavedOwned,
                        sizeof(SavedOwned));
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENTPREVIOUS);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}
