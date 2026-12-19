/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shell icons shown while no visual style is active, and the ones a theme draws itself
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <libernt/themeicons.h>

struct CLASSIC_ICON
{
    LPCWSTR Module;
    WORD Icon;
    WORD Classic;
    BOOL First;
};

struct ICON_AT_INDEX
{
    INT Index;
    WORD Icon;
};

static const CLASSIC_ICON ClassicIcons[] =
{
    { L"shell32.dll", IDI_SHELL_DOCUMENT, IDI_CLASSIC_FILE },
    { L"shell32.dll", IDI_SHELL_EXE, IDI_CLASSIC_APPLICATION_DEFAULT_ICON },
    { L"shell32.dll", IDI_SHELL_FOLDER, IDI_CLASSIC_FOLDER },
    { L"shell32.dll", IDI_SHELL_FOLDER_OPEN, IDI_CLASSIC_FOLDER_VISITING },
    { L"shell32.dll", IDI_SHELL_5_12_FLOPPY, IDI_CLASSIC_MEDIA_FLOPPY },
    { L"shell32.dll", IDI_SHELL_3_14_FLOPPY, IDI_CLASSIC_MEDIA_FLOPPY },
    { L"shell32.dll", IDI_SHELL_FDD, IDI_CLASSIC_MEDIA_FLOPPY },
    { L"shell32.dll", IDI_SHELL_FDD2, IDI_CLASSIC_MEDIA_FLOPPY },
    { L"shell32.dll", IDI_SHELL_REMOVEABLE, IDI_CLASSIC_DRIVE_REMOVABLE_MEDIA },
    { L"shell32.dll", IDI_SHELL_DRIVE, IDI_CLASSIC_DRIVE_HARDDISK },
    { L"shell32.dll", IDI_SHELL_NETDRIVE, IDI_CLASSIC_NETWORK_FS },
    { L"shell32.dll", IDI_SHELL_CDROM, IDI_CLASSIC_MEDIA_OPTICAL },
    { L"shell32.dll", IDI_SHELL_DVD_ROM, IDI_CLASSIC_MEDIA_OPTICAL },
    { L"shell32.dll", IDI_SHELL_DVD_DRIVE, IDI_CLASSIC_MEDIA_OPTICAL },
    { L"shell32.dll", IDI_SHELL_CD_ROM, IDI_CLASSIC_MEDIA_OPTICAL },
    { L"shell32.dll", IDI_SHELL_NETWORK, IDI_CLASSIC_NETWORK },
    { L"shell32.dll", IDI_SHELL_MY_COMPUTER, IDI_CLASSIC_COMPUTER },
    { L"shell32.dll", IDI_SHELL_MY_NETWORK_PLACES, IDI_CLASSIC_NETWORK },
    { L"shell32.dll", IDI_SHELL_PRINTER, IDI_CLASSIC_PRINTER },
    { L"shell32.dll", IDI_SHELL_PRINTER2, IDI_CLASSIC_PRINTER },
    { L"shell32.dll", IDI_SHELL_NET_PRINTER, IDI_CLASSIC_PRINTER_REMOTE },
    { L"shell32.dll", IDI_SHELL_RECENT_DOCUMENTS, IDI_CLASSIC_FOLDER_RECENT },
    { L"shell32.dll", IDI_SHELL_RECENT_DOCUMENTS1, IDI_CLASSIC_FOLDER_RECENT },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL, IDI_CLASSIC_PREFERENCES_DESKTOP },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL1, IDI_CLASSIC_PREFERENCES_DESKTOP },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL2, IDI_CLASSIC_PREFERENCES_DESKTOP },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL3, IDI_CLASSIC_PREFERENCES_DESKTOP },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL4, IDI_CLASSIC_PREFERENCES_DESKTOP },
    { L"shell32.dll", IDI_SHELL_SEARCH, IDI_CLASSIC_MAGNIFIER },
    { L"shell32.dll", IDI_SHELL_SEARCH1, IDI_CLASSIC_MAGNIFIER },
    { L"shell32.dll", IDI_SHELL_HELP, IDI_CLASSIC_HELP },
    { L"shell32.dll", IDI_SHELL_HELP1, IDI_CLASSIC_HELP },
    { L"shell32.dll", IDI_SHELL_HELP2, IDI_CLASSIC_HELP },
    { L"shell32.dll", IDI_SHELL_EMPTY_RECYCLE_BIN, IDI_CLASSIC_TRASH_EMPTY },
    { L"shell32.dll", IDI_SHELL_EMPTY_RECYCLE_BIN1, IDI_CLASSIC_TRASH_EMPTY },
    { L"shell32.dll", IDI_SHELL_EMPTY_RECYCLE_BIN3, IDI_CLASSIC_TRASH_EMPTY },
    { L"shell32.dll", IDI_SHELL_FULL_RECYCLE_BIN, IDI_CLASSIC_TRASH_FULL },
    { L"shell32.dll", IDI_SHELL_FULL_RECYCLE_BIN1, IDI_CLASSIC_TRASH_FULL },
    { L"shell32.dll", IDI_SHELL_FULL_RECYCLE_BIN2, IDI_CLASSIC_TRASH_FULL },
    { L"shell32.dll", IDI_SHELL_DESKTOP, IDI_CLASSIC_DESKTOP },
    { L"shell32.dll", IDI_SHELL_TEXT_FILE, IDI_CLASSIC_TEXT },
    { L"shell32.dll", IDI_SHELL_INF_FILE, IDI_CLASSIC_INI },
    { L"shell32.dll", IDI_SHELL_BAT_FILE, IDI_CLASSIC_SCRIPT },
    { L"shell32.dll", IDI_SHELL_SYSTEM_FILE, IDI_CLASSIC_APPLICATION_OBJECT },
    { L"shell32.dll", IDI_SHELL_CMD, IDI_CLASSIC_TERMINAL },
    { L"shell32.dll", IDI_SHELL_PICTURE_FILE, IDI_CLASSIC_IMAGE_BITMAP },
    { L"shell32.dll", IDI_SHELL_MUSIC_FILE, IDI_CLASSIC_AUDIO_X_GENERIC },
    { L"shell32.dll", IDI_SHELL_MY_DOCUMENTS, IDI_CLASSIC_FOLDER_DOCUMENTS },
    { L"shell32.dll", IDI_SHELL_MY_PICTURES, IDI_CLASSIC_FOLDER_PICTURES },
    { L"shell32.dll", IDI_SHELL_MY_MUSIC, IDI_CLASSIC_FOLDER_MUSIC },
    { L"shell32.dll", IDI_SHELL_MY_MOVIES, IDI_CLASSIC_FOLDER_VIDEOS },
    { L"shell32.dll", IDI_SHELL_DOWNLOADS, IDI_CLASSIC_FOLDER_DOWNLOADS },
    { L"windows.storage.dll", 123, IDI_CLASSIC_FOLDER_HOME },
    { L"libernt.exe", 3000, IDI_CLASSIC_INSTALLER, TRUE },
    { L"systemsettings.exe", 1, IDI_CLASSIC_PREFERENCES_DESKTOP, TRUE },
    { L"mmsys.cpl", 3004, IDI_CLASSIC_SPEAKER },
    { L"main.cpl", 200, IDI_CLASSIC_KEYBOARD },
    { L"usrmgr.cpl", 40, IDI_CLASSIC_PEOPLE },
};

static BOOL CALLBACK
FindIconAtIndex(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR param)
{
    ICON_AT_INDEX *find = (ICON_AT_INDEX *)param;

    if (find->Index--)
        return TRUE;
    find->Icon = IS_INTRESOURCE(name) ? LOWORD((ULONG_PTR)name) : 0;
    return FALSE;
}

BOOL
SHELL32_UsesClassicIcons(VOID)
{
    return !IsThemeActive();
}

INT
SHELL32_ClassicIconIndex(LPCWSTR file, INT index)
{
    LPCWSTR module = PathFindFileNameW(file);
    ICON_AT_INDEX find = { index, 0 };

    if (index < 0)
        find.Icon = index >= -MAXWORD ? (WORD)-index : 0;
    else if (!lstrcmpiW(module, L"shell32.dll"))
        EnumResourceNamesW(shell32_hInstance, (LPCWSTR)RT_GROUP_ICON, FindIconAtIndex, (LONG_PTR)&find);
    for (UINT i = 0; i < _countof(ClassicIcons); i++)
    {
        if ((find.Icon ? ClassicIcons[i].Icon == find.Icon : !index && ClassicIcons[i].First) &&
            !lstrcmpiW(module, ClassicIcons[i].Module))
        {
            return -(INT)ClassicIcons[i].Classic;
        }
    }
    return 0;
}

struct THEME_ICON
{
    LPCWSTR Module;
    INT Icon;       /* resource id, or the negated position in the module */
    LPCWSTR Name;
};

#define AT_POSITION(n) (-(n) - 1)

static const THEME_ICON ThemeIcons[] =
{
    { L"shell32.dll", IDI_SHELL_DOCUMENT, L"shell-file" },
    { L"shell32.dll", IDI_SHELL_RICH_TEXT, L"shell-file" },
    { L"shell32.dll", IDI_SHELL_TEXT_FILE, L"shell-file" },
    { L"shell32.dll", IDI_SHELL_INF_FILE, L"shell-file" },
    { L"shell32.dll", IDI_SHELL_SYSTEM_FILE, L"shell-file" },
    { L"shell32.dll", IDI_SHELL_EXE, L"shell-program" },
    { L"shell32.dll", IDI_SHELL_BAT_FILE, L"shell-script" },
    { L"shell32.dll", IDI_SHELL_CMD, L"shell-script" },
    { L"shell32.dll", IDI_SHELL_FOLDER, L"shell-folder" },
    { L"shell32.dll", IDI_SHELL_FOLDER_OPEN, L"shell-folder" },
    { L"shell32.dll", IDI_SHELL_DRIVE, L"shell-drive" },
    { L"shell32.dll", IDI_SHELL_REMOVEABLE, L"shell-drive" },
    { L"shell32.dll", IDI_SHELL_CDROM, L"shell-disc" },
    { L"shell32.dll", IDI_SHELL_DVD_ROM, L"shell-disc" },
    { L"shell32.dll", IDI_SHELL_DVD_DRIVE, L"shell-disc" },
    { L"shell32.dll", IDI_SHELL_CD_ROM, L"shell-disc" },
    { L"shell32.dll", IDI_SHELL_CD_ROM1, L"shell-disc" },
    { L"shell32.dll", IDI_SHELL_NETWORK, L"shell-network" },
    { L"shell32.dll", IDI_SHELL_MY_NETWORK_PLACES, L"shell-network" },
    { L"shell32.dll", IDI_SHELL_ENTIRE_NETWORK, L"shell-network" },
    { L"shell32.dll", IDI_SHELL_NETWORK_FOLDER, L"shell-network" },
    { L"shell32.dll", IDI_SHELL_MY_COMPUTER, L"shell-computer" },
    { L"shell32.dll", IDI_SHELL_PRINTER, L"shell-printer" },
    { L"shell32.dll", IDI_SHELL_PRINTER2, L"shell-printer" },
    { L"shell32.dll", IDI_SHELL_RECENT_DOCUMENTS, L"shell-recent" },
    { L"shell32.dll", IDI_SHELL_RECENT_DOCUMENTS1, L"shell-recent" },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL, L"shell-settings" },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL1, L"shell-settings" },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL2, L"shell-settings" },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL3, L"shell-settings" },
    { L"shell32.dll", IDI_SHELL_CONTROL_PANEL4, L"shell-settings" },
    { L"shell32.dll", IDI_SHELL_SEARCH, L"shell-search" },
    { L"shell32.dll", IDI_SHELL_SEARCH1, L"shell-search" },
    { L"shell32.dll", IDI_SHELL_HELP, L"shell-help" },
    { L"shell32.dll", IDI_SHELL_HELP1, L"shell-help" },
    { L"shell32.dll", IDI_SHELL_HELP2, L"shell-help" },
    { L"shell32.dll", IDI_SHELL_EMPTY_RECYCLE_BIN, L"shell-bin-empty" },
    { L"shell32.dll", IDI_SHELL_EMPTY_RECYCLE_BIN1, L"shell-bin-empty" },
    { L"shell32.dll", IDI_SHELL_EMPTY_RECYCLE_BIN3, L"shell-bin-empty" },
    { L"shell32.dll", IDI_SHELL_FULL_RECYCLE_BIN, L"shell-bin-full" },
    { L"shell32.dll", IDI_SHELL_FULL_RECYCLE_BIN1, L"shell-bin-full" },
    { L"shell32.dll", IDI_SHELL_FULL_RECYCLE_BIN2, L"shell-bin-full" },
    { L"shell32.dll", IDI_SHELL_DESKTOP, L"shell-desktop" },
    { L"shell32.dll", IDI_SHELL_FONTS_FOLDER, L"shell-fonts" },
    { L"shell32.dll", IDI_SHELL_PICTURE_FILE, L"shell-pictures" },
    { L"shell32.dll", IDI_SHELL_MUSIC_FILE, L"shell-music" },
    { L"shell32.dll", IDI_SHELL_MOVIE_FILE, L"shell-videos" },
    { L"shell32.dll", IDI_SHELL_MY_DOCUMENTS, L"shell-documents" },
    { L"shell32.dll", IDI_SHELL_MY_PICTURES, L"shell-pictures" },
    { L"shell32.dll", IDI_SHELL_MY_MUSIC, L"shell-music" },
    { L"shell32.dll", IDI_SHELL_MY_MOVIES, L"shell-videos" },
    { L"shell32.dll", IDI_SHELL_DOWNLOADS, L"shell-downloads" },
    { L"mydocs.dll", 100, L"shell-documents" },
    { L"mydocs.dll", 101, L"shell-pictures" },
    { L"mydocs.dll", 102, L"shell-documents" },
    { L"windows.storage.dll", 123, L"shell-folder" },
    { L"zipfldr.dll", AT_POSITION(0), L"shell-archive" },
    { L"iexplore.exe", AT_POSITION(1), L"shell-webpage" },
    { L"explorer.exe", AT_POSITION(1), L"app-explorer" },
    { L"shell32.dll", 512, L"app-iexplore" },
    { L"shell32.dll", IDI_SHELL_WEB_BROWSER2, L"app-iexplore" },
    { L"libernt.exe", 3000, L"shell-installer" },
    { L"libernt.exe", AT_POSITION(0), L"shell-installer" },
    { L"systemsettings.exe", 1, L"app-systemsettings" },
    { L"mmsys.cpl", 3004, L"app-sndvol" },
    { L"main.cpl", 200, L"app-osk" },
    { L"usrmgr.cpl", 40, L"shell-people" },
};

/* The theme's name for an icon of a file; whether the theme has that drawing is not checked */
BOOL
SHELL32_ThemeIconName(LPCWSTR file, INT index, LPWSTR name, SIZE_T count)
{
    LPCWSTR module = PathFindFileNameW(file);
    ICON_AT_INDEX find = { index, 0 };
    INT icon = index < 0 ? -index : AT_POSITION(index);

    if (index >= 0 && !lstrcmpiW(module, L"shell32.dll"))
    {
        EnumResourceNamesW(shell32_hInstance, (LPCWSTR)RT_GROUP_ICON, FindIconAtIndex, (LONG_PTR)&find);
        icon = find.Icon;
    }
    for (UINT i = 0; i < _countof(ThemeIcons); i++)
    {
        if (ThemeIcons[i].Icon == icon && !lstrcmpiW(module, ThemeIcons[i].Module))
            return SUCCEEDED(StringCchCopyW(name, count, ThemeIcons[i].Name));
    }
    return !index && ShellThemeProgramName(file, name, count);
}

/* NULL unless the selected theme has its own drawing for the icon */
HICON
SHELL32_LoadThemeIcon(LPCWSTR file, INT index, INT size)
{
    WCHAR name[64];

    return SHELL32_ThemeIconName(file, index, name, _countof(name)) ? ShellLoadThemeIcon(name, size) : NULL;
}
