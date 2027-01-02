/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keyboard input: SendInput, the key messages of the input queues and the key state services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "arrange.h"
#include <kbd.h>
#include <ime.h>

#define W32K_KEY_EXTENDED 0x01000000
#define W32K_KEY_CONTEXT 0x20000000
#define W32K_KEY_PREVIOUS 0x40000000
#define W32K_KEY_TRANSITION 0x80000000

/* Set once Alt combined with another key into a system key: releasing Alt is then a plain key-up, until Alt is pressed
 * without Ctrl again */
typedef struct _W32K_KEYBOARD_SESSION
{
    BOOLEAN W32kAltCombination;
    PW32K_THREAD W32kInputBlocker;
    UCHAR W32kSasModifiers;
    UCHAR W32kPhysicalModifiers;
} W32K_KEYBOARD_SESSION;

W32K_DEFINE_SESSION_PART(W32kKeyboardSession, W32K_KEYBOARD_SESSION, NULL);

#define W32kKeyboardSessionOf() W32K_FULL_SESSION(W32kKeyboardSession, W32K_KEYBOARD_SESSION)
#define W32kAltCombination (W32kKeyboardSessionOf()->W32kAltCombination)
#define W32kInputBlocker (W32kKeyboardSessionOf()->W32kInputBlocker)
#define W32kSasModifiers (W32kKeyboardSessionOf()->W32kSasModifiers)
#define W32kPhysicalModifiers (W32kKeyboardSessionOf()->W32kPhysicalModifiers)

/* The physical Ctrl and Alt keys, by their scan code set 1 codes: tracked apart from the key state, which a blocked input leaves untouched */
#define W32K_SAS_LCONTROL 0x01
#define W32K_SAS_RCONTROL 0x02
#define W32K_SAS_LALT 0x04
#define W32K_SAS_RALT 0x08
#define W32K_SAS_CONTROL (W32K_SAS_LCONTROL | W32K_SAS_RCONTROL)
#define W32K_SAS_ALT (W32K_SAS_LALT | W32K_SAS_RALT)
#define W32K_SCAN_CONTROL 0x1D
#define W32K_SCAN_ALT 0x38
#define W32K_SCAN_DELETE 0x53

BOOLEAN
W32kInputBlocked(
    _In_ BOOLEAN Injected)
{
    ASSERT(W32kIsUserLocked());
    if (W32kInputBlocker == NULL)
        return FALSE;
    return !Injected || W32kGetCurrentThread() != W32kInputBlocker;
}

static
BOOLEAN
W32kTrackSecureAttention(
    _In_ const KEYBDINPUT *Key)
{
    BOOLEAN Up = (Key->dwFlags & KEYEVENTF_KEYUP) != 0;
    BOOLEAN Extended = (Key->dwFlags & KEYEVENTF_EXTENDEDKEY) != 0;
    UCHAR Bit;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Key->dwFlags & KEYEVENTF_SCANCODE);

    switch (Key->wScan)
    {
        case W32K_SCAN_CONTROL:
            Bit = Extended ? W32K_SAS_RCONTROL : W32K_SAS_LCONTROL;
            break;
        case W32K_SCAN_ALT:
            Bit = Extended ? W32K_SAS_RALT : W32K_SAS_LALT;
            break;
        case W32K_SCAN_DELETE:
            return !Up && (W32kSasModifiers & W32K_SAS_CONTROL) && (W32kSasModifiers & W32K_SAS_ALT);
        default:
            return FALSE;
    }
    if (Up)
        W32kSasModifiers &= (UCHAR)~Bit;
    else
        W32kSasModifiers |= Bit;
    return FALSE;
}

VOID
W32kBlockInputThreadExit(
    _In_ PW32K_THREAD W32Thread)
{
    ASSERT(W32kIsUserLockedExclusive());
    if (W32kInputBlocker == W32Thread)
        W32kInputBlocker = NULL;
}

static
UCHAR
W32kGenericKey(
    _In_ UCHAR Vk)
{
    switch (Vk)
    {
        case VK_LSHIFT:
        case VK_RSHIFT:
            return VK_SHIFT;
        case VK_LCONTROL:
        case VK_RCONTROL:
            return VK_CONTROL;
        case VK_LMENU:
        case VK_RMENU:
            return VK_MENU;
        default:
            return Vk;
    }
}

PW32K_INPUT_MESSAGE
W32kPostInputMessage(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ DWORD Time,
    _In_ POINT Point,
    _In_ ULONG_PTR ExtraInfo,
    _In_ WCHAR Packet,
    _In_ ULONG WakeBit,
    _In_opt_ const INPUT_MESSAGE_SOURCE *Source)
{
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);
    PW32K_QUEUE Queue = W32kThreadQueue(Window->Thread);
    PW32K_INPUT_MESSAGE Entry;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);
    ASSERT(Queue != NULL);
    ASSERT(Queue->Input == Input);
    ASSERT(WakeBit == QS_KEY || WakeBit == QS_MOUSEMOVE || WakeBit == QS_MOUSEBUTTON || WakeBit == QS_RAWINPUT ||
           WakeBit == QS_POINTER);

    if (Queue->Exiting)
        return NULL;
    if (Source != NULL && Source->originId == IMO_INJECTED && !W32kInjectedInputAllowed(Window))
        return NULL;
    Entry = ExAllocatePoolZero(PagedPool, sizeof(*Entry), W32K_TAG_INPUT_MESSAGE);
    if (Entry == NULL)
        return NULL;
    Entry->Thread = Window->Thread;
    Entry->Message.hwnd = W32kWindowHandle(Window);
    Entry->Message.message = Message;
    Entry->Message.wParam = WParam;
    Entry->Message.lParam = LParam;
    Entry->Message.time = Time;
    Entry->Message.pt = Point;
    Entry->ExtraInfo = (LPARAM)ExtraInfo;
    Entry->Packet = Packet;
    Entry->WakeBit = WakeBit;
    Entry->Translated = (WakeBit == QS_KEY || WakeBit == QS_RAWINPUT);
    if (Source != NULL)
        Entry->Source = *Source;
    if ((WakeBit == QS_KEY && Message != WM_KEYUP && Message != WM_SYSKEYUP) ||
        (WakeBit == QS_MOUSEBUTTON && Message != WM_MOUSEWHEEL && Message != WM_MOUSEHWHEEL))
        W32kForegroundInputEvent(Window->Thread,
                                 (Message == WM_KEYDOWN || Message == WM_SYSKEYDOWN) && WParam == VK_MENU);
    InsertTailList(&Input->Messages, &Entry->Link);
    if (WakeBit & (QS_KEY | QS_MOUSEBUTTON))
        W32kKeyStateChanged();
    W32kWakeQueue(Queue, WakeBit);
    return Entry;
}

/* A key goes to the window that has the focus when it is read; without a focus window it is a system key of the active one */
VOID
W32kRetargetKeys(
    _In_ PW32K_INPUT_QUEUE Input)
{
    PW32K_WINDOW Target = (PW32K_WINDOW)(Input->Focus != NULL ? Input->Focus : Input->Active);
    PW32K_INPUT_MESSAGE Entry;
    PW32K_QUEUE Previous;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLockedExclusive());

    if (Target == NULL || W32kThreadQueue(Target->Thread) == NULL || W32kThreadQueue(Target->Thread)->Exiting)
        return;
    for (Link = Input->Messages.Flink; Link != &Input->Messages; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->WakeBit != QS_KEY || Entry->Busy || Entry->Dead)
            continue;
        if (Input->Focus == NULL && !Entry->WithoutFocus && Entry->Message.message < WM_SYSKEYDOWN)
        {
            Entry->Message.message += WM_SYSKEYDOWN - WM_KEYDOWN;
            Entry->WithoutFocus = TRUE;
        }
        else if (Input->Focus != NULL && Entry->WithoutFocus)
        {
            ASSERT(Entry->Message.message >= WM_SYSKEYDOWN);
            Entry->Message.message -= WM_SYSKEYDOWN - WM_KEYDOWN;
            Entry->WithoutFocus = FALSE;
        }
        Entry->Message.hwnd = W32kWindowHandle(Target);
        if (Entry->Thread == Target->Thread)
            continue;
        Previous = W32kThreadQueue(Entry->Thread);
        Entry->Thread = Target->Thread;
        if (Previous != NULL)
            W32kRefreshQueueBits(Previous);
        W32kWakeQueue(W32kThreadQueue(Target->Thread), QS_KEY);
    }
}

static
UINT
W32kHotKeyModifiers(VOID)
{
    UINT Modifiers = 0;

    if (W32kIsAsyncKeyDown(VK_MENU))
        Modifiers |= MOD_ALT;
    if (W32kIsAsyncKeyDown(VK_CONTROL))
        Modifiers |= MOD_CONTROL;
    if (W32kIsAsyncKeyDown(VK_SHIFT))
        Modifiers |= MOD_SHIFT;
    if (W32kIsAsyncKeyDown(VK_LWIN) || W32kIsAsyncKeyDown(VK_RWIN))
        Modifiers |= MOD_WIN;
    return Modifiers;
}

PW32K_WINDOW
W32kKeyTarget(
    _Out_ PBOOLEAN System)
{
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();
    PW32K_WINDOW Target = (Foreground != NULL) ? (PW32K_WINDOW)Foreground->Focus : NULL;

    ASSERT(W32kIsUserLockedExclusive());

    *System = FALSE;
    if (Foreground != NULL && Target == NULL)
    {
        Target = (PW32K_WINDOW)Foreground->Active;
        *System = TRUE;
    }
    ASSERT(Target == NULL || W32kWindowInput(Target) == Foreground);
    return Target;
}

/* The Alt and Ctrl keys as they were pressed: a key that a low-level hook swallows is missing from the key state */
static
VOID
W32kTrackModifier(
    _In_ UCHAR Vk,
    _In_ BOOLEAN Up,
    _In_ BOOLEAN Extended)
{
    UCHAR Bit;

    ASSERT(W32kIsUserLockedExclusive());

    if (Vk == VK_MENU)
        Bit = Extended ? W32K_SAS_RALT : W32K_SAS_LALT;
    else if (Vk == VK_CONTROL)
        Bit = Extended ? W32K_SAS_RCONTROL : W32K_SAS_LCONTROL;
    else
        return;
    if (Up)
        W32kPhysicalModifiers &= ~Bit;
    else
        W32kPhysicalModifiers |= Bit;
}

static
UINT
W32kLowLevelKeyMessage(
    _In_ UCHAR Vk,
    _In_ BOOLEAN Up)
{
    BOOLEAN AltDown = (Vk == VK_MENU) ? !Up : (W32kPhysicalModifiers & W32K_SAS_ALT) != 0;
    BOOLEAN ControlDown = (Vk == VK_CONTROL) ? !Up : (W32kPhysicalModifiers & W32K_SAS_CONTROL) != 0;

    if (AltDown && !ControlDown)
        return Up ? WM_SYSKEYUP : WM_SYSKEYDOWN;
    return Up ? WM_KEYUP : WM_KEYDOWN;
}

static
BOOLEAN
W32kKeyboardHookBlocks(
    _In_ const KEYBDINPUT *Key,
    _In_ UCHAR Vk,
    _In_ USHORT Scan,
    _In_ BOOLEAN Up,
    _In_ BOOLEAN Extended,
    _In_ BOOLEAN Injected,
    _In_ DWORD Time,
    _In_ UINT Message)
{
    KBDLLHOOKSTRUCT Info;

    ASSERT(W32kIsUserLockedExclusive());

    Info.vkCode = Vk;
    Info.scanCode = Scan;
    /* TODO: LLKHF_LOWER_IL_INJECTED for input from a process of a lower integrity level */
    Info.flags = Injected ? LLKHF_INJECTED : 0;
    if (Extended)
        Info.flags |= LLKHF_EXTENDED;
    if (Message == WM_SYSKEYDOWN || Message == WM_SYSKEYUP)
        Info.flags |= LLKHF_ALTDOWN;
    if (Up)
        Info.flags |= LLKHF_UP;
    Info.time = Time;
    Info.dwExtraInfo = Key->dwExtraInfo;
    return W32kCallLowLevelHook(WH_KEYBOARD_LL, Message, &Info, sizeof(Info)) != 0;
}

static
BOOLEAN
W32kRawKeyEvent(
    _In_ const KEYBDINPUT *Key,
    _In_opt_ HANDLE Device,
    _In_ USHORT RawFlags,
    _In_ UCHAR Vk,
    _In_ BOOLEAN Up,
    _In_ BOOLEAN Extended,
    _In_ DWORD Time,
    _In_ UINT Message)
{
    RAWKEYBOARD Raw;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Raw, sizeof(Raw));
    Raw.MakeCode = Key->wScan;
    Raw.Flags = RawFlags | (Up ? RI_KEY_BREAK : RI_KEY_MAKE);
    if (Extended)
        Raw.Flags |= RI_KEY_E0;
    Raw.VKey = Vk;
    Raw.Message = Message;
    Raw.ExtraInformation = (ULONG)Key->dwExtraInfo;
    return W32kDeliverRawInput(RIM_TYPEKEYBOARD, Device, &Raw, sizeof(Raw), Time);
}

static
VOID
W32kSendKey(
    _In_ const KEYBDINPUT *Key,
    _In_opt_ HANDLE Device,
    _In_ USHORT RawFlags,
    _In_ UCHAR Vk,
    _In_ UCHAR Side,
    _In_ BOOLEAN Up,
    _In_ BOOLEAN ModeEnds)
{
    PW32K_INPUT_MESSAGE Entry;
    PW32K_WINDOW Target;
    BOOLEAN Extended = (Key->dwFlags & KEYEVENTF_EXTENDEDKEY) != 0;
    BOOLEAN Unicode = (Key->dwFlags & KEYEVENTF_UNICODE) != 0;
    BOOLEAN IsPacket = Unicode && Vk == VK_PACKET;
    BOOLEAN Right = Extended || Side == VK_RSHIFT;
    DWORD Time = Key->time ? Key->time : W32kGetTickCount();
    BOOLEAN WithoutFocus;
    BOOLEAN System = FALSE;
    BOOLEAN Previous = FALSE;
    BOOLEAN AltDown;
    BOOLEAN ControlDown;
    BOOLEAN NoLegacy = FALSE;
    INPUT_MESSAGE_SOURCE Source;
    /* A packet carries its character in the scan code, all of it only when no virtual key comes along */
    USHORT Scan = (Unicode && Key->wVk == 0) ? Key->wScan : (Key->wScan & 0xff);
    UCHAR Specific = W32kSpecificKey(Vk, Right);
    UCHAR HookVk;
    LPARAM LParam;
    UINT Modifiers;
    UINT Message;
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Vk != 0);
    ASSERT(Up || !ModeEnds);
    ASSERT(Side == 0 || Specific != 0);

    W32kTrackModifier(Vk, Up, Extended);
    Message = W32kLowLevelKeyMessage(Vk, Up);
    HookVk = (Side != 0) ? Side : (Vk == VK_SHIFT) ? VK_LSHIFT : (Specific != 0) ? Specific : Vk;
    if (W32kKeyboardHookBlocks(Key, HookVk, Scan, Up, Extended || Side == VK_RSHIFT, Device == NULL, Time, Message))
        return;
    if (Unicode)
        NoLegacy = W32kLegacyKeysSuppressed();
    else
        NoLegacy = W32kRawKeyEvent(Key, Device, RawFlags, Vk, Up, Extended, Time, Message);
    Previous = W32kIsAsyncKeyDown(Vk);
    if (IsPacket)
    {
        W32kUpdateAsyncKeyState(Vk, 0, !Up);
    }
    else
    {
        Modifiers = W32kHotKeyModifiers();
        W32kUpdateAsyncKeyState(Vk, Specific, !Up);
        if (Up != !Previous)
            W32kModifierHotKeyLocked(Vk, Modifiers, W32kHotKeyModifiers(), Up);
        if (ModeEnds)
            W32kEndKeyMode(NULL, Vk);
        W32kTooltipDismissKey(Vk, Up, Previous);
        W32kTrackLayoutToggle(Vk, Up);
    }
    W32kUpdateLastInputTime(FALSE);
    /* TODO: RIDEV_NOHOTKEYS of the foreground application's raw input registration */
    if (!IsPacket && !Up && W32kDispatchHotKeyLocked(Vk, W32kHotKeyModifiers(), Previous))
    {
        if (Vk != VK_MENU && W32kIsAsyncKeyDown(VK_MENU))
            W32kAltCombination = TRUE;
        return;
    }
    if (!IsPacket && !Up && W32kArrangeKey(Vk, W32kHotKeyModifiers()))
        return;
    if (!Up && Vk == VK_SNAPSHOT)
    {
        if (!Previous)
            W32kSnapshotKeyPressed(W32kIsAsyncKeyDown(VK_MENU) && !W32kIsAsyncKeyDown(VK_CONTROL));
        return;
    }
    if (NoLegacy)
        return;
    if (!IsPacket && W32kTaskSwitchKey(Vk, Up))
    {
        W32kAltCombination = TRUE;
        return;
    }
    /* TODO: the secure attention sequence sees the event first */

    Target = W32kKeyTarget(&WithoutFocus);

    AltDown = W32kIsAsyncKeyDown(VK_MENU);
    ControlDown = W32kIsAsyncKeyDown(VK_CONTROL);
    /* TODO: delivery when the foreground queue has neither a focus nor an active window; the key is dropped */
    if (Target == NULL)
        return;

    if (Vk == VK_MENU)
    {
        if (!Up)
            System = !ControlDown;
        else
            System = !W32kAltCombination;
        if (!Up && System)
            W32kAltCombination = FALSE;
    }
    else
    {
        System = Vk == VK_F10 || (AltDown && !ControlDown);
        if (AltDown && System)
            W32kAltCombination = TRUE;
    }

    WithoutFocus = WithoutFocus && !System;
    System = System || WithoutFocus;
    if (Up)
        Message = System ? WM_SYSKEYUP : WM_KEYUP;
    else
        Message = System ? WM_SYSKEYDOWN : WM_KEYDOWN;
    LParam = 1 | (IsPacket ? 0 : (LPARAM)(Scan & 0xff) << 16);
    if (Extended && Vk != VK_SHIFT)
        LParam |= W32K_KEY_EXTENDED;
    if (AltDown)
        LParam |= W32K_KEY_CONTEXT;
    if (Up || Previous)
        LParam |= W32K_KEY_PREVIOUS;
    if (Up)
        LParam |= W32K_KEY_TRANSITION;
    Source.deviceType = IMDT_KEYBOARD;
    Source.originId = (Device != NULL) ? IMO_HARDWARE : IMO_INJECTED;
    W32kGetCursorPosition(&Point);
    Entry = W32kPostInputMessage(Target, Message, Vk, (LPARAM)(ULONG)LParam, Time, Point, Key->dwExtraInfo,
                                 IsPacket ? Scan : 0, QS_KEY, &Source);
    if (Entry != NULL)
    {
        Entry->SpecificKey = Specific;
        W32kGetKeyChange(Vk, Specific, &Entry->KeyChange);
        Entry->Silent = Up && Specific != 0 && W32kIsAsyncKeyDown(Vk);
        Entry->ModeEnds = ModeEnds;
        Entry->WithoutFocus = WithoutFocus;
    }
}

/* The two keys of a mode pair: the one that is on goes up and the other one down; its release does nothing */
static
VOID
W32kToggleKeyMode(
    _In_ const KEYBDINPUT *Key,
    _In_opt_ HANDLE Device,
    _In_ USHORT RawFlags,
    _In_ UCHAR On,
    _In_ UCHAR Off)
{
    BOOLEAN IsOn = W32kIsAsyncKeyLocked(On) && !W32kIsAsyncKeyLocked(Off);

    if (Key->dwFlags & KEYEVENTF_KEYUP)
        return;
    W32kSendKey(Key, Device, RawFlags, IsOn ? On : Off, 0, TRUE, TRUE);
    W32kSendKey(Key, Device, RawFlags, IsOn ? Off : On, 0, FALSE, FALSE);
}

static
VOID
W32kSelectKeyMode(
    _In_ const KEYBDINPUT *Key,
    _In_opt_ HANDLE Device,
    _In_ USHORT RawFlags,
    _In_ UCHAR Vk)
{
    UCHAR Old = VK_DBE_ALPHANUMERIC;

    if (Key->dwFlags & KEYEVENTF_KEYUP)
        return;
    if (!W32kIsAsyncKeyLocked(Vk))
    {
        if (!W32kIsAsyncKeyLocked(VK_DBE_ALPHANUMERIC))
        {
            if (W32kIsAsyncKeyLocked(VK_DBE_HIRAGANA))
                Old = VK_DBE_HIRAGANA;
            else if (W32kIsAsyncKeyLocked(VK_DBE_KATAKANA))
                Old = VK_DBE_KATAKANA;
        }
        W32kSendKey(Key, Device, RawFlags, Old, 0, TRUE, TRUE);
    }
    W32kSendKey(Key, Device, RawFlags, Vk, 0, FALSE, FALSE);
}

VOID
W32kKeyEvent(
    _In_ const KEYBDINPUT *Key,
    _In_opt_ HANDLE Device,
    _In_ USHORT RawFlags)
{
    PW32K_WINDOW Target;
    PW32K_THREAD Thread;
    BOOLEAN Up = (Key->dwFlags & KEYEVENTF_KEYUP) != 0;
    BOOLEAN Extended = (Key->dwFlags & KEYEVENTF_EXTENDEDKEY) != 0;
    BOOLEAN System;
    UCHAR Param;
    UCHAR Sent;
    UCHAR Vk;

    ASSERT(W32kIsUserLockedExclusive());

    /* TODO: the hard error message box lifts a BlockInput block too */
    if (Device != NULL && (Key->dwFlags & KEYEVENTF_SCANCODE) && W32kTrackSecureAttention(Key))
        W32kInputBlocker = NULL;
    if (W32kInputBlocked(Device == NULL))
        return;
    W32kNoteInputSender(Device == NULL ? PsGetCurrentProcess() : NULL);
    if ((Key->dwFlags & KEYEVENTF_UNICODE) && (Key->wVk == 0 || Key->wVk == VK_PACKET))
    {
        W32kSendKey(Key, Device, RawFlags, VK_PACKET, 0, Up, FALSE);
        return;
    }

    Target = W32kKeyTarget(&System);
    Thread = (Target != NULL) ? Target->Thread : NULL;
    if (Key->dwFlags & KEYEVENTF_SCANCODE)
        Sent = W32kVkFromScan(Thread, Key->wScan, Extended);
    else
        Sent = (UCHAR)Key->wVk;
    Vk = W32kGenericKey(Sent);
    if (Vk == 0)
        return;

    switch (W32kNlsKeyFunction(Thread, Vk, !Up, &Param))
    {
        case KBDNLS_NULL:
        case KBDNLS_NOEVENT:
            return;
        case KBDNLS_SEND_PARAM_VK:
            Vk = Param;
            break;
        case KBDNLS_KANALOCK:
            Vk = VK_KANA;
            break;
        case KBDNLS_ALPHANUM:
            W32kSelectKeyMode(Key, Device, RawFlags, VK_DBE_ALPHANUMERIC);
            return;
        case KBDNLS_HIRAGANA:
            W32kSelectKeyMode(Key, Device, RawFlags, VK_DBE_HIRAGANA);
            return;
        case KBDNLS_KATAKANA:
            W32kSelectKeyMode(Key, Device, RawFlags, VK_DBE_KATAKANA);
            return;
        case KBDNLS_SBCSDBCS:
            W32kToggleKeyMode(Key, Device, RawFlags, VK_DBE_DBCSCHAR, VK_DBE_SBCSCHAR);
            return;
        case KBDNLS_ROMAN:
            W32kToggleKeyMode(Key, Device, RawFlags, VK_DBE_ROMAN, VK_DBE_NOROMAN);
            return;
        case KBDNLS_CODEINPUT:
            W32kToggleKeyMode(Key, Device, RawFlags, VK_DBE_CODEINPUT, VK_DBE_NOCODEINPUT);
            return;
        default:
            break;
    }
    if (Vk != 0)
        W32kSendKey(Key, Device, RawFlags, Vk, (Vk == W32kGenericKey(Sent) && Vk != Sent) ? Sent : 0, Up, FALSE);
}

ULONG
W32kInputMessageBits(
    _In_ PW32K_QUEUE Queue)
{
    PW32K_INPUT_MESSAGE Entry;
    PLIST_ENTRY Link;
    ULONG Bits = 0;

    ASSERT(W32kIsUserLocked());
    ASSERT(Queue->Input != NULL);

    for (Link = Queue->Input->Messages.Flink; Link != &Queue->Input->Messages; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->Thread == Queue->Thread && !Entry->Dead)
            Bits |= Entry->WakeBit;
    }
    return Bits;
}

BOOLEAN
W32kHasInputMessages(
    _In_ PW32K_QUEUE Queue)
{
    return W32kInputMessageBits(Queue) != 0;
}

/* A key message tells whether the thread that takes it had the key down before */
VOID
W32kMarkPreviousKeyState(
    _In_ PW32K_INPUT_QUEUE Input,
    _Inout_ PMSG Message)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message->wParam < RTL_NUMBER_OF(Input->KeyState));

    if (Input->KeyState[Message->wParam] & W32K_KEY_DOWN)
        Message->lParam |= W32K_KEY_PREVIOUS;
    else
        Message->lParam &= ~(LPARAM)W32K_KEY_PREVIOUS;
}

VOID
W32kFreeInputMessage(
    _Inout_ PW32K_INPUT_MESSAGE Entry)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Entry->Busy);

    if (Entry->Viewers != 0)
    {
        Entry->Dead = TRUE;
        return;
    }
    if (Entry->Delegated == W32kInputDelegated)
        W32kForgetDelegatedMessage(Entry);
    RemoveEntryList(&Entry->Link);
    if (Entry->WakeBit & (QS_KEY | QS_MOUSEBUTTON))
        W32kKeyStateChanged();
    W32kReleaseRawInput(Entry->RawInput);
    ExFreePoolWithTag(Entry, W32K_TAG_INPUT_MESSAGE);
}

VOID
W32kRemoveInputMessages(
    _In_ PW32K_QUEUE Queue,
    _In_opt_ HWND Window)
{
    PW32K_INPUT_MESSAGE Entry;
    PLIST_ENTRY Link;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Input != NULL);

    for (Link = Queue->Input->Messages.Flink; Link != &Queue->Input->Messages; Link = Next)
    {
        Next = Link->Flink;
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->Thread != Queue->Thread || (Window != NULL && Entry->Message.hwnd != Window))
            continue;
        if (Entry->Busy)
        {
            Entry->Dead = TRUE;
            continue;
        }
        W32kFreeInputMessage(Entry);
    }
}

/* The digit of a number pad key by its scan code, whatever Num Lock gives it as a virtual key */
static
INT
W32kAltNumpadDigit(
    _In_ const MSG *Message)
{
    if (Message->lParam & W32K_KEY_EXTENDED)
        return -1;
    switch ((Message->lParam >> 16) & 0xff)
    {
        case 0x52:
            return 0;
        case 0x4F:
            return 1;
        case 0x50:
            return 2;
        case 0x51:
            return 3;
        case 0x4B:
            return 4;
        case 0x4C:
            return 5;
        case 0x4D:
            return 6;
        case 0x47:
            return 7;
        case 0x48:
            return 8;
        case 0x49:
            return 9;
        default:
            return -1;
    }
}

/* Alt released after number pad digits: the character of that code, from the Windows code page after a leading 0, else the OEM one */
static
VOID
W32kPostAltNumpadChar(
    _Inout_ PW32K_QUEUE Queue,
    _In_ PW32K_QUEUE Target,
    _In_ const MSG *Message)
{
    /* FIXME: a code past 255 keeps its low byte until a Windows run shows what it gives */
    CHAR Byte = (CHAR)(Queue->AltNumpadValue & 0xff);
    WCHAR Char = UNICODE_NULL;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->AltNumpadDigits != 0);

    /* FIXME: the code pages are the system ones, not those of the thread's input language */
    if (Queue->AltNumpadAnsi)
        Status = RtlMultiByteToUnicodeN(&Char, sizeof(Char), NULL, &Byte, sizeof(Byte));
    else
        Status = RtlOemToUnicodeN(&Char, sizeof(Char), NULL, &Byte, sizeof(Byte));
    if (NT_SUCCESS(Status) && Char != UNICODE_NULL)
        W32kPostMessage(Target, Message->hwnd, WM_CHAR, Char, Message->lParam);
}

BOOLEAN
W32kTranslateKeyMessage(
    _In_ const MSG *Message)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;
    PW32K_QUEUE Target;
    PW32K_WINDOW Window;
    WCHAR Chars[8];
    BOOLEAN System;
    INT Count;
    INT Index;
    INT Digit;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message->message >= WM_KEYFIRST && Message->message <= WM_SYSKEYUP);

    if (W32Thread == NULL)
        return FALSE;
    Queue = W32kThreadQueue(W32Thread);
    Window = W32kValidateWindow(Message->hwnd);
    if (Queue == NULL || Window == NULL)
        return FALSE;
    Target = (Window->Thread != NULL) ? W32kThreadQueue(Window->Thread) : NULL;
    if (Message->message == WM_KEYUP || Message->message == WM_SYSKEYUP)
    {
        if (Message->wParam == VK_MENU)
        {
            if (Queue->AltNumpadDigits != 0 && Target != NULL)
                W32kPostAltNumpadChar(Queue, Target, Message);
            Queue->AltNumpadValue = 0;
            Queue->AltNumpadDigits = 0;
        }
        return TRUE;
    }
    if (Target == NULL)
        return TRUE;
    System = (Message->message == WM_SYSKEYDOWN);

    /* Alt held while number pad digits are typed composes a character by its code: the digits give no WM_SYSCHAR */
    Digit = (System && (Message->lParam & W32K_KEY_CONTEXT)) ? W32kAltNumpadDigit(Message) : -1;
    if (Digit >= 0)
    {
        if (Queue->AltNumpadDigits == 0)
            Queue->AltNumpadAnsi = (Digit == 0);
        Queue->AltNumpadValue = Queue->AltNumpadValue * 10 + (ULONG)Digit;
        if (Queue->AltNumpadDigits < MAXUCHAR)
            Queue->AltNumpadDigits++;
        return TRUE;
    }
    /* Any other key but a modifier ends the composition */
    if (Message->wParam != VK_MENU && Message->wParam != VK_SHIFT && Message->wParam != VK_CONTROL)
    {
        Queue->AltNumpadValue = 0;
        Queue->AltNumpadDigits = 0;
    }

    if (Message->wParam == VK_PACKET)
    {
        if (Queue->PacketChar != UNICODE_NULL)
            W32kPostMessage(Target, Message->hwnd, System ? WM_SYSCHAR : WM_CHAR, Queue->PacketChar, Message->lParam);
        return TRUE;
    }
    Count = W32kToUnicode(W32Thread, (UINT)Message->wParam, (UINT)((Message->lParam >> 16) & 0xff),
                          Queue->Input->KeyState, Chars, 0);
    if (Count < 0)
    {
        W32kPostMessage(Target, Message->hwnd, System ? WM_SYSDEADCHAR : WM_DEADCHAR, Chars[0], Message->lParam);
        return TRUE;
    }
    ASSERT(Count <= (INT)RTL_NUMBER_OF(Chars));
    for (Index = 0; Index < Count; Index++)
        W32kPostMessage(Target, Message->hwnd, System ? WM_SYSCHAR : WM_CHAR, Chars[Index], Message->lParam);
    return TRUE;
}

UINT
APIENTRY
NtUserSendInput(
    _In_ UINT Count,
    _In_reads_(Count) LPINPUT Inputs,
    _In_ INT Size)
{
    INPUT Input;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Blocked;
    UINT Index;

    PAGED_CODE();

    if (Size != sizeof(INPUT) || Count == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    W32kEnterUserShared();
    Blocked = W32kInputBlocked(TRUE);
    W32kLeaveUser();
    if (Blocked)
    {
        /* FIXME: the last error of input blocked by another thread is not measured yet; ERROR_ACCESS_DENIED stands in */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    /* TODO: refuse input from a thread whose desktop is not the input desktop */
    for (Index = 0; Index < Count; Index++)
    {
        _SEH2_TRY
        {
            ProbeForRead(&Inputs[Index], sizeof(Input), sizeof(ULONG));
            RtlCopyMemory(&Input, &Inputs[Index], sizeof(Input));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastError(RtlNtStatusToDosError(Status));
            return Index;
        }
        switch (Input.type)
        {
            case INPUT_KEYBOARD:
                W32kEnterUserExclusive();
                W32kKeyEvent(&Input.ki, NULL, 0);
                W32kLeaveUser();
                break;
            case INPUT_MOUSE:
                W32kEnterUserExclusive();
                W32kMouseEvent(&Input.mi, NULL, NULL);
                W32kLeaveUser();
                break;
            case INPUT_HARDWARE:
                /* TODO: hardware input for the input method */
                break;
            default:
                break;
        }
    }
    return Count;
}

/* The input injector's InjectedInputKeyboardInfo and InjectedInputMouseInfo have the layouts and flags of KEYBDINPUT and MOUSEINPUT */
static
BOOL
W32kInjectInputArray(
    _In_ const VOID *Inputs,
    _In_ UINT32 Count,
    _In_ BOOLEAN Keyboard)
{
    KEYBDINPUT Key;
    MOUSEINPUT Mouse;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Blocked;
    UINT32 Index;

    PAGED_CODE();

    if (Inputs == NULL || Count == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserShared();
    Blocked = W32kInputBlocked(TRUE);
    W32kLeaveUser();
    if (Blocked)
    {
        /* FIXME: the last error of input blocked by another thread is not measured yet; ERROR_ACCESS_DENIED stands in */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    /* FIXME: the inputInjectionBrokered right of the caller and the time offset of each entry are not measured; the time is taken as SendInput takes it */
    for (Index = 0; Index < Count; Index++)
    {
        _SEH2_TRY
        {
            if (Keyboard)
            {
                ProbeForRead((const KEYBDINPUT *)Inputs + Index, sizeof(Key), sizeof(ULONG));
                Key = ((const KEYBDINPUT *)Inputs)[Index];
            }
            else
            {
                ProbeForRead((const MOUSEINPUT *)Inputs + Index, sizeof(Mouse), sizeof(ULONG));
                Mouse = ((const MOUSEINPUT *)Inputs)[Index];
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
        W32kEnterUserExclusive();
        if (Keyboard)
            W32kKeyEvent(&Key, NULL, 0);
        else
            W32kMouseEvent(&Mouse, NULL, NULL);
        W32kLeaveUser();
    }
    return TRUE;
}

BOOL
APIENTRY
NtUserInjectKeyboardInput(
    _In_reads_(Count) const KEYBDINPUT *Inputs,
    _In_ UINT32 Count)
{
    return W32kInjectInputArray(Inputs, Count, TRUE);
}

BOOL
APIENTRY
NtUserInjectMouseInput(
    _In_reads_(Count) const MOUSEINPUT *Inputs,
    _In_ UINT32 Count)
{
    return W32kInjectInputArray(Inputs, Count, FALSE);
}

/* The state follows the messages the threads read. Without a waiting one it follows the keyboard. */
SHORT
W32kReadKeyState(
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_ UCHAR Vk)
{
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = Input->Messages.Flink; Entry != &Input->Messages; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, W32K_INPUT_MESSAGE, Link)->WakeBit & (QS_KEY | QS_MOUSEBUTTON))
            break;
    }
    if (Entry == &Input->Messages)
        W32kSyncKeyState(Input);
    return W32kGetKeyState(Input, Vk);
}

SHORT
APIENTRY
NtUserGetKeyState(
    _In_ INT Vk)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;
    SHORT State = 0;

    PAGED_CODE();

    if (W32Thread == NULL || Vk < 0 || Vk > 0xff)
        return 0;
    W32kEnterUserExclusive();
    if (NT_SUCCESS(W32kEnsureThreadState(W32Thread)))
    {
        Queue = W32kThreadQueue(W32Thread);
        ASSERT(Queue != NULL);
        State = W32kReadKeyState(Queue->Input, (UCHAR)Vk);
    }
    W32kLeaveUser();
    return State;
}

/* The keys of another process's foreground thread are read only through a desktop handle granting hooks or journal records */
static
BOOLEAN
W32kMayReadForegroundKeys(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_WINDOW Foreground = W32kGetForegroundWindow();
    OBJECT_HANDLE_INFORMATION Information;
    PVOID Desktop;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (Foreground == NULL || Foreground->Thread == NULL || Foreground->Thread->Process == W32Thread->Process)
        return TRUE;
    if (W32Thread->DesktopHandle == NULL ||
        !NT_SUCCESS(ObReferenceObjectByHandle(W32Thread->DesktopHandle, 0, ExDesktopObjectType, UserMode, &Desktop,
                                              &Information)))
        return FALSE;
    ObDereferenceObject(Desktop);
    return (Information.GrantedAccess & (DESKTOP_HOOKCONTROL | DESKTOP_JOURNALRECORD)) != 0;
}

SHORT
APIENTRY
NtUserGetAsyncKeyState(
    _In_ INT Vk)
{
    PW32K_THREAD W32Thread;
    SHORT State = 0;

    PAGED_CODE();

    if (Vk < 0 || Vk > 0xff)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    /* A thread whose desktop is not the input desktop reads no key */
    if (W32Thread != NULL && W32Thread->Desktop != NULL && W32Thread->Desktop == W32kGetInputDesktop() &&
        W32kMayReadForegroundKeys(W32Thread))
        State = W32kGetAsyncKeyState((UCHAR)Vk);
    W32kLeaveUser();
    return State;
}

BOOL
APIENTRY
NtUserGetKeyboardState(
    _Out_writes_(256) PBYTE KeyState)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;
    UCHAR State[256];
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (W32Thread == NULL)
        return FALSE;
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (NT_SUCCESS(Status))
    {
        Queue = W32kThreadQueue(W32Thread);
        ASSERT(Queue != NULL);
        RtlCopyMemory(State, Queue->Input->KeyState, sizeof(State));
    }
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
        return FALSE;
    _SEH2_TRY
    {
        ProbeForWrite(KeyState, sizeof(State), 1);
        RtlCopyMemory(KeyState, State, sizeof(State));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    return TRUE;
}

BOOL
APIENTRY
NtUserSetKeyboardState(
    _In_reads_(256) PBYTE KeyState)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;
    UCHAR State[256];
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (W32Thread == NULL)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(KeyState, sizeof(State), 1);
        RtlCopyMemory(State, KeyState, sizeof(State));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (NT_SUCCESS(Status))
    {
        Queue = W32kThreadQueue(W32Thread);
        ASSERT(Queue != NULL);
        W32kSetKeyStates(Queue->Input, State);
    }
    W32kLeaveUser();
    return NT_SUCCESS(Status);
}

BOOL
APIENTRY
NtUserGetKeyboardLayoutName(
    _Inout_ PUNICODE_STRING UserName)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    UNICODE_STRING Local;
    WCHAR Name[KL_NAMELENGTH];
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Found;

    PAGED_CODE();

    if (W32Thread == NULL)
        return FALSE;
    W32kEnterUserShared();
    Found = W32kGetThreadLayoutName(W32Thread, Name);
    W32kLeaveUser();
    if (!Found)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserName, sizeof(Local), sizeof(ULONG));
        Local = *UserName;
        if (Local.MaximumLength < sizeof(Name))
            _SEH2_YIELD(return FALSE);
        ProbeForWrite(Local.Buffer, sizeof(Name), sizeof(WCHAR));
        RtlCopyMemory(Local.Buffer, Name, sizeof(Name));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    return TRUE;
}

BOOL
APIENTRY
NtUserBlockInput(
    _In_ BOOL Block)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    BOOL Result = FALSE;

    PAGED_CODE();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    /* TODO: refuse a caller whose desktop is not the input desktop */
    W32kEnterUserExclusive();
    if (Block)
    {
        if (W32kInputBlocker == NULL)
        {
            W32kInputBlocker = W32Thread;
            Result = TRUE;
        }
    }
    else if (W32kInputBlocker == W32Thread)
    {
        W32kInputBlocker = NULL;
        Result = TRUE;
    }
    W32kLeaveUser();
    if (!Result)
    {
        /* FIXME: the last error of a refused block or unblock is not measured yet; ERROR_ACCESS_DENIED stands in */
        W32kSetLastError(ERROR_ACCESS_DENIED);
    }
    return Result;
}
