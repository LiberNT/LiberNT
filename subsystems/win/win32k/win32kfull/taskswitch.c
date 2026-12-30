/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Alt+Tab: the keys that pick another window while Alt is held, and the switch when it is released
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_TASK_SWITCH_SESSION
{
    BOOLEAN W32kSwitching;
    HWND W32kSwitchTarget;
} W32K_TASK_SWITCH_SESSION;

W32K_DEFINE_SESSION_PART(W32kTaskSwitchSession, W32K_TASK_SWITCH_SESSION, NULL);

#define W32kTaskSwitchSessionOf() W32K_FULL_SESSION(W32kTaskSwitchSession, W32K_TASK_SWITCH_SESSION)
#define W32kSwitching (W32kTaskSwitchSessionOf()->W32kSwitching)
#define W32kSwitchTarget (W32kTaskSwitchSessionOf()->W32kSwitchTarget)

static
BOOLEAN
W32kIsSwitchCandidate(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Popup;

    ASSERT(W32kIsUserLocked());

    if (!(Window->Style & WS_VISIBLE) || (Window->Flags & W32K_WINDOW_CLOAKED) || !W32kWindowAlive(Window) || Window->Thread == NULL)
        return FALSE;
    if (!(Window->ExStyle & WS_EX_APPWINDOW) &&
        (Window->Owner != NULL || (Window->ExStyle & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))))
    {
        return FALSE;
    }
    if (!(Window->Style & WS_DISABLED))
        return TRUE;
    Popup = (Window->LastActivePopup != NULL) ? W32kValidateWindow(Window->LastActivePopup) : NULL;
    return Popup != NULL && (Popup->Style & (WS_VISIBLE | WS_DISABLED)) == WS_VISIBLE;
}

/* The next candidate in the z-order after From, or before it, around the ends; the first one without From */
static
PW32K_WINDOW
W32kNextSwitchWindow(
    _In_ PW32K_WINDOW Desktop,
    _In_opt_ PW32K_WINDOW From,
    _In_ BOOLEAN Back)
{
    PLIST_ENTRY Start = (From != NULL) ? &From->SiblingLink : &Desktop->Children;
    PLIST_ENTRY Entry = Start;
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());
    ASSERT(From == NULL || From->Parent == Desktop);

    for (;;)
    {
        Entry = Back ? Entry->Blink : Entry->Flink;
        if (Entry == Start)
            return From;
        if (Entry == &Desktop->Children)
            continue;
        Window = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (W32kIsSwitchCandidate(Window))
            return Window;
    }
}

static
PW32K_WINDOW
W32kSwitchOrigin(
    _In_ PW32K_WINDOW Desktop)
{
    PW32K_WINDOW Window = W32kValidateWindow(W32kSwitchTarget);
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();

    ASSERT(W32kIsUserLocked());

    if (!W32kSwitching)
    {
        Window = (Foreground != NULL) ? (PW32K_WINDOW)Foreground->Active : NULL;
        while (Window != NULL && Window->Owner != NULL && !(Window->ExStyle & WS_EX_APPWINDOW))
            Window = Window->Owner;
    }
    return (Window != NULL && Window->Parent == Desktop) ? Window : NULL;
}

static
VOID
W32kSwitchToTarget(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Previous;
    PW32K_WINDOW Popup;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Popup = (Window->LastActivePopup != NULL) ? W32kValidateWindow(Window->LastActivePopup) : NULL;
    if (Popup != NULL && (Popup->Style & (WS_VISIBLE | WS_DISABLED)) == WS_VISIBLE)
        Window = Popup;
    W32kThreadLock(Window, &Lock);
    if (Window->Style & WS_MINIMIZE)
        W32kPostShowWindowEvent(Window, SW_RESTORE);
    Previous = W32kGetForegroundWindow();
    if (Previous != NULL && Previous != Window)
        W32kSendNotifyMessage(W32kWindowHandle(Previous), WM_CANCELMODE, 0, 0);
    if (W32kWindowAlive(Window))
        W32kSetForegroundOtherQueue(Window);
    W32kThreadUnlock(&Lock);
}

/* TRUE when the key belongs to the switch and no window gets it. Called once the key state has the key */
BOOLEAN
W32kTaskSwitchKey(
    _In_ UCHAR Vk,
    _In_ BOOLEAN Up)
{
    PW32K_DESKTOP Input;
    PW32K_WINDOW Desktop;
    PW32K_WINDOW Window;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Vk == VK_MENU && Up && W32kSwitching && !W32kIsAsyncKeyDown(VK_MENU))
    {
        Window = W32kValidateWindow(W32kSwitchTarget);
        W32kSwitching = FALSE;
        W32kSwitchTarget = NULL;
        if (Window != NULL && W32kIsSwitchCandidate(Window))
            W32kSwitchToTarget(Window);
        return FALSE;
    }
    if (Vk == VK_ESCAPE && W32kSwitching)
    {
        if (!Up)
        {
            W32kSwitching = FALSE;
            W32kSwitchTarget = NULL;
        }
        return TRUE;
    }
    if (Vk != VK_TAB)
        return FALSE;
    /* The window gets the release: it says that Alt was not pressed alone */
    if (Up)
        return FALSE;
    if (!W32kIsAsyncKeyDown(VK_MENU) || W32kIsAsyncKeyDown(VK_CONTROL))
        return FALSE;

    Input = W32kGetInputDesktop();
    Desktop = (Input != NULL) ? W32kGetDesktopWindow(Input) : NULL;
    if (Desktop == NULL)
        return TRUE;
    /* TODO: the shell shows the windows to pick from, with their icons and titles */
    Window = W32kNextSwitchWindow(Desktop, W32kSwitchOrigin(Desktop), W32kIsAsyncKeyDown(VK_SHIFT));
    W32kSwitching = TRUE;
    W32kSwitchTarget = (Window != NULL) ? W32kWindowHandle(Window) : NULL;
    return TRUE;
}
