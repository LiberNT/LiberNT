/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Registry change notifications for installed applications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define CURRENT_VERSION_KEY L"Software\\Microsoft\\Windows\\CurrentVersion"
#define UNINSTALL_KEY CURRENT_VERSION_KEY L"\\Uninstall"

static LSTATUS
WatchUninstallKey(HKEY root, REGSAM view, HANDLE event, HKEY *key)
{
    LSTATUS status = RegOpenKeyExW(root, UNINSTALL_KEY, 0, KEY_NOTIFY | view, key);
    if (status != ERROR_SUCCESS)
        return status;

    status = RegNotifyChangeKeyValue(*key, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, event, TRUE);
    if (status != ERROR_SUCCESS)
        RegCloseKey(*key);
    return status;
}

static HKEY
WatchApps(HKEY root, REGSAM view, HANDLE event)
{
    HKEY key, parent;
    LSTATUS status = WatchUninstallKey(root, view, event, &key);

    if (status == ERROR_SUCCESS)
        return key;
    if (status != ERROR_FILE_NOT_FOUND && status != ERROR_KEY_DELETED)
        return NULL;

    if (RegOpenKeyExW(root, CURRENT_VERSION_KEY, 0, KEY_NOTIFY | view, &parent) != ERROR_SUCCESS)
        return NULL;
    if (RegNotifyChangeKeyValue(parent, FALSE, REG_NOTIFY_CHANGE_NAME, event, TRUE) == ERROR_SUCCESS)
    {
        status = WatchUninstallKey(root, view, event, &key);
        if (status == ERROR_FILE_NOT_FOUND || status == ERROR_KEY_DELETED)
            return parent;
    }
    RegCloseKey(parent);
    return status == ERROR_SUCCESS ? key : NULL;
}
