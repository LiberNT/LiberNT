/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Personalization offers the parts a KDE global theme combines and changes only the part picked
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>
#include <libernt/lnttheme.h>

#define PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"
#define ACCENT_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent"
#define PART_COUNT 10

typedef HRESULT(WINAPI *PFN_SET_PART)(LNT_THEME_KIND, PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);
typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_ENUM)(LNT_ENUM_THEME_PROC, PVOID);

static const PCWSTR PartValues[PART_COUNT] = { LNT_THEME_VALUE_GLOBAL, LNT_THEME_VALUE_COLORS, LNT_THEME_VALUE_STYLE,
                                               LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_WIDGETS,
                                               LNT_THEME_VALUE_DECORATION, LNT_THEME_VALUE_FONT,
                                               LNT_THEME_VALUE_LAYOUT, LNT_THEME_VALUE_DEFAULTLIGHT,
                                               LNT_THEME_VALUE_DEFAULTDARK };

#define PART_GLOBAL      0x01
#define PART_COLORS      0x02
#define PART_STYLE       0x04
#define PART_WIDGETSTYLE 0x08
#define PART_WIDGETS     0x10
#define PART_DECORATION  0x20
#define PART_LAYOUT      0x80
#define PART_LIGHT       0x100
#define PART_DARK        0x200

typedef struct _SELECTION
{
    WCHAR Value[PART_COUNT][MAX_PATH];
} SELECTION;

static WCHAR Dump[32768];

static VOID
ReadSelection(SELECTION *Selection)
{
    for (UINT i = 0; i < PART_COUNT; i++)
    {
        DWORD Size = sizeof(Selection->Value[i]);

        if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, PartValues[i], RRF_RT_REG_SZ, NULL, Selection->Value[i],
                         &Size) != ERROR_SUCCESS)
            Selection->Value[i][0] = 0;
    }
}

static VOID
CheckOnly(const SELECTION *Before, const SELECTION *After, UINT Changed, PCSTR Step)
{
    for (UINT i = 0; i < PART_COUNT; i++)
    {
        if (!(Changed & (1u << i)))
            ok(!lstrcmpW(Before->Value[i], After->Value[i]), "%s changed %ls from '%ls' to '%ls'\n", Step,
               PartValues[i], Before->Value[i], After->Value[i]);
    }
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

static VOID
SettingsPath(PWSTR Path)
{
    GetWindowsDirectoryW(Path, MAX_PATH);
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
}

static BOOL
DumpPersonalization(VOID)
{
    static const WCHAR Prefix[] = L"SETDUMP: personalization;themes | ";
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2], Text[1024];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    BOOL Exited = FALSE;

    lstrcpyW(Dump, L"\n");
    SettingsPath(Path);
    wsprintfW(Command, L"\"%s\" /selftest settings-dump", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
        return FALSE;
    while (!Exited && WaitForDebugEvent(&Event, INFINITE))
    {
        DWORD Status = DBG_CONTINUE;

        if (Event.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT && Event.dwProcessId == Info.dwProcessId &&
            ReadDebugText(Info.hProcess, &Event.u.DebugString, Text, _countof(Text)) &&
            !wcsncmp(Text, Prefix, _countof(Prefix) - 1))
        {
            PWSTR End = Text + lstrlenW(Text);

            while (End > Text && (End[-1] == L'\r' || End[-1] == L'\n'))
                *--End = 0;
            if (lstrlenW(Dump) + lstrlenW(Text) + 2 < (int)_countof(Dump))
            {
                lstrcatW(Dump, Text + _countof(Prefix) - 1);
                lstrcatW(Dump, L"\n");
            }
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
    return Exited;
}

static BOOL
Shows(PCWSTR Line)
{
    WCHAR Wanted[256];

    wsprintfW(Wanted, L"\n%s\n", Line);
    return wcsstr(Dump, Wanted) != NULL;
}

#define ok_shows(Line) ok(Shows(Line), "Personalization does not show '%ls'; it shows:%ls\n", Line, Dump)

static DWORD
Choose(PCWSTR Title, PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    SettingsPath(Path);
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization \"%s\" \"%s\"", Path, Title, Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static VOID
ChooseOnly(PCWSTR Title, PCWSTR Option, UINT Changed, PCSTR Step)
{
    SELECTION Before, After;

    ReadSelection(&Before);
    ok(Choose(Title, Option) == 0, "%s: picking '%ls' in '%ls' failed\n", Step, Option, Title);
    ReadSelection(&After);
    CheckOnly(&Before, &After, Changed, Step);
}

static BOOL
ReadDword(PCWSTR Key, PCWSTR Value, DWORD *Data)
{
    DWORD Size = sizeof(*Data);

    return RegGetValueW(HKEY_CURRENT_USER, Key, Value, RRF_RT_REG_DWORD, NULL, Data, &Size) == ERROR_SUCCESS;
}

static VOID
WriteDword(PCWSTR Key, PCWSTR Value, DWORD Data)
{
    HKEY Handle;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, Key, 0, NULL, 0, KEY_SET_VALUE, NULL, &Handle, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(Handle, Value, 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data));
    RegCloseKey(Handle);
}

typedef struct _ENUM_SEEN
{
    BOOL Decoration;
    BOOL Breeze;
} ENUM_SEEN;

static BOOL CALLBACK
CollectParts(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    ENUM_SEEN *Seen = Context;

    if (Kind == LntThemeKindDecoration && !lstrcmpW(Id, L"earzu") && !lstrcmpW(Name, L"Earzu"))
        Seen->Decoration = TRUE;
    if (Kind == LntThemeKindWidgetStyle && !lstrcmpW(Id, L"Breeze") && !lstrcmpW(Name, L"Breeze"))
        Seen->Breeze = TRUE;
    return TRUE;
}

static VOID
TestEngine(HMODULE Engine)
{
    PFN_SET_PART pSetPart = (PFN_SET_PART)GetProcAddress(Engine, "LntThemeSetPart");
    PFN_ENUM pEnum = (PFN_ENUM)GetProcAddress(Engine, "LntThemeEnumThemes");
    ENUM_SEEN Seen = { FALSE, FALSE };
    SELECTION Before, After;

    ok(pSetPart != NULL, "lnttheme.dll does not export LntThemeSetPart\n");
    if (pEnum)
    {
        ok(pEnum(CollectParts, &Seen) == S_OK, "The themes could not be listed\n");
        ok(Seen.Decoration, "The earzu window decoration is not listed as Earzu\n");
        ok(Seen.Breeze, "The Breeze application style is not listed\n");
    }
    if (!pSetPart)
        return;
    ReadSelection(&Before);
    ok(pSetPart(LntThemeKindGlobal, L"org.kde.breeze.desktop") == E_INVALIDARG,
       "A global theme was accepted as a single part\n");
    ok(pSetPart(LntThemeKindColorScheme, L"..\\BreezeDark") == E_INVALIDARG, "A path was accepted as a part name\n");
    ok(pSetPart(LntThemeKindColorScheme, L"LntNoSuchScheme") == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND),
       "A missing colour scheme was not refused\n");
    ok(pSetPart(LntThemeKindWidgetStyle, L"LntNoSuchStyle") == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND),
       "An application style the engine cannot draw was not refused\n");
    ReadSelection(&After);
    CheckOnly(&Before, &After, 0, "A refused part");

    ok(pSetPart(LntThemeKindColorScheme, L"BreezeDark") == S_OK, "The BreezeDark colour scheme was refused\n");
    ReadSelection(&After);
    ok(!lstrcmpW(After.Value[1], L"BreezeDark"), "The colour scheme reads '%ls'\n", After.Value[1]);
    CheckOnly(&Before, &After, PART_COLORS, "Setting the colour scheme");
    ReadSelection(&Before);
    ok(pSetPart(LntThemeKindWidgets, L"Earzu") == S_OK, "The Earzu Kvantum theme was refused\n");
    ReadSelection(&After);
    ok(!lstrcmpiW(After.Value[3], L"kvantum") && !lstrcmpW(After.Value[4], L"Earzu"),
       "The Kvantum theme set the style '%ls' and theme '%ls'\n", After.Value[3], After.Value[4]);
    CheckOnly(&Before, &After, PART_WIDGETSTYLE | PART_WIDGETS, "Setting the Kvantum theme");
    ReadSelection(&Before);
    ok(pSetPart(LntThemeKindWidgetStyle, L"Breeze") == S_OK, "The Breeze application style was refused\n");
    ReadSelection(&After);
    ok(!lstrcmpW(After.Value[3], L"Breeze") && !After.Value[4][0],
       "The Breeze style left the style '%ls' and Kvantum theme '%ls'\n", After.Value[3], After.Value[4]);
    CheckOnly(&Before, &After, PART_WIDGETSTYLE | PART_WIDGETS, "Setting the Breeze style");
    ReadSelection(&Before);
    ok(pSetPart(LntThemeKindDecoration, L"earzu") == S_OK, "The earzu decoration was refused\n");
    ok(pSetPart(LntThemeKindDecoration, NULL) == S_OK, "The decoration could not be cleared\n");
    ok(pSetPart(LntThemeKindWidgetStyle, NULL) == S_OK, "The application style could not be cleared\n");
    ok(pSetPart(LntThemeKindColorScheme, L"") == S_OK, "The colour scheme could not be cleared\n");
    ReadSelection(&After);
    ok(!After.Value[1][0] && !After.Value[3][0] && !After.Value[4][0] && !After.Value[5][0],
       "Clearing left '%ls' '%ls' '%ls' '%ls'\n", After.Value[1], After.Value[3], After.Value[4], After.Value[5]);
}

static BOOL
ShowsRows(PCWSTR Wanted)
{
    WCHAR Rows[4096] = L"";
    PCWSTR Line = Dump + 1;

    while (*Line)
    {
        PCWSTR End = wcschr(Line, L'\n'), Value = NULL, Scan;

        if (!End)
            break;
        for (Scan = Line; Scan + 3 <= End; Scan++)
        {
            if (!wcsncmp(Scan, L" | ", 3))
                Value = Scan;
        }
        if (Value && lstrlenW(Rows) + (Value - Line) + 2 < (int)_countof(Rows))
        {
            wcsncat(Rows, Line, Value - Line);
            lstrcatW(Rows, L"\n");
        }
        Line = End + 1;
    }
    ok(!lstrcmpW(Rows, Wanted), "Personalization lists the rows:\n%ls", Rows);
    return !lstrcmpW(Rows, Wanted);
}

static VOID
TestRows(HMODULE Engine)
{
    PFN_CLEAR pClear = (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection");
    PFN_SET_PART pSetPart = (PFN_SET_PART)GetProcAddress(Engine, "LntThemeSetPart");
    SELECTION After;
    DWORD Light = MAXDWORD, Scheme = MAXDWORD;
    BYTE Palette[32];
    DWORD Size;

    if (pClear)
        pClear();
    WriteDword(PERSONALIZE_KEY, L"AppsUseLightTheme", 1);
    WriteDword(PERSONALIZE_KEY, L"SystemUsesLightTheme", 1);
    ok(DumpPersonalization(), "The Settings rows could not be listed\n");
    ok_shows(L"Themes | Theme mode | Light");
    ok_shows(L"Themes | Theme | LiberNT");
    ShowsRows(L"Themes | Theme\nThemes | Theme mode\nColor | Accent color\nTheme options | Surface tint\n"
              L"Theme options | Blur strength\nTheme options | Animation speed\nVisual effects | Transparency effects\n"
              L"Visual effects | Animation effects\nVisual effects | Window shadows\n"
              L"Visual effects | Blur behind content\nTaskbar & desktop | Taskbar style\n");
    ok_shows(L"Color | Accent color | Azure");
    ok_shows(L"Taskbar & desktop | Taskbar style | Follow theme");
    ok(wcsstr(Dump, L"\nVisual effects | Transparency effects | ") != NULL,
       "Transparency effects are not in the Visual effects group; Personalization shows:%ls\n", Dump);

    ok(Choose(L"Theme mode", L"Dark") == 0, "Picking the dark mode failed\n");
    ok(ReadDword(PERSONALIZE_KEY, L"SystemUsesLightTheme", &Light) && Light == 0,
       "The dark mode left SystemUsesLightTheme %lu\n", Light);
    ok(Choose(L"Theme mode", L"Light") == 0, "Picking the light mode failed\n");
    ok(ReadDword(PERSONALIZE_KEY, L"SystemUsesLightTheme", &Light) && Light == 1,
       "The light mode left SystemUsesLightTheme %lu\n", Light);
    ok(ReadDword(L"Software\\ReactOS\\DWM", L"ColorScheme", &Scheme) && Scheme == 0,
       "The light mode left the compositor scheme %lu\n", Scheme);

    ok(Choose(L"Accent color", L"Indigo") == 0, "Picking the indigo accent failed\n");
    Size = sizeof(Palette);
    ok(RegGetValueW(HKEY_CURRENT_USER, ACCENT_KEY, L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette, &Size) ==
               ERROR_SUCCESS && Size == sizeof(Palette) && Palette[12] == 87 && Palette[13] == 88 && Palette[14] == 223 &&
           Palette[4] == 161 && Palette[5] == 173 && Palette[6] == 255,
       "The indigo accent wrote %u,%u,%u (dark %u,%u,%u) instead of the spec preset 87,88,223 (dark 161,173,255)\n",
       Palette[12], Palette[13], Palette[14], Palette[4], Palette[5], Palette[6]);
    ok(Choose(L"Accent color", L"Azure") == 0, "Picking the azure accent failed\n");
    Size = sizeof(Palette);
    ok(RegGetValueW(HKEY_CURRENT_USER, ACCENT_KEY, L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette, &Size) ==
               ERROR_SUCCESS && Size == sizeof(Palette) && Palette[12] == 0 && Palette[13] == 113 && Palette[14] == 224 &&
           Palette[4] == 121 && Palette[5] == 186 && Palette[6] == 255,
       "The azure accent wrote %u,%u,%u (dark %u,%u,%u) instead of Earzu's 0,113,224 (dark 121,186,255)\n",
       Palette[12], Palette[13], Palette[14], Palette[4], Palette[5], Palette[6]);

    ok(pSetPart && pSetPart(LntThemeKindColorScheme, L"BreezeDark") == S_OK, "The BreezeDark scheme could not be set\n");
    ok(DumpPersonalization(), "The Settings rows could not be listed\n");
    ok_shows(L"Themes | Theme mode | Dark (disabled)");
    ok_shows(L"Color | Accent color | Azure (disabled)");

    ChooseOnly(L"Taskbar style", L"Classic", PART_LAYOUT, "The Classic taskbar style");
    ReadSelection(&After);
    ok(!lstrcmpW(After.Value[7], L"classic"), "The Classic taskbar style wrote '%ls'\n", After.Value[7]);
    ChooseOnly(L"Taskbar style", L"Earzu", PART_LAYOUT, "The Earzu taskbar style");
    ReadSelection(&After);
    ok(!lstrcmpW(After.Value[7], L"org.libernt.earzu"), "The Earzu taskbar style wrote '%ls'\n", After.Value[7]);
    ok(DumpPersonalization(), "The Settings rows could not be listed\n");
    ok_shows(L"Taskbar & desktop | Taskbar style | Earzu");
    ChooseOnly(L"Taskbar style", L"Follow theme", PART_LAYOUT, "Following the theme's taskbar");
    ReadSelection(&After);
    ok(!After.Value[7][0], "Following the theme's taskbar left '%ls'\n", After.Value[7]);

    ok(Choose(L"Theme", L"Breeze") == 0, "Picking the Breeze global theme failed\n");
    ok(DumpPersonalization(), "The Settings rows could not be listed\n");
    ok_shows(L"Themes | Theme | Breeze");
    ok(!wcsstr(Dump, L" | Theme mode | "), "A KDE global theme still offers a Theme mode row:%ls\n", Dump);

    ok(Choose(L"Theme", L"Classic") == 0, "Picking the Classic theme failed\n");
    ok(DumpPersonalization(), "The Settings rows could not be listed\n");
    ok_shows(L"Themes | Theme | Classic");
    ok(!wcsstr(Dump, L" | Theme mode | "), "The Classic theme still offers a Theme mode row:%ls\n", Dump);
    ok(Choose(L"Theme", L"LiberNT") == 0, "Picking the LiberNT theme failed\n");
}

static BOOL
AccentRowDisabled(VOID)
{
    static const WCHAR Row[] = L"\nColor | Accent color | ";
    PCWSTR Line = wcsstr(Dump, Row), End;

    if (!Line)
        return FALSE;
    End = wcschr(Line + 1, L'\n');
    return End && End - Line > 11 && !wcsncmp(End - 11, L" (disabled)", 11);
}

static VOID
TestPackageAccent(HMODULE Engine)
{
    typedef HRESULT(WINAPI * PFN_SHELL)(PLNT_SHELL_COLORS);
    PFN_SHELL pShell = (PFN_SHELL)GetProcAddress(Engine, "LntThemeGetShellColors");
    LNT_SHELL_COLORS Colors;
    BYTE Palette[32];
    DWORD Size = sizeof(Palette);

    ok(pShell != NULL, "lnttheme.dll misses LntThemeGetShellColors\n");
    if (!pShell)
        return;
    ok(Choose(L"Theme", L"LiberNT Dark") == 0, "Picking the LiberNT Dark global theme failed\n");
    ok(DumpPersonalization(), "The Settings rows could not be listed\n");
    ok(wcsstr(Dump, L"\nColor | Accent color | ") && !AccentRowDisabled(),
       "LiberNT Dark does not let the user pick the accent; Personalization shows:%ls\n", Dump);
    ok(Choose(L"Accent color", L"Indigo") == 0, "Picking the indigo accent under LiberNT Dark failed\n");
    ZeroMemory(&Colors, sizeof(Colors));
    ok(RegGetValueW(HKEY_CURRENT_USER, ACCENT_KEY, L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette, &Size) ==
               ERROR_SUCCESS && Size == sizeof(Palette) && pShell(&Colors) == S_OK &&
           Colors.Accent == RGB(Palette[4], Palette[5], Palette[6]) && Colors.Link == RGB(Palette[0], Palette[1], Palette[2]),
       "After the indigo accent the shell accent is 0x%06lx and link 0x%06lx\n", Colors.Accent, Colors.Link);
    ok(Choose(L"Accent color", L"Azure") == 0, "Picking the azure accent under LiberNT Dark failed\n");
    ok(Choose(L"Theme", L"Earzu Dark") == 0, "Picking the Earzu Dark global theme failed\n");
    ok(DumpPersonalization(), "The Settings rows could not be listed\n");
    ok(!AccentRowDisabled(), "Earzu Dark does not let the user pick the accent; Personalization shows:%ls\n", Dump);
    ok(Choose(L"Theme", L"LiberNT") == 0, "Picking the LiberNT theme failed\n");
}

static VOID
DeleteSelection(PCWSTR Value)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
        return;
    RegDeleteValueW(Key, Value);
    RegCloseKey(Key);
}

static BOOL
ActiveSchemeColor(HMODULE Engine, LNT_COLOR_SET Set, COLORREF *Color)
{
    typedef HRESULT(WINAPI * PFN_LOAD)(HLNTCOLORS *);
    typedef HRESULT(WINAPI * PFN_GET)(HLNTCOLORS, LNT_COLOR_SET, LNT_COLOR_STATE, LNT_COLOR_ROLE, COLORREF *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTCOLORS);
    PFN_LOAD pLoad = (PFN_LOAD)GetProcAddress(Engine, "LntThemeLoadActiveColorScheme");
    PFN_GET pGet = (PFN_GET)GetProcAddress(Engine, "LntThemeGetSchemeColor");
    PFN_CLOSE pClose = (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseColorScheme");
    HLNTCOLORS Scheme = NULL;
    BOOL Result;

    if (!pLoad || !pGet || !pClose || pLoad(&Scheme) != S_OK)
        return FALSE;
    Result = pGet(Scheme, Set, LntColorStateActive, LntBackgroundNormal, Color) == S_OK;
    pClose(Scheme);
    return Result;
}

static BOOL
NearColor(COLORREF Color, BYTE R, BYTE G, BYTE B)
{
    return abs((int)GetRValue(Color) - R) <= 2 && abs((int)GetGValue(Color) - G) <= 2 && abs((int)GetBValue(Color) - B) <= 2;
}

static VOID
TestEarzuAccent(HMODULE Engine)
{
    COLORREF Selection = 0, Window = 0;

    ok(Choose(L"Theme", L"Earzu") == 0, "Picking the Earzu global theme failed\n");
    ok(DumpPersonalization(), "The Settings rows could not be listed\n");
    ok(wcsstr(Dump, L"\nColor | Accent color | ") && !AccentRowDisabled(),
       "Earzu does not let the user pick the accent; Personalization shows:%ls\n", Dump);
    ok(Choose(L"Accent color", L"Indigo") == 0, "Picking the indigo accent under Earzu failed\n");
    ok(ActiveSchemeColor(Engine, LntColorSetSelection, &Selection) && NearColor(Selection, 87, 88, 223),
       "Under Earzu with the indigo accent the selection is 0x%06lx instead of 87,88,223\n", Selection);
    ok(ActiveSchemeColor(Engine, LntColorSetWindow, &Window) && NearColor(Window, 241, 243, 252),
       "Under Earzu with the indigo accent the window is 0x%06lx instead of the indigo-tinted 241,243,252\n", Window);
    ok(Choose(L"Theme", L"Breeze") == 0, "Picking the Breeze global theme failed\n");
    ok(ActiveSchemeColor(Engine, LntColorSetSelection, &Selection) && Selection == RGB(61, 174, 233),
       "The indigo accent changed Breeze's own selection to 0x%06lx\n", Selection);
    ok(Choose(L"Theme", L"Earzu") == 0, "Picking the Earzu global theme again failed\n");
    ok(Choose(L"Accent color", L"Azure") == 0, "Picking the azure accent under Earzu failed\n");
    ok(ActiveSchemeColor(Engine, LntColorSetSelection, &Selection) && Selection == RGB(0, 113, 224) &&
           ActiveSchemeColor(Engine, LntColorSetWindow, &Window) && Window == RGB(238, 244, 252),
       "Back on azure, Earzu shows selection 0x%06lx and window 0x%06lx instead of its own colours\n", Selection, Window);
    ok(Choose(L"Theme", L"LiberNT") == 0, "Picking the LiberNT theme failed\n");
}

static BOOL
WriteSolidBitmap(PCWSTR Path, COLORREF Color)
{
    BYTE Pixels[96 * 60 * 3];
    BITMAPFILEHEADER File = { 0x4D42, sizeof(File) + sizeof(BITMAPINFOHEADER) + sizeof(Pixels), 0, 0,
                              sizeof(File) + sizeof(BITMAPINFOHEADER) };
    BITMAPINFOHEADER Info = { sizeof(Info), 96, 60, 1, 24, BI_RGB, sizeof(Pixels) };
    HANDLE Handle;
    DWORD Written = 0;
    UINT Index;

    for (Index = 0; Index < 96 * 60; Index++)
    {
        Pixels[Index * 3] = GetBValue(Color);
        Pixels[Index * 3 + 1] = GetGValue(Color);
        Pixels[Index * 3 + 2] = GetRValue(Color);
    }
    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(Handle, &File, sizeof(File), &Written, NULL);
    WriteFile(Handle, &Info, sizeof(Info), &Written, NULL);
    WriteFile(Handle, Pixels, sizeof(Pixels), &Written, NULL);
    CloseHandle(Handle);
    return Written == sizeof(Pixels);
}

static VOID
TestWallpaperAccent(VOID)
{
    WCHAR Saved[MAX_PATH] = L"", Path[MAX_PATH];
    BYTE Palette[32];
    DWORD Size = sizeof(Palette);

    SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(Saved), Saved, 0);
    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"lntaccentwall.bmp");
    ok(WriteSolidBitmap(Path, RGB(30, 150, 90)), "The test wallpaper could not be written\n");
    ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Path, SPIF_UPDATEINIFILE), "The test wallpaper could not be set\n");
    ok(Choose(L"Accent color", L"From background") == 0, "Picking the accent from the background failed\n");
    ok(RegGetValueW(HKEY_CURRENT_USER, ACCENT_KEY, L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette, &Size) ==
               ERROR_SUCCESS && Size == sizeof(Palette) && abs(Palette[12] - 0) <= 1 && abs(Palette[13] - 145) <= 1 &&
           abs(Palette[14] - 63) <= 1 && abs(Palette[4] - 105) <= 1 && abs(Palette[5] - 208) <= 1 &&
           abs(Palette[6] - 146) <= 1,
       "A green wallpaper gave the accent %u,%u,%u (dark %u,%u,%u) instead of the spec's extraction 0,145,63 (dark 105,208,146)\n",
       Palette[12], Palette[13], Palette[14], Palette[4], Palette[5], Palette[6]);
    ok(DumpPersonalization(), "The Settings rows could not be listed\n");
    ok_shows(L"Color | Accent color | From background");
    {
        HKEY Key = NULL;
        HANDLE Changed = CreateEventW(NULL, TRUE, FALSE, NULL);
        WCHAR Purple[MAX_PATH];

        GetTempPathW(_countof(Purple), Purple);
        lstrcatW(Purple, L"lntaccentwall2.bmp");
        ok(WriteSolidBitmap(Purple, RGB(160, 40, 200)), "The second test wallpaper could not be written\n");
        RegOpenKeyExW(HKEY_CURRENT_USER, ACCENT_KEY, 0, KEY_NOTIFY | KEY_QUERY_VALUE, &Key);
        ok(Key && Changed && RegNotifyChangeKeyValue(Key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, Changed, TRUE) == ERROR_SUCCESS,
           "The accent key could not be watched\n");
        ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Purple, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE),
           "The second test wallpaper could not be set\n");
        ok(Changed && WaitForSingleObject(Changed, 5000) == WAIT_OBJECT_0,
           "A wallpaper changed outside Settings did not update the accent taken from the background\n");
        Size = sizeof(Palette);
        ok(RegGetValueW(HKEY_CURRENT_USER, ACCENT_KEY, L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette, &Size) ==
                   ERROR_SUCCESS && abs(Palette[12] - 158) <= 1 && abs(Palette[13] - 71) <= 1 && abs(Palette[14] - 190) <= 1 &&
               abs(Palette[4] - 217) <= 1 && abs(Palette[5] - 155) <= 1 && abs(Palette[6] - 242) <= 1,
           "A purple wallpaper set outside Settings gave the accent %u,%u,%u (dark %u,%u,%u) instead of 158,71,190 (dark "
           "217,155,242)\n", Palette[12], Palette[13], Palette[14], Palette[4], Palette[5], Palette[6]);
        if (Key)
            RegCloseKey(Key);
        if (Changed)
            CloseHandle(Changed);
        DeleteFileW(Purple);
    }
    ok(Choose(L"Accent color", L"Azure") == 0, "Picking the azure accent failed\n");
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Saved, SPIF_UPDATEINIFILE);
    DeleteFileW(Path);
}

static VOID
TestPair(HMODULE Engine)
{
    PFN_SET_PART pSetPart = (PFN_SET_PART)GetProcAddress(Engine, "LntThemeSetPart");
    SELECTION Before, After;

    DeleteSelection(LNT_THEME_VALUE_DEFAULTLIGHT);
    DeleteSelection(LNT_THEME_VALUE_DEFAULTDARK);
    if (pSetPart)
    {
        ReadSelection(&Before);
        ok(pSetPart(LntThemeKindDefaultLight, L"LntNoSuchTheme") == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND),
           "A missing light global theme was not refused\n");
        ok(pSetPart(LntThemeKindDefaultDark, L"..\\x") == E_INVALIDARG, "A path was accepted as the dark global theme\n");
        ReadSelection(&After);
        CheckOnly(&Before, &After, 0, "A refused pair entry");
    }
    if (pSetPart)
    {
        ok(pSetPart(LntThemeKindDefaultLight, NULL) == S_OK && pSetPart(LntThemeKindDefaultDark, NULL) == S_OK,
           "The pair could not be cleared back to its defaults\n");
        ReadSelection(&After);
        ok(!After.Value[8][0] && !After.Value[9][0], "Clearing the pair left '%ls' and '%ls'\n", After.Value[8],
           After.Value[9]);
    }
}

typedef struct _CONTROLS
{
    HWND Parent;
    HWND Light;
    HWND Dark;
    HWND Swatch[11];
    UINT Swatches;
} CONTROLS;

static BOOL CALLBACK
FindControls(HWND Window, LPARAM Param)
{
    static const PCWSTR Accents[] = { L"From background", L"Azure", L"Indigo", L"Violet", L"Pink", L"Red", L"Orange", L"Amber",
                                      L"Green", L"Teal", L"Graphite" };
    CONTROLS *Controls = (CONTROLS *)Param;
    WCHAR Class[32], Text[64];

    if (GetParent(Window) != Controls->Parent || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpiW(Class, L"Button") || !GetWindowTextW(Window, Text, _countof(Text)))
        return TRUE;
    if (!lstrcmpW(Text, L"Light"))
        Controls->Light = Window;
    if (!lstrcmpW(Text, L"Dark"))
        Controls->Dark = Window;
    for (UINT i = 0; i < _countof(Accents); i++)
    {
        if (!lstrcmpW(Text, Accents[i]))
        {
            Controls->Swatch[i] = Window;
            Controls->Swatches++;
        }
    }
    return TRUE;
}

static RECT
ClientBox(HWND Parent, HWND Child)
{
    RECT Box;

    GetWindowRect(Child, &Box);
    MapWindowPoints(NULL, Parent, (POINT *)&Box, 2);
    return Box;
}

#define DIP(x) MulDiv((x), (int)Dpi, 96)

static LONG
ContentGutter(HWND Window)
{
    HWND Child = NULL;
    RECT Client, Box;

    GetClientRect(Window, &Client);
    while ((Child = FindWindowExW(Window, Child, L"ScrollBar", NULL)) != NULL)
    {
        if (!IsWindowVisible(Child))
            continue;
        GetWindowRect(Child, &Box);
        MapWindowPoints(NULL, Window, (POINT *)&Box, 2);
        if (Box.top > Client.top && Box.right > Client.right - 24)
            return Client.right - Box.left;
    }
    return 0;
}

static VOID
TestGeometry(VOID)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    CONTROLS Controls = { 0 };
    RECT Client;
    HWND Window;
    UINT Dpi;
    LONG Space, Width, Left, Right;

    SettingsPath(Path);
    wsprintfW(Command, L"\"%s\" ms-settings:personalization", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(0, "systemsettings.exe did not start: %lu\n", GetLastError());
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing\n");
    if (!Window)
        goto Done;
    Dpi = GetDpiForWindow(Window);
    Controls.Parent = Window;
    EnumChildWindows(Window, FindControls, (LPARAM)&Controls);
    ok(!Controls.Light && !Controls.Dark, "Personalization still draws the Light and Dark theme cards\n");
    ok(Controls.Swatches == 11, "%u accent swatches instead of From background and the spec's 10\n", Controls.Swatches);
    GetClientRect(Window, &Client);
    Space = max(0, Client.right - DIP(248) - 2 * DIP(44) - ContentGutter(Window));
    Width = min(Space, DIP(800));
    Left = DIP(248) + DIP(44) + (Space - Width) / 2;
    Right = Left + Width;

    if (Controls.Swatches == 11)
    {
        for (UINT i = 0; i < 11; i++)
        {
            RECT Box = ClientBox(Window, Controls.Swatch[i]), Next;

            ok(Box.right - Box.left == DIP(30) && Box.bottom - Box.top == DIP(30), "Swatch %u is %ldx%ld instead of 30x30\n",
               i, Box.right - Box.left, Box.bottom - Box.top);
            if (i == 10)
            {
                ok(Box.right == Right - DIP(16), "The last swatch ends at %ld instead of %ld\n", Box.right,
                   Right - DIP(16));
                break;
            }
            Next = ClientBox(Window, Controls.Swatch[i + 1]);
            if (Next.top == Box.top)
                ok(Next.left == Box.right + DIP(10), "Swatch %u starts %ld after swatch %u instead of 10\n", i + 1,
                   Next.left - Box.right, i);
            else
            {
                ok(Box.right == Right - DIP(16), "The swatch line ends at %ld instead of %ld\n", Box.right,
                   Right - DIP(16));
                ok(Next.top == Box.bottom + DIP(10), "A swatch line starts %ld below the previous instead of 10\n",
                   Next.top - Box.bottom);
            }
        }
    }
    PostMessageW(Window, WM_CLOSE, 0, 0);
Done:
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(ThemeParts)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_SET_PART pSetPart = Engine ? (PFN_SET_PART)GetProcAddress(Engine, "LntThemeSetPart") : NULL;
    SELECTION Saved;
    DWORD Apps = 1, System = 1;
    BYTE Palette[32];
    DWORD PaletteSize = sizeof(Palette);
    BOOL HadPalette;

    ok(Engine != NULL, "lnttheme.dll is missing\n");
    if (!Engine || !pClear || !pApply)
        return;
    ReadSelection(&Saved);
    ReadDword(PERSONALIZE_KEY, L"AppsUseLightTheme", &Apps);
    ReadDword(PERSONALIZE_KEY, L"SystemUsesLightTheme", &System);
    HadPalette = RegGetValueW(HKEY_CURRENT_USER, ACCENT_KEY, L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette,
                              &PaletteSize) == ERROR_SUCCESS;

    pClear();
    if (pSetPart)
        pSetPart(LntThemeKindLayout, NULL);
    TestEngine(Engine);
    TestRows(Engine);
    TestPair(Engine);
    TestPackageAccent(Engine);
    TestEarzuAccent(Engine);
    TestWallpaperAccent();
    pClear();
    WriteDword(PERSONALIZE_KEY, L"AppsUseLightTheme", 1);
    WriteDword(PERSONALIZE_KEY, L"SystemUsesLightTheme", 1);
    TestGeometry();

    pClear();
    if (Saved.Value[0][0])
        pApply(Saved.Value[0]);
    if (pSetPart)
        pSetPart(LntThemeKindLayout, Saved.Value[7][0] ? Saved.Value[7] : NULL);
    for (UINT i = 8; i < PART_COUNT; i++)
    {
        HKEY Key;

        if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) !=
            ERROR_SUCCESS)
            continue;
        if (Saved.Value[i][0])
            RegSetValueExW(Key, PartValues[i], 0, REG_SZ, (const BYTE *)Saved.Value[i],
                           (lstrlenW(Saved.Value[i]) + 1) * sizeof(WCHAR));
        else
            RegDeleteValueW(Key, PartValues[i]);
        RegCloseKey(Key);
    }
    WriteDword(PERSONALIZE_KEY, L"AppsUseLightTheme", Apps);
    WriteDword(PERSONALIZE_KEY, L"SystemUsesLightTheme", System);
    if (HadPalette)
    {
        HKEY Key;

        if (RegCreateKeyExW(HKEY_CURRENT_USER, ACCENT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) ==
            ERROR_SUCCESS)
        {
            RegSetValueExW(Key, L"AccentPalette", 0, REG_BINARY, Palette, PaletteSize);
            RegCloseKey(Key);
        }
    }
}
