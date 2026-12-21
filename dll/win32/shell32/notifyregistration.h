/*
 * PROJECT:     LiberNT Shell32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shell watch registration and rollback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WM_BROKER_DESTROY (WM_USER + 2)

typedef HANDLE (*PackWatch)(ULONG, HWND, UINT, INT, LONG, LONG, LPCITEMIDLIST, DWORD, HWND);
typedef BOOL (*WatchAliases)(LPITEMIDLIST *, PCIDLIST_ABSOLUTE);

ULONG RegisterShellWatches(HWND target, INT sources, LONG events, UINT message,
                           INT count, SHChangeNotifyEntry *items, HWND (*server)(BOOL),
                           PackWatch pack, WatchAliases aliases);

inline ULONG
SubmitChangeNotifyWatch(HWND hwndServer, DWORD dwOwnerPID, HANDLE hRegEntry,
                        LPREGENTRY entry, ULONG nRegID, HWND hwndBroker)
{
    BOOL accepted = entry && SendMessageW(hwndServer, CN_REGISTER, (WPARAM)hRegEntry, dwOwnerPID);
    if (!accepted)
    {
        if (nRegID != INVALID_REG_ID)
            SendMessageW(hwndServer, CN_UNREGISTER, nRegID, 0);
        else if (hwndBroker)
            DestroyWindow(hwndBroker);
        return INVALID_REG_ID;
    }

    return entry->nRegID;
}
