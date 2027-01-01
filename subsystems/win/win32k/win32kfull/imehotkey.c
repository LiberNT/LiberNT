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

typedef struct _W32K_IME_HOTKEY_SESSION
{
    LIST_ENTRY W32kImeHotKeys;
    /* FIXME: the status window setting starts shown instead of being read from the user's Input Method settings */
    BOOL W32kImeShowStatus;
} W32K_IME_HOTKEY_SESSION;

static
VOID
NTAPI
W32kInitializeImeHotKeySession(
    _Inout_ PVOID Part)
{
    W32K_IME_HOTKEY_SESSION *Session = Part;

    InitializeListHead(&Session->W32kImeHotKeys);
    Session->W32kImeShowStatus = TRUE;
}

W32K_DEFINE_SESSION_PART(W32kImeHotKeySession, W32K_IME_HOTKEY_SESSION, W32kInitializeImeHotKeySession);

#define W32kImeHotKeySessionOf() W32K_FULL_SESSION(W32kImeHotKeySession, W32K_IME_HOTKEY_SESSION)
#define W32kImeHotKeys (W32kImeHotKeySessionOf()->W32kImeHotKeys)
#define W32kImeShowStatus (W32kImeHotKeySessionOf()->W32kImeShowStatus)

/* The language whose keyboard layouts a hot key works with, LANG_NEUTRAL for all of them */
static
LANGID
W32kImeHotKeyLanguage(
    _In_ DWORD Id)
{
    if (Id >= 0x10 && Id <= 0x2F)
        return MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
    if (Id >= 0x30 && Id <= 0x4F)
        return MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT);
    if (Id >= 0x50 && Id <= 0x6F)
        return MAKELANGID(LANG_KOREAN, SUBLANG_DEFAULT);
    if (Id >= 0x70 && Id <= 0x8F)
        return MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL);
    return LANG_NEUTRAL;
}

/* A hot key with ALT, CTRL or SHIFT names the sides that count, and only a direct switch names a layout */
static
BOOLEAN
W32kIsValidImeHotKey(
    _In_ DWORD Id,
    _In_ UINT Modifiers,
    _In_opt_ HKL Layout)
{
    BOOLEAN Switch = Id >= IME_HOTKEY_DSWITCH_FIRST && Id <= IME_HOTKEY_DSWITCH_LAST;

    if (Modifiers & ~W32K_IME_HOTKEY_MODIFIERS)
        return FALSE;
    if ((Modifiers & (MOD_ALT | MOD_CONTROL | MOD_SHIFT)) && !(Modifiers & (MOD_LEFT | MOD_RIGHT)))
        return FALSE;
    return Switch == (Layout != NULL);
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
    LANGID Language = W32kImeHotKeyLanguage(ExceptId);
    LANGID Other;

    ASSERT(W32kIsUserLocked());

    for (Link = W32kImeHotKeys.Flink; Link != &W32kImeHotKeys; Link = Link->Flink)
    {
        HotKey = CONTAINING_RECORD(Link, W32K_IME_HOTKEY, Link);
        Other = W32kImeHotKeyLanguage(HotKey->Id);
        if (HotKey->Id != ExceptId && HotKey->VirtualKey == VirtualKey &&
            (HotKey->Modifiers & Mask) == (Modifiers & Mask) &&
            (Language == LANG_NEUTRAL || Other == LANG_NEUTRAL || Language == Other))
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

#define W32K_MAX_USER_IME_HOTKEYS 64

/* The user's settings take the place of every hot key set before */
VOID
NTAPI
W32kImeHotKeysChanged(
    _In_ BOOLEAN DefaultUser)
{
    PW32K_IME_HOTKEY_SETTING Settings;
    ULONG Count, Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Settings = ExAllocatePoolZero(PagedPool, W32K_MAX_USER_IME_HOTKEYS * sizeof(*Settings), W32K_TAG_IME_HOTKEY);
    if (Settings == NULL)
        return;
    while (!IsListEmpty(&W32kImeHotKeys))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&W32kImeHotKeys), W32K_IME_HOTKEY, Link), W32K_TAG_IME_HOTKEY);
    Count = W32kQueryImeHotKeys(DefaultUser, W32K_MAX_USER_IME_HOTKEYS, Settings);
    ASSERT(Count <= W32K_MAX_USER_IME_HOTKEYS);
    for (Index = 0; Index < Count; Index++)
    {
        if (W32kIsValidImeHotKey(Settings[Index].Id, Settings[Index].Modifiers, Settings[Index].Layout))
            (VOID)W32kSetImeHotKeyLocked(Settings[Index].Id, Settings[Index].Modifiers, Settings[Index].VirtualKey, Settings[Index].Layout);
    }
    ExFreePoolWithTag(Settings, W32K_TAG_IME_HOTKEY);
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

    if ((Action != W32K_IME_HOTKEY_ADD && Action != W32K_IME_HOTKEY_REMOVE) ||
        (Action == W32K_IME_HOTKEY_ADD && !W32kIsValidImeHotKey(Id, Modifiers, Layout)))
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
            W32kSetLastError(ERROR_FILE_NOT_FOUND);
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
    _In_ UINT Status,
    _In_ DWORD Mode)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Status);
    /* FIXME: the meaning of the third argument is not measured */
    UNREFERENCED_PARAMETER(Mode);

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    /* TODO: pass the open status to the keyboard layer for the Kana lock and the NLS keyboard modes */
    W32kLeaveUser();
    if (Window == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
}

/* TODO: the per-user IMM state user32 asks to refresh; IMM stays off for every user (SM_IMMENABLED 0) */
BOOL
APIENTRY
NtUserUpdatePerUserImmEnabling(VOID)
{
    PAGED_CODE();
    return TRUE;
}

/* The IME window of a thread is owned by the top-level window of the focus it serves, so it stays above it */
BOOL
APIENTRY
NtUserSetImeOwnerWindow(
    _In_ HWND ImeHandle,
    _In_opt_ HWND OwnerHandle)
{
    PW32K_WINDOW Current;
    PW32K_WINDOW Owner = NULL;
    PW32K_WINDOW Ime;
    HWND TopLevel;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Ime = W32kValidateWindow(ImeHandle);
    if (Ime == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    /* FIXME: whether the IME window of another thread may be given an owner is not measured; it is refused */
    if (Ime->Thread != W32kGetCurrentThread())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (OwnerHandle != NULL)
    {
        TopLevel = W32kTopLevelWindow(OwnerHandle);
        Owner = (TopLevel != NULL) ? W32kValidateWindow(TopLevel) : NULL;
        if (Owner == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return FALSE;
        }
        for (Current = Owner; Current != NULL; Current = Current->Owner)
        {
            if (Current == Ime)
            {
                W32kLeaveUser();
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
        }
    }
    Ime->Owner = Owner;
    W32kUpdateWindowView(Ime);
    W32kLeaveUser();
    return TRUE;
}

/* TODO: showing or hiding the status windows of the thread's IME windows; the setting is only reported */
BOOL
APIENTRY
NtUserCheckImeShowStatusInThread(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    BOOL Show;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread != W32kGetCurrentThread())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Show = W32kImeShowStatus;
    W32kLeaveUser();
    return Show;
}

/* TODO: the IME information the window station keeps for each keyboard layout; no layout has an IME, so every query fails */
BOOL
APIENTRY
NtUserGetImeInfoEx(
    _Inout_ PVOID ImeInfo,
    _In_ DWORD InfoClass)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(InfoClass);
    if (ImeInfo == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* TODO: the IME information the window station keeps for each keyboard layout; its layout is not measured, so none is stored */
BOOL
APIENTRY
NtUserSetImeInfoEx(
    _In_ PVOID ImeInfo)
{
    PAGED_CODE();

    if (ImeInfo == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* FIXME: the arguments are not measured: the open state and the conversion mode a keyboard layout reports stand in */
BOOL
APIENTRY
NtUserNlsKbdSendIMENotification(
    _In_ DWORD Open,
    _In_ DWORD Conversion)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Open);
    UNREFERENCED_PARAMETER(Conversion);
    /* TODO: telling the IME of the focus thread; no IME is loaded for a keyboard layout */
    return TRUE;
}

/* FIXME: the arguments are not measured: the layout and the previous layout of the calling thread stand in */
BOOL
APIENTRY
NtUserSetThreadLayoutHandles(
    _In_opt_ HKL Layout,
    _In_opt_ HKL Previous)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Layout);
    UNREFERENCED_PARAMETER(Previous);
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    /* TODO: the layout handles a thread keeps apart from its active keyboard layout */
    return TRUE;
}
