/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Session hot keys: RegisterHotKey and UnregisterHotKey
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_HOTKEY_MODIFIERS (MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN)

typedef struct _W32K_HOTKEY
{
    LIST_ENTRY Link;
    PW32K_THREAD Thread;
    PW32K_WINDOW Window;
    INT Id;
    UINT Modifiers;
    UINT VirtualKey;
} W32K_HOTKEY, *PW32K_HOTKEY;

static LIST_ENTRY W32kHotKeys = { &W32kHotKeys, &W32kHotKeys };

static
VOID
W32kFreeHotKey(
    _Inout_ PW32K_HOTKEY HotKey)
{
    ASSERT(W32kIsUserLockedExclusive());

    RemoveEntryList(&HotKey->Link);
    ExFreePoolWithTag(HotKey, W32K_TAG_HOTKEY);
}

VOID
W32kFreeWindowHotKeys(
    _In_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    PW32K_HOTKEY HotKey;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window != NULL);

    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Next)
    {
        Next = Entry->Flink;
        HotKey = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (HotKey->Window == Window)
            W32kFreeHotKey(HotKey);
    }
}

VOID
W32kFreeThreadHotKeys(
    _In_ PW32K_THREAD W32Thread)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    PW32K_HOTKEY HotKey;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread != NULL);

    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Next)
    {
        Next = Entry->Flink;
        HotKey = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (HotKey->Thread == W32Thread)
            W32kFreeHotKey(HotKey);
    }
}

static
BOOLEAN
W32kResolveHotKeyWindow(
    _In_opt_ HWND Handle,
    _In_ PW32K_THREAD W32Thread,
    _Out_ PW32K_WINDOW *Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    *Window = NULL;
    if (Handle == NULL)
        return TRUE;

    *Window = W32kValidateWindow(Handle);
    if (*Window == NULL)
        return FALSE;
    if ((*Window)->Thread != W32Thread)
    {
        W32kSetLastError(ERROR_WINDOW_OF_OTHER_THREAD);
        *Window = NULL;
        return FALSE;
    }
    return TRUE;
}

static
BOOL
W32kRegisterHotKeyLocked(
    _In_ PW32K_THREAD W32Thread,
    _In_opt_ HWND Handle,
    _In_ INT Id,
    _In_ UINT Modifiers,
    _In_ UINT VirtualKey)
{
    PW32K_HOTKEY Replaced = NULL;
    PW32K_HOTKEY HotKey;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kResolveHotKeyWindow(Handle, W32Thread, &Window))
        return FALSE;

    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Entry->Flink)
    {
        HotKey = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (HotKey->VirtualKey == VirtualKey &&
            (HotKey->Modifiers & W32K_HOTKEY_MODIFIERS) == (Modifiers & W32K_HOTKEY_MODIFIERS))
        {
            W32kSetLastError(ERROR_HOTKEY_ALREADY_REGISTERED);
            return FALSE;
        }
        if (HotKey->Thread == W32Thread && HotKey->Window == Window && HotKey->Id == Id)
            Replaced = HotKey;
    }

    HotKey = Replaced;
    if (HotKey == NULL)
    {
        HotKey = ExAllocatePoolZero(PagedPool, sizeof(*HotKey), W32K_TAG_HOTKEY);
        if (HotKey == NULL)
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        HotKey->Thread = W32Thread;
        HotKey->Window = Window;
        HotKey->Id = Id;
        InsertTailList(&W32kHotKeys, &HotKey->Link);
    }
    HotKey->Modifiers = Modifiers;
    HotKey->VirtualKey = VirtualKey;
    return TRUE;
}

BOOL
NTAPI
NtUserRegisterHotKey(
    _In_opt_ HWND Window,
    _In_ INT Id,
    _In_ UINT Modifiers,
    _In_ UINT VirtualKey)
{
    PW32K_THREAD W32Thread;
    BOOL Result;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return FALSE;

    W32kEnterUserExclusive();
    Result = W32kRegisterHotKeyLocked(W32Thread, Window, Id, Modifiers, VirtualKey);
    W32kLeaveUser();
    /* TODO: keyboard input posts WM_HOTKEY (wParam = Id, lParam = MAKELPARAM(modifiers, vk)) to the hot key's thread */
    return Result;
}

BOOL
NTAPI
NtUserUnregisterHotKey(
    _In_opt_ HWND Handle,
    _In_ INT Id)
{
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window;
    PW32K_HOTKEY HotKey;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return FALSE;

    W32kEnterUserExclusive();
    if (!W32kResolveHotKeyWindow(Handle, W32Thread, &Window))
    {
        W32kLeaveUser();
        return FALSE;
    }
    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Entry->Flink)
    {
        HotKey = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (HotKey->Thread == W32Thread && HotKey->Window == Window && HotKey->Id == Id)
        {
            W32kFreeHotKey(HotKey);
            W32kLeaveUser();
            return TRUE;
        }
    }
    W32kLeaveUser();
    W32kSetLastError(ERROR_HOTKEY_NOT_REGISTERED);
    return FALSE;
}
