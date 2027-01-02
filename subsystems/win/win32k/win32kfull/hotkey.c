/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Session hot keys: RegisterHotKey, the window hot keys of WM_SETHOTKEY and their keyboard dispatch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_HOTKEY_MODIFIERS (MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN)

/* HOTKEYF_SHIFT, HOTKEYF_CONTROL and HOTKEYF_ALT of commctrl.h, the modifier byte of WM_SETHOTKEY */
#define W32K_HOTKEYF_SHIFT 0x01
#define W32K_HOTKEYF_CONTROL 0x02
#define W32K_HOTKEYF_ALT 0x04

typedef struct _W32K_HOTKEY
{
    LIST_ENTRY Link;
    PW32K_THREAD Thread;
    PW32K_WINDOW Window;
    INT Id;
    UINT Modifiers;
    UINT VirtualKey;
    BOOLEAN WindowHotKey;
    WORD Setting;
} W32K_HOTKEY, *PW32K_HOTKEY;

typedef struct _W32K_HOTKEY_SESSION
{
    LIST_ENTRY W32kHotKeys;
    BOOLEAN W32kModifiersArmed;
} W32K_HOTKEY_SESSION;

static
VOID
NTAPI
W32kInitializeHotKeySession(
    _Inout_ PVOID Part)
{
    W32K_HOTKEY_SESSION *Session = Part;

    InitializeListHead(&Session->W32kHotKeys);
}

W32K_DEFINE_SESSION_PART(W32kHotKeySession, W32K_HOTKEY_SESSION, W32kInitializeHotKeySession);

#define W32kHotKeySessionOf() W32K_FULL_SESSION(W32kHotKeySession, W32K_HOTKEY_SESSION)
#define W32kHotKeys (W32kHotKeySessionOf()->W32kHotKeys)
#define W32kModifiersArmed (W32kHotKeySessionOf()->W32kModifiersArmed)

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
    if (W32kIsSystemHotKey(Modifiers, VirtualKey))
    {
        W32kSetLastError(ERROR_HOTKEY_ALREADY_REGISTERED);
        return FALSE;
    }

    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Entry->Flink)
    {
        HotKey = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (HotKey->WindowHotKey)
            continue;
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
    if (Modifiers & ~(MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN | MOD_NOREPEAT))
    {
        W32kSetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Result = W32kRegisterHotKeyLocked(W32Thread, Window, Id, Modifiers, VirtualKey);
    W32kLeaveUser();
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
        if (!HotKey->WindowHotKey && HotKey->Thread == W32Thread && HotKey->Window == Window && HotKey->Id == Id)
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

static
PW32K_HOTKEY
W32kFindWindowHotKey(
    _In_ PW32K_WINDOW Window)
{
    PW32K_HOTKEY HotKey;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Entry->Flink)
    {
        HotKey = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (HotKey->WindowHotKey && HotKey->Window == Window)
            return HotKey;
    }
    return NULL;
}

/* WM_SETHOTKEY in DefWindowProc: -1 for an invalid key, 0 for an invalid window, 2 when another window has the key */
LRESULT
W32kSetWindowHotKeyLocked(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam)
{
    UCHAR VirtualKey = LOBYTE(LOWORD(WParam));
    UCHAR Flags = HIBYTE(LOWORD(WParam));
    PW32K_HOTKEY HotKey, Other;
    PLIST_ENTRY Entry;
    UINT Modifiers = 0;
    BOOLEAN Shared = FALSE;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window) || (Window->Style & (WS_CHILD | WS_POPUP)) == WS_CHILD || Window->Thread == NULL)
        return 0;
    if (VirtualKey == VK_ESCAPE || VirtualKey == VK_SPACE || VirtualKey == VK_TAB || VirtualKey == VK_PACKET)
        return -1;
    HotKey = W32kFindWindowHotKey(Window);
    if (HotKey != NULL)
        W32kFreeHotKey(HotKey);
    if (VirtualKey == 0)
        return 1;

    if (Flags & W32K_HOTKEYF_SHIFT)
        Modifiers |= MOD_SHIFT;
    if (Flags & W32K_HOTKEYF_CONTROL)
        Modifiers |= MOD_CONTROL;
    if (Flags & W32K_HOTKEYF_ALT)
        Modifiers |= MOD_ALT;
    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Entry->Flink)
    {
        Other = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (Other->WindowHotKey && Other->VirtualKey == VirtualKey && Other->Modifiers == Modifiers)
            Shared = TRUE;
    }

    HotKey = ExAllocatePoolZero(PagedPool, sizeof(*HotKey), W32K_TAG_HOTKEY);
    if (HotKey == NULL)
        return 0;
    HotKey->Thread = Window->Thread;
    HotKey->Window = Window;
    HotKey->Modifiers = Modifiers;
    HotKey->VirtualKey = VirtualKey;
    HotKey->WindowHotKey = TRUE;
    /* FIXME: HOTKEYF_EXT is kept for WM_GETHOTKEY but a press matches the key whether it is extended or not */
    HotKey->Setting = LOWORD(WParam);
    InsertTailList(&W32kHotKeys, &HotKey->Link);
    return Shared ? 2 : 1;
}

/* WM_GETHOTKEY: the key in the low byte and the HOTKEYF_* modifiers in the high byte, or 0 */
LRESULT
W32kGetWindowHotKeyLocked(
    _In_ PW32K_WINDOW Window)
{
    PW32K_HOTKEY HotKey;

    ASSERT(W32kIsUserLocked());

    HotKey = W32kFindWindowHotKey(Window);
    return (HotKey != NULL) ? HotKey->Setting : 0;
}

static
BOOLEAN
W32kReportHotKeyAs(
    _In_ PW32K_HOTKEY HotKey,
    _In_ UINT Modifiers,
    _In_ UINT VirtualKey)
{
    PW32K_QUEUE Queue;
    HWND Handle;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(HotKey->Thread != NULL);

    Queue = (HotKey->Window != NULL) ? W32kWindowQueue(HotKey->Window) : W32kThreadQueue(HotKey->Thread);
    if (Queue == NULL)
        return FALSE;
    Handle = W32kWindowHandle(HotKey->Window);
    /* The thread the hot key reaches received the input, so it may set the foreground window */
    W32kForegroundInputEvent(HotKey->Thread, FALSE);
    if (HotKey->WindowHotKey)
    {
        ASSERT(Handle != NULL);
        return W32kPostMessage(Queue, Handle, WM_SYSCOMMAND, SC_HOTKEY, (LPARAM)Handle);
    }
    if (!W32kPostMessage(Queue, Handle, WM_HOTKEY, (WPARAM)HotKey->Id,
                         MAKELPARAM(Modifiers, VirtualKey)))
        return FALSE;
    W32kWakeQueue(Queue, QS_HOTKEY);
    return TRUE;
}

static
BOOLEAN
W32kReportHotKey(
    _In_ PW32K_HOTKEY HotKey,
    _In_ UINT Modifiers)
{
    return W32kReportHotKeyAs(HotKey, Modifiers, HotKey->VirtualKey);
}

/* The logon process takes the secure attention sequence and its WM_LOGONNOTIFY requests on the window of its Ctrl+Alt+Del hot key */
PW32K_WINDOW
W32kFindLogonNotifyWindow(VOID)
{
    PW32K_HOTKEY HotKey;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Entry->Flink)
    {
        HotKey = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (HotKey->WindowHotKey || HotKey->Window == NULL || HotKey->VirtualKey != VK_DELETE)
            continue;
        if ((HotKey->Modifiers & W32K_HOTKEY_MODIFIERS) != (MOD_CONTROL | MOD_ALT))
            continue;
        ASSERT(HotKey->Thread != NULL);
        if (W32kIsLogonProcess(PsGetThreadProcess(HotKey->Thread->Thread)))
            return HotKey->Window;
    }
    return NULL;
}

/* A key press that matches a hot key goes to the hot key and not to the focus window */
/* A hot key of modifiers alone fires when the first of them goes up with no other key in between */
VOID
W32kModifierHotKeyLocked(
    _In_ UCHAR VirtualKey,
    _In_ UINT Modifiers,
    _In_ UINT Remaining,
    _In_ BOOLEAN Up)
{
    PW32K_HOTKEY HotKey;
    PLIST_ENTRY Entry;
    BOOLEAN Armed = W32kModifiersArmed;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Modifiers & ~W32K_HOTKEY_MODIFIERS) == 0);
    ASSERT((Remaining & ~W32K_HOTKEY_MODIFIERS) == 0);

    W32kModifiersArmed = !Up && Remaining != Modifiers;
    if (!Up || !Armed || Remaining == Modifiers)
        return;
    if (W32kIsSystemHotKey(Modifiers, 0))
    {
        W32kSystemHotKeyPressed(Modifiers, 0, FALSE);
        return;
    }
    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Entry->Flink)
    {
        HotKey = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (HotKey->VirtualKey != 0 || HotKey->WindowHotKey || (HotKey->Modifiers & W32K_HOTKEY_MODIFIERS) != Modifiers)
            continue;
        W32kReportHotKeyAs(HotKey, Remaining, VirtualKey);
        return;
    }
}

BOOLEAN
W32kDispatchHotKeyLocked(
    _In_ UCHAR VirtualKey,
    _In_ UINT Modifiers,
    _In_ BOOLEAN Repeat)
{
    PW32K_HOTKEY HotKey, Window = NULL;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Modifiers & ~W32K_HOTKEY_MODIFIERS) == 0);

    if (W32kIsSystemHotKey(Modifiers, VirtualKey))
    {
        W32kSystemHotKeyPressed(Modifiers, VirtualKey, Repeat);
        return TRUE;
    }

    /* FIXME: RegisterHotKey keys are matched before window hot keys of the same press */
    for (Entry = W32kHotKeys.Flink; Entry != &W32kHotKeys; Entry = Entry->Flink)
    {
        HotKey = CONTAINING_RECORD(Entry, W32K_HOTKEY, Link);
        if (HotKey->VirtualKey != VirtualKey)
            continue;
        if (HotKey->WindowHotKey)
        {
            if (Window == NULL && HotKey->Modifiers == Modifiers)
                Window = HotKey;
            continue;
        }
        if ((HotKey->Modifiers & W32K_HOTKEY_MODIFIERS) != Modifiers)
            continue;
        /* FIXME: a repeat of a MOD_NOREPEAT key is taken without a WM_HOTKEY until the focus window's share is measured */
        if (Repeat && (HotKey->Modifiers & MOD_NOREPEAT))
            return TRUE;
        W32kReportHotKey(HotKey, Modifiers);
        return TRUE;
    }
    if (Window == NULL)
        return FALSE;
    W32kReportHotKey(Window, Modifiers);
    return TRUE;
}
