/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keyboard input: SendInput, the key messages of the input queues and the key state services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_KEY_EXTENDED 0x01000000
#define W32K_KEY_CONTEXT 0x20000000
#define W32K_KEY_PREVIOUS 0x40000000
#define W32K_KEY_TRANSITION 0x80000000

/* Set once Alt combined with another key into a system key: releasing Alt is then a plain key-up */
static BOOLEAN W32kAltCombination;
static PW32K_THREAD W32kInputBlocker;

BOOLEAN
W32kInputBlocked(
    _In_ BOOLEAN Injected)
{
    ASSERT(W32kIsUserLocked());
    if (W32kInputBlocker == NULL)
        return FALSE;
    return !Injected || W32kGetCurrentThread() != W32kInputBlocker;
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
    ASSERT(WakeBit == QS_KEY || WakeBit == QS_MOUSEMOVE || WakeBit == QS_MOUSEBUTTON || WakeBit == QS_RAWINPUT);

    if (Queue->Exiting)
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
    if (WakeBit == QS_KEY || WakeBit == QS_MOUSEBUTTON)
        W32kForegroundInputEvent(Window->Thread,
                                 (Message == WM_KEYDOWN || Message == WM_SYSKEYDOWN) && WParam == VK_MENU);
    InsertTailList(&Input->Messages, &Entry->Link);
    W32kWakeQueue(Queue, WakeBit);
    return Entry;
}

static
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

static
UINT
W32kLowLevelKeyMessage(
    _In_ UCHAR Vk,
    _In_ BOOLEAN Up)
{
    BOOLEAN AltDown = (Vk == VK_MENU) ? !Up : W32kIsAsyncKeyDown(VK_MENU);
    BOOLEAN ControlDown = (Vk == VK_CONTROL) ? !Up : W32kIsAsyncKeyDown(VK_CONTROL);

    if (AltDown && !ControlDown)
        return Up ? WM_SYSKEYUP : WM_SYSKEYDOWN;
    return Up ? WM_KEYUP : WM_KEYDOWN;
}

static
BOOLEAN
W32kKeyboardHookBlocks(
    _In_ const KEYBDINPUT *Key,
    _In_ UCHAR Vk,
    _In_ BOOLEAN Up,
    _In_ BOOLEAN Extended,
    _In_ BOOLEAN Injected,
    _In_ DWORD Time,
    _In_ UINT Message)
{
    BOOLEAN AltDown = (Vk == VK_MENU) ? !Up : W32kIsAsyncKeyDown(VK_MENU);
    KBDLLHOOKSTRUCT Info;

    ASSERT(W32kIsUserLockedExclusive());

    Info.vkCode = Vk;
    Info.scanCode = Key->wScan;
    /* TODO: LLKHF_LOWER_IL_INJECTED for input from a process of a lower integrity level */
    Info.flags = Injected ? LLKHF_INJECTED : 0;
    if (Extended)
        Info.flags |= LLKHF_EXTENDED;
    if (AltDown)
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

VOID
W32kKeyEvent(
    _In_ const KEYBDINPUT *Key,
    _In_opt_ HANDLE Device,
    _In_ USHORT RawFlags)
{
    PW32K_WINDOW Target;
    BOOLEAN Up = (Key->dwFlags & KEYEVENTF_KEYUP) != 0;
    BOOLEAN Extended = (Key->dwFlags & KEYEVENTF_EXTENDEDKEY) != 0;
    BOOLEAN Unicode = (Key->dwFlags & KEYEVENTF_UNICODE) != 0;
    DWORD Time = Key->time ? Key->time : W32kGetTickCount();
    BOOLEAN System;
    BOOLEAN Previous = FALSE;
    BOOLEAN AltDown;
    BOOLEAN ControlDown;
    BOOLEAN NoLegacy = FALSE;
    INPUT_MESSAGE_SOURCE Source;
    WCHAR Packet = 0;
    USHORT Scan = Key->wScan;
    UCHAR Specific = 0;
    UCHAR Vk;
    LPARAM LParam;
    UINT Message;
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());

    /* FIXME: Ctrl+Alt+Del does not lift a BlockInput block */
    if (W32kInputBlocked(Device == NULL))
        return;
    Target = W32kKeyTarget(&System);

    if (Unicode)
    {
        Vk = VK_PACKET;
        Packet = Key->wScan;
        Scan = 0;
    }
    else
    {
        if (Key->dwFlags & KEYEVENTF_SCANCODE)
            /* TODO: number pad keys (KBDNUMPAD) take their VK_NUMPAD codes while Num Lock is on */
            Vk = W32kGenericKey(W32kVkFromScan((Target != NULL) ? Target->Thread : NULL, Scan, Extended));
        else
            Vk = W32kGenericKey((UCHAR)Key->wVk);
        if (Vk == 0)
            return;
        Specific = W32kSpecificKey(Vk, Scan, Extended);
    }
    Message = W32kLowLevelKeyMessage(Vk, Up);
    if (W32kKeyboardHookBlocks(Key, Vk, Up, Extended, Device == NULL, Time, Message))
        return;
    /* TODO: raw input for the Unicode packets */
    if (!Unicode)
        NoLegacy = W32kRawKeyEvent(Key, Device, RawFlags, Vk, Up, Extended, Time, Message);
    if (!Unicode)
    {
        Previous = W32kIsAsyncKeyDown(Vk);
        W32kUpdateAsyncKeyState(Vk, Specific, !Up);
        W32kTooltipDismissKey(Vk, Up, Previous);
    }
    if (NoLegacy)
        return;
    /* TODO: hot keys and the secure attention sequence see the event first */
    /* TODO: the last input time for GetLastInputInfo */

    Target = W32kKeyTarget(&System);

    AltDown = W32kIsAsyncKeyDown(VK_MENU);
    ControlDown = W32kIsAsyncKeyDown(VK_CONTROL);
    /* TODO: delivery when the foreground queue has neither a focus nor an active window; the key is dropped */
    if (Target == NULL)
        return;

    if (Vk == VK_MENU)
    {
        if (!Up)
            System = System || !ControlDown;
        else
            System = System || !W32kAltCombination;
        W32kAltCombination = FALSE;
    }
    else if (Vk == VK_F10)
    {
        System = TRUE;
    }
    else if (AltDown && !ControlDown)
    {
        System = TRUE;
        if (!Up)
            W32kAltCombination = TRUE;
    }

    if (Up)
        Message = System ? WM_SYSKEYUP : WM_KEYUP;
    else
        Message = System ? WM_SYSKEYDOWN : WM_KEYDOWN;
    LParam = 1 | ((LPARAM)(Scan & 0xff) << 16);
    if (Extended)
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
    W32kPostInputMessage(Target, Message, Vk, (LPARAM)(ULONG)LParam, Time, Point, Key->dwExtraInfo, Packet, QS_KEY,
                         &Source);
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

VOID
W32kFreeInputMessage(
    _Inout_ PW32K_INPUT_MESSAGE Entry)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Entry->Busy);

    RemoveEntryList(&Entry->Link);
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

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message->message >= WM_KEYFIRST && Message->message <= WM_SYSKEYUP);

    if (W32Thread == NULL)
        return FALSE;
    Queue = W32kThreadQueue(W32Thread);
    Window = W32kValidateWindow(Message->hwnd);
    if (Queue == NULL || Window == NULL)
        return FALSE;
    if (Message->message == WM_KEYUP || Message->message == WM_SYSKEYUP)
        return TRUE;
    Target = (Window->Thread != NULL) ? W32kThreadQueue(Window->Thread) : NULL;
    if (Target == NULL)
        return TRUE;
    System = (Message->message == WM_SYSKEYDOWN);

    if (Message->wParam == VK_PACKET)
    {
        W32kPostMessage(Target, Message->hwnd, System ? WM_SYSCHAR : WM_CHAR, Queue->PacketChar, Message->lParam);
        return TRUE;
    }
    /* TODO: Alt with the number pad composes a character by its code */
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
    /* TODO: refuse input to a desktop that is not the input desktop and to windows of a higher integrity level */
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
        State = W32kGetKeyState(Queue->Input, (UCHAR)Vk);
    }
    W32kLeaveUser();
    return State;
}

SHORT
APIENTRY
NtUserGetAsyncKeyState(
    _In_ INT Vk)
{
    SHORT State;

    PAGED_CODE();

    if (Vk < 0 || Vk > 0xff)
        return 0;
    /* TODO: a thread whose desktop is not the input desktop reads 0 */
    W32kEnterUserExclusive();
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
        RtlCopyMemory(Queue->Input->KeyState, State, sizeof(State));
    }
    W32kLeaveUser();
    return NT_SUCCESS(Status);
}

BOOL
APIENTRY
NtUserGetKeyboardLayoutName(
    _Out_writes_(KL_NAMELENGTH) LPWSTR UserName)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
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
        ProbeForWrite(UserName, sizeof(Name), sizeof(WCHAR));
        RtlCopyMemory(UserName, Name, sizeof(Name));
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
