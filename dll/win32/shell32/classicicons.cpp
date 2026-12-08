/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shell icons shown while no visual style is active
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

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
