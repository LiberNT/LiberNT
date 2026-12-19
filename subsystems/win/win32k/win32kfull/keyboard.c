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

/* FIXME: scan codes map through the US layout until keyboard layouts load */
static const UCHAR W32kScanToVk[0x59] =
{
    0, VK_ESCAPE, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', VK_OEM_MINUS, VK_OEM_PLUS, VK_BACK, VK_TAB,
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', VK_OEM_4, VK_OEM_6, VK_RETURN, VK_CONTROL, 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', VK_OEM_1, VK_OEM_7, VK_OEM_3, VK_SHIFT, VK_OEM_5, 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', VK_OEM_COMMA, VK_OEM_PERIOD, VK_OEM_2, VK_SHIFT, VK_MULTIPLY, VK_MENU, VK_SPACE, VK_CAPITAL,
    VK_F1, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_NUMLOCK, VK_SCROLL, VK_HOME, VK_UP,
    VK_PRIOR, VK_SUBTRACT, VK_LEFT, VK_CLEAR, VK_RIGHT, VK_ADD, VK_END, VK_DOWN, VK_NEXT, VK_INSERT, VK_DELETE, 0,
    0, VK_OEM_102, VK_F11, VK_F12
};

static
UCHAR
W32kVkFromScan(
    _In_ USHORT Scan,
    _In_ BOOLEAN Extended)
{
    UCHAR Code = (UCHAR)Scan;

    if (Extended)
    {
        switch (Code)
        {
            case 0x1c: return VK_RETURN;
            case 0x1d: return VK_CONTROL;
            case 0x35: return VK_DIVIDE;
            case 0x38: return VK_MENU;
            case 0x5b: return VK_LWIN;
            case 0x5c: return VK_RWIN;
            case 0x5d: return VK_APPS;
            default: break;
        }
    }
    return (Code < RTL_NUMBER_OF(W32kScanToVk)) ? W32kScanToVk[Code] : 0;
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

static
BOOLEAN
W32kPostInputMessage(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ DWORD Time,
    _In_ ULONG_PTR ExtraInfo,
    _In_ WCHAR Packet)
{
    PW32K_INPUT_QUEUE Input = W32kWindowInput(Window);
    PW32K_QUEUE Queue = W32kThreadQueue(Window->Thread);
    PW32K_INPUT_MESSAGE Entry;
    DWORD Position = W32kGetMessagePos();

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);
    ASSERT(Queue != NULL);
    ASSERT(Queue->Input == Input);

    if (Queue->Exiting)
        return FALSE;
    Entry = ExAllocatePoolZero(PagedPool, sizeof(*Entry), W32K_TAG_INPUT_MESSAGE);
    if (Entry == NULL)
        return FALSE;
    Entry->Thread = Window->Thread;
    Entry->Message.hwnd = W32kWindowHandle(Window);
    Entry->Message.message = Message;
    Entry->Message.wParam = WParam;
    Entry->Message.lParam = LParam;
    Entry->Message.time = Time;
    Entry->Message.pt.x = (SHORT)LOWORD(Position);
    Entry->Message.pt.y = (SHORT)HIWORD(Position);
    Entry->ExtraInfo = (LPARAM)ExtraInfo;
    Entry->Packet = Packet;
    InsertTailList(&Input->Messages, &Entry->Link);
    W32kWakeQueue(Queue, QS_KEY);
    return TRUE;
}

static
VOID
W32kKeyEvent(
    _In_ const KEYBDINPUT *Key)
{
    PW32K_INPUT_QUEUE Foreground;
    PW32K_WINDOW Target;
    BOOLEAN Up = (Key->dwFlags & KEYEVENTF_KEYUP) != 0;
    BOOLEAN Extended = (Key->dwFlags & KEYEVENTF_EXTENDEDKEY) != 0;
    BOOLEAN System = FALSE;
    BOOLEAN Previous = FALSE;
    BOOLEAN AltDown;
    BOOLEAN ControlDown;
    WCHAR Packet = 0;
    USHORT Scan = Key->wScan;
    UCHAR Specific = 0;
    UCHAR Vk;
    LPARAM LParam;
    UINT Message;

    ASSERT(W32kIsUserLockedExclusive());

    if (Key->dwFlags & KEYEVENTF_UNICODE)
    {
        Vk = VK_PACKET;
        Packet = Key->wScan;
        Scan = 0;
    }
    else
    {
        if (Key->dwFlags & KEYEVENTF_SCANCODE)
            Vk = W32kVkFromScan(Scan, Extended);
        else
            Vk = W32kGenericKey((UCHAR)Key->wVk);
        if (Vk == 0)
            return;
        Specific = W32kSpecificKey(Vk, Scan, Extended);
        Previous = W32kIsAsyncKeyDown(Vk);
        W32kUpdateAsyncKeyState(Vk, Specific, !Up);
    }
    /* TODO: the WH_KEYBOARD_LL hook, hot keys and the secure attention sequence see the event first */
    /* TODO: the last input time for GetLastInputInfo */

    AltDown = W32kIsAsyncKeyDown(VK_MENU);
    ControlDown = W32kIsAsyncKeyDown(VK_CONTROL);
    Foreground = W32kGetForegroundInputQueue();
    if (Foreground == NULL)
        return;
    Target = (PW32K_WINDOW)Foreground->Focus;
    if (Target == NULL)
    {
        /* TODO: delivery when the foreground queue has neither a focus nor an active window; the key is dropped */
        Target = (PW32K_WINDOW)Foreground->Active;
        if (Target == NULL)
            return;
        System = TRUE;
    }
    ASSERT(W32kWindowInput(Target) == Foreground);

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
    W32kPostInputMessage(Target, Message, Vk, (LPARAM)(ULONG)LParam, Key->time ? Key->time : W32kGetTickCount(),
                         Key->dwExtraInfo, Packet);
}

BOOLEAN
W32kHasInputMessages(
    _In_ PW32K_QUEUE Queue)
{
    PW32K_INPUT_MESSAGE Entry;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());
    ASSERT(Queue->Input != NULL);

    for (Link = Queue->Input->Messages.Flink; Link != &Queue->Input->Messages; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, W32K_INPUT_MESSAGE, Link);
        if (Entry->Thread == Queue->Thread)
            return TRUE;
    }
    return FALSE;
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
        RemoveEntryList(Link);
        ExFreePoolWithTag(Entry, W32K_TAG_INPUT_MESSAGE);
    }
}

BOOLEAN
W32kTranslatePacket(
    _In_ const MSG *Message)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message->wParam == VK_PACKET);

    if (W32Thread == NULL)
        return FALSE;
    Queue = W32kThreadQueue(W32Thread);
    if (Queue == NULL)
        return FALSE;
    Window = W32kValidateWindow(Message->hwnd);
    if (Window != NULL && Window->Thread != W32Thread)
        return FALSE;
    return W32kPostMessage(Queue, Message->hwnd, (Message->message == WM_SYSKEYDOWN) ? WM_SYSCHAR : WM_CHAR,
                           Queue->PacketChar, Message->lParam);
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
    UINT Index;

    PAGED_CODE();

    if (Size != sizeof(INPUT) || Count == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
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
                W32kKeyEvent(&Input.ki);
                W32kLeaveUser();
                break;
            case INPUT_MOUSE:
                /* TODO: mouse input moves the pointer and posts the mouse messages */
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
