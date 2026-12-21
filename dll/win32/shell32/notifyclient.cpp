/*
 * PROJECT:     LiberNT Shell32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Client registration and legacy notification delivery
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "notifyregistration.h"

extern CRITICAL_SECTION SHELL32_ChangenotifyCS;

struct BrokerTarget
{
    HWND Window;
    UINT Message;
};

static LRESULT CALLBACK
BrokerProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR key, DWORD_PTR data)
{
    BrokerTarget *target = reinterpret_cast<BrokerTarget *>(data);
    switch (message)
    {
        case WM_BROKER_NOTIFICATION:
        {
            PIDLIST_ABSOLUTE *items = NULL;
            LONG event;
            HANDLE lock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &items, &event);
            if (!lock)
                return FALSE;
            SendMessageW(target->Window, target->Message, (WPARAM)items, event);
            SHChangeNotification_Unlock(lock);
            return TRUE;
        }
        case WM_BROKER_DESTROY:
            DestroyWindow(window);
            return 0;
        case WM_NCDESTROY:
            RemoveWindowSubclass(window, BrokerProc, key);
            SHFree(target);
            break;
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

static HWND
OpenBroker(HWND window, UINT message)
{
    BrokerTarget *target = static_cast<BrokerTarget *>(SHAlloc(sizeof(BrokerTarget)));
    if (!target)
        return NULL;
    target->Window = window;
    target->Message = message;
    HWND broker = SHCreateDefaultWorkerWindow();
    if (broker && SetWindowSubclass(broker, BrokerProc, 1, (DWORD_PTR)target))
        return broker;
    if (broker)
        DestroyWindow(broker);
    SHFree(target);
    return NULL;
}

ULONG
RegisterShellWatches(HWND target, INT sources, LONG events, UINT message,
                     INT count, SHChangeNotifyEntry *items, HWND (*server)(BOOL),
                     PackWatch pack, WatchAliases aliases)
{
    if (!events || !items || count < 1 || count > 0x7fff || !IsWindow(target))
        return INVALID_REG_ID;

    HWND desktop = server(TRUE);
    DWORD owner;
    if (!desktop || !GetWindowThreadProcessId(desktop, &owner))
        return INVALID_REG_ID;

    HWND broker = NULL;
    if (!(sources & SHCNRF_NewDelivery))
    {
        broker = OpenBroker(target, message);
        if (!broker)
            return INVALID_REG_ID;
        target = broker;
        message = WM_BROKER_NOTIFICATION;
    }
    if (!(sources & SHCNRF_InterruptLevel))
        sources &= ~SHCNRF_RecursiveInterrupt;

    ULONG id = INVALID_REG_ID;
    for (int i = 0; i < count; ++i)
    {
        LPITEMIDLIST extra[2] = {};
        if (items[i].pidl)
        {
            EnterCriticalSection(&SHELL32_ChangenotifyCS);
            aliases(extra, items[i].pidl);
            LeaveCriticalSection(&SHELL32_ChangenotifyCS);
        }
        LPCITEMIDLIST paths[] = { items[i].pidl, extra[0], extra[1] };
        for (UINT j = 0; j < _countof(paths); ++j)
        {
            if (j && !paths[j])
                continue;
            HANDLE packet = pack(id, target, message, sources, events, items[i].fRecursive,
                                 paths[j], owner, broker);
            LPREGENTRY reply = packet ? static_cast<LPREGENTRY>(SHLockShared(packet, owner)) : NULL;
            id = SubmitChangeNotifyWatch(desktop, owner, packet, reply, id, broker);
            if (reply)
                SHUnlockShared(reply);
            if (packet)
                SHFreeShared(packet, owner);
            if (id == INVALID_REG_ID)
                break;
        }
        ILFree(extra[0]);
        ILFree(extra[1]);
        if (id == INVALID_REG_ID)
            break;
    }
    return id;
}
