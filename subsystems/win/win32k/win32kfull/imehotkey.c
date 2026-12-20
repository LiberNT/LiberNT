/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IME hotkeys and the IME status window setting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <imm.h>

/* FIXME: the action values of NtUserSetImeHotKey stand in until measured */
#define W32K_IME_HOTKEY_ADD 1
#define W32K_IME_HOTKEY_REMOVE 2

#define W32K_IME_HOTKEY_MODIFIERS (MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_LEFT | MOD_RIGHT | MOD_ON_KEYUP | \
                                   MOD_IGNORE_ALL_MODIFIER)

typedef struct _W32K_IME_HOTKEY
{
    LIST_ENTRY Link;
    DWORD Id;
    UINT Modifiers;
    UINT VirtualKey;
    HKL Layout;
} W32K_IME_HOTKEY, *PW32K_IME_HOTKEY;

static LIST_ENTRY W32kImeHotKeys = { &W32kImeHotKeys, &W32kImeHotKeys };
/* FIXME: the status window setting starts shown instead of being read from the user's Input Method settings */
static BOOL W32kImeShowStatus = TRUE;

static
BOOLEAN
W32kIsImeHotKeyId(
    _In_ DWORD Id)
{
    return (Id >= 0x10 && Id <= 0x8F) ||
           (Id >= IME_HOTKEY_DSWITCH_FIRST && Id <= IME_HOTKEY_DSWITCH_LAST) ||
           (Id >= IME_HOTKEY_PRIVATE_FIRST && Id <= IME_HOTKEY_PRIVATE_LAST);
}

static
PW32K_IME_HOTKEY
W32kFindImeHotKeyById(
    _In_ DWORD Id)
{
    PW32K_IME_HOTKEY HotKey;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());

    for (Link = W32kImeHotKeys.Flink; Link != &W32kImeHotKeys; Link = Link->Flink)
    {
        HotKey = CONTAINING_RECORD(Link, W32K_IME_HOTKEY, Link);
        if (HotKey->Id == Id)
            return HotKey;
    }
    return NULL;
}

static
PW32K_IME_HOTKEY
W32kFindImeHotKeyByKey(
    _In_ UINT Modifiers,
    _In_ UINT VirtualKey,
    _In_ DWORD ExceptId)
{
    PW32K_IME_HOTKEY HotKey;
    PLIST_ENTRY Link;
    UINT Mask = MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_ON_KEYUP;

    ASSERT(W32kIsUserLocked());

    for (Link = W32kImeHotKeys.Flink; Link != &W32kImeHotKeys; Link = Link->Flink)
    {
        HotKey = CONTAINING_RECORD(Link, W32K_IME_HOTKEY, Link);
        if (HotKey->Id != ExceptId && HotKey->VirtualKey == VirtualKey &&
            (HotKey->Modifiers & Mask) == (Modifiers & Mask))
        {
            return HotKey;
        }
    }
    return NULL;
}

/* TODO: the keyboard input path does not look these hotkeys up and hand them to the IME yet */
BOOL
NTAPI
NtUserGetImeHotKey(
    _In_ DWORD Id,
    _Out_ PUINT Modifiers,
    _Out_ PUINT VirtualKey,
    _Out_opt_ HKL *Layout)
{
    PW32K_IME_HOTKEY HotKey;
    UINT FoundModifiers = 0, FoundKey = 0;
    HKL FoundLayout = NULL;

    PAGED_CODE();

    W32kEnterUserShared();
    HotKey = W32kFindImeHotKeyById(Id);
    if (HotKey != NULL)
    {
        FoundModifiers = HotKey->Modifiers;
        FoundKey = HotKey->VirtualKey;
        FoundLayout = HotKey->Layout;
    }
    W32kLeaveUser();
    /* FIXME: the last error of an unset hotkey stands in until measured */
    if (HotKey == NULL)
    {
        W32kSetLastError(ERROR_HOTKEY_NOT_REGISTERED);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(Modifiers, sizeof(*Modifiers), sizeof(ULONG));
        *Modifiers = FoundModifiers;
        ProbeForWrite(VirtualKey, sizeof(*VirtualKey), sizeof(ULONG));
        *VirtualKey = FoundKey;
        if (Layout != NULL)
        {
            ProbeForWrite(Layout, sizeof(*Layout), sizeof(HKL));
            *Layout = FoundLayout;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

static
BOOL
W32kSetImeHotKeyLocked(
    _In_ DWORD Id,
    _In_ UINT Modifiers,
    _In_ UINT VirtualKey,
    _In_opt_ HKL Layout)
{
    PW32K_IME_HOTKEY HotKey;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32kFindImeHotKeyByKey(Modifiers, VirtualKey, Id) != NULL)
    {
        W32kSetLastError(ERROR_HOTKEY_ALREADY_REGISTERED);
        return FALSE;
    }
    HotKey = W32kFindImeHotKeyById(Id);
    if (HotKey == NULL)
    {
        HotKey = ExAllocatePoolZero(PagedPool, sizeof(*HotKey), W32K_TAG_IME_HOTKEY);
        if (HotKey == NULL)
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        HotKey->Id = Id;
        InsertTailList(&W32kImeHotKeys, &HotKey->Link);
    }
    ASSERT(HotKey->Id == Id);
    HotKey->Modifiers = Modifiers;
    HotKey->VirtualKey = VirtualKey;
    HotKey->Layout = Layout;
    return TRUE;
}

BOOL
NTAPI
NtUserSetImeHotKey(
    _In_ DWORD Id,
    _In_ UINT Modifiers,
    _In_ UINT VirtualKey,
    _In_opt_ HKL Layout,
    _In_ DWORD Action)
{
    PW32K_IME_HOTKEY HotKey;
    BOOL Done = FALSE;

    PAGED_CODE();

    /* FIXME: the last errors of a refused hotkey stand in until measured */
    if (!W32kIsImeHotKeyId(Id) || (Action != W32K_IME_HOTKEY_ADD && Action != W32K_IME_HOTKEY_REMOVE))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Action == W32K_IME_HOTKEY_ADD &&
        ((Modifiers & ~W32K_IME_HOTKEY_MODIFIERS) || VirtualKey == 0 || VirtualKey > 0xFF ||
         ((Id < IME_HOTKEY_DSWITCH_FIRST || Id > IME_HOTKEY_DSWITCH_LAST) && Layout != NULL)))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    if (Action == W32K_IME_HOTKEY_ADD)
    {
        Done = W32kSetImeHotKeyLocked(Id, Modifiers, VirtualKey, Layout);
    }
    else
    {
        HotKey = W32kFindImeHotKeyById(Id);
        if (HotKey == NULL)
        {
            W32kSetLastError(ERROR_HOTKEY_NOT_REGISTERED);
        }
        else
        {
            RemoveEntryList(&HotKey->Link);
            ExFreePoolWithTag(HotKey, W32K_TAG_IME_HOTKEY);
            Done = TRUE;
        }
    }
    W32kLeaveUser();
    return Done;
}

BOOL
NTAPI
NtUserGetIMEShowStatus(VOID)
{
    BOOL Show;

    PAGED_CODE();

    W32kEnterUserShared();
    Show = W32kImeShowStatus;
    W32kLeaveUser();
    return Show;
}

BOOL
NTAPI
NtUserBroadcastImeShowStatusChange(
    _In_ HWND ImeWindow,
    _In_ BOOL Show)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(ImeWindow);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    /* TODO: tell the default IME window of every thread on the desktop that the status window setting changed */
    W32kImeShowStatus = Show ? TRUE : FALSE;
    W32kLeaveUser();
    return TRUE;
}

VOID
NTAPI
NtUserNotifyIMEStatus(
    _In_ HWND Handle,
    _In_ UINT Status)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Status);

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    /* TODO: pass the open status to the keyboard layer for the Kana lock and the NLS keyboard modes */
    W32kLeaveUser();
    if (Window == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
}
