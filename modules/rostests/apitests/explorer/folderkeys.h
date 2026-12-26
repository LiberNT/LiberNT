/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Press keys in the list of a folder window
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <commctrl.h>
#include "folderwindow.h"

#define CONTROL 0x100
#define SHIFT 0x200
#define ALT 0x400

static HANDLE FocusEvent;

static void CALLBACK OnFocus(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    SetEvent(FocusEvent);
}

/* the address had the focus before, and the list of the folder gets it after the title has changed. The window reads
 * a folder of this computer itself, between its messages, and the icons when it draws them, so the drive has to stay
 * until every item is there and drawn. The first item gets the focus when the window has read the rest too. */
static BOOL WaitForList(HWND Window, int Items)
{
    GUITHREADINFO Focus = { sizeof(Focus) };
    WCHAR Class[64];
    LRESULT Count, Item = -1;
    ULONGLONG Start;

    for (;;)
    {
        ResetEvent(FocusEvent);
        Class[0] = UNICODE_NULL;
        if (GetGUIThreadInfo(GetWindowThreadProcessId(Window, NULL), &Focus))
            GetClassNameW(Focus.hwndFocus, Class, ARRAYSIZE(Class));
        if (!wcscmp(Class, WC_LISTVIEWW))
            break;
        if (WaitWithEvents(&FocusEvent, 1) != WAIT_OBJECT_0)
        {
            ok(FALSE, "The list does not get the focus\n");
            return FALSE;
        }
    }
    /* only a test that fails goes on this long */
    Start = GetTickCount64();
    while (((Count = SendMessageW(Focus.hwndFocus, LVM_GETITEMCOUNT, 0, 0)) < Items ||
            (Item = SendMessageW(Focus.hwndFocus, LVM_GETNEXTITEM, -1, LVNI_FOCUSED)) < 0) &&
           IsWindow(Focus.hwndFocus) && GetTickCount64() - Start < WINDOW_LIMIT)
        SwitchToThread();
    ok(Count >= Items, "The list has %d items instead of %d\n", (int)Count, Items);
    ok(Item >= 0, "No item has the focus\n");
    ok(RedrawWindow(Focus.hwndFocus, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW), "RedrawWindow failed\n");
    return Count >= Items && Item >= 0;
}

static void PressAll(const WORD *Keys, UINT Count)
{
    static const struct { WORD Bit, Key; } Modifiers[] = { { CONTROL, VK_CONTROL }, { SHIFT, VK_SHIFT }, { ALT, VK_MENU } };
    UINT i, k;

    for (i = 0; i < Count && Keys[i]; i++)
    {
        for (k = 0; k < ARRAYSIZE(Modifiers); k++)
        {
            if (Keys[i] & Modifiers[k].Bit)
                PressKey(Modifiers[k].Key, 0, 0);
        }
        PressKey(LOBYTE(Keys[i]), 0, 0);
        PressKey(LOBYTE(Keys[i]), 0, KEYEVENTF_KEYUP);
        for (k = 0; k < ARRAYSIZE(Modifiers); k++)
        {
            if (Keys[i] & Modifiers[k].Bit)
                PressKey(Modifiers[k].Key, 0, KEYEVENTF_KEYUP);
        }
    }
}
