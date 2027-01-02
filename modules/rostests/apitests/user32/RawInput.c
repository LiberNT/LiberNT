/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the raw input devices, their registration and WM_INPUT
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"RawInputTest"
#define EXTRA_INFO 0x5a5a4321
#define USAGE_PAGE_GENERIC 0x01
#define USAGE_MOUSE 0x02
#define USAGE_JOYSTICK 0x04
#define USAGE_GAMEPAD 0x05
#define USAGE_KEYBOARD 0x06
#define KEYBOARD_INTERFACE L"{884b96c3-56ef-11d1-bc8c-00a0c91405dd}"
#define MOUSE_INTERFACE L"{378de44c-56ef-11d1-bc8c-00a0c91405dd}"

typedef struct _SEEN
{
    UINT Message;
    HWND Window;
    WPARAM WParam;
    LPARAM LParam;
    UINT Size;
    RAWINPUT Raw;
} SEEN;

static SEEN s_Seen[32];
static UINT s_SeenCount;
static HWND s_Window;

static void Collect(void)
{
    MSG Msg;
    SEEN *Seen;
    UINT Size;

    s_SeenCount = 0;
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        if ((Msg.message == WM_INPUT || Msg.message == WM_INPUT_DEVICE_CHANGE ||
             (Msg.message >= WM_KEYFIRST && Msg.message <= WM_KEYLAST) ||
             (Msg.message >= WM_MOUSEFIRST && Msg.message <= WM_MOUSELAST)) &&
            s_SeenCount < ARRAYSIZE(s_Seen))
        {
            Seen = &s_Seen[s_SeenCount++];
            ZeroMemory(Seen, sizeof(*Seen));
            Seen->Message = Msg.message;
            Seen->Window = Msg.hwnd;
            Seen->WParam = Msg.wParam;
            Seen->LParam = Msg.lParam;
            if (Msg.message == WM_INPUT)
            {
                Size = sizeof(Seen->Raw);
                Seen->Size = GetRawInputData((HRAWINPUT)Msg.lParam, RID_INPUT, &Seen->Raw, &Size, sizeof(RAWINPUTHEADER));
            }
        }
        DispatchMessageW(&Msg);
    }
}

static UINT CountSeen(UINT Message)
{
    UINT Count = 0;
    UINT i;

    for (i = 0; i < s_SeenCount; i++)
    {
        if (s_Seen[i].Message == Message)
            Count++;
    }
    return Count;
}

static const SEEN *FindSeen(UINT Message, UINT Index)
{
    UINT i;

    for (i = 0; i < s_SeenCount; i++)
    {
        if (s_Seen[i].Message == Message && Index-- == 0)
            return &s_Seen[i];
    }
    return NULL;
}

static UINT SendKey(WORD Vk, WORD Scan, DWORD Flags)
{
    INPUT Input = { 0 };

    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = Vk;
    Input.ki.wScan = Scan;
    Input.ki.dwFlags = Flags;
    Input.ki.dwExtraInfo = EXTRA_INFO;
    return SendInput(1, &Input, sizeof(Input));
}

static UINT SendMouse(DWORD Flags, LONG X, LONG Y, DWORD Data)
{
    INPUT Input = { 0 };

    Input.type = INPUT_MOUSE;
    Input.mi.dwFlags = Flags;
    Input.mi.dx = X;
    Input.mi.dy = Y;
    Input.mi.mouseData = Data;
    Input.mi.dwExtraInfo = EXTRA_INFO;
    return SendInput(1, &Input, sizeof(Input));
}

static BOOL Register(USHORT Usage, DWORD Flags, HWND Target)
{
    RAWINPUTDEVICE Device;

    Device.usUsagePage = USAGE_PAGE_GENERIC;
    Device.usUsage = Usage;
    Device.dwFlags = Flags;
    Device.hwndTarget = Target;
    return RegisterRawInputDevices(&Device, 1, sizeof(Device));
}

static BOOL EndsWith(const WCHAR *Name, const WCHAR *Suffix)
{
    size_t Length = wcslen(Name);
    size_t SuffixLength = wcslen(Suffix);

    return Length >= SuffixLength && _wcsicmp(Name + Length - SuffixLength, Suffix) == 0;
}

static void Test_DeviceList(void)
{
    RAWINPUTDEVICELIST Devices[32];
    RID_DEVICE_INFO Info;
    WCHAR Name[256];
    char NameA[256];
    UINT Keyboards = 0;
    UINT Mice = 0;
    UINT Count;
    UINT Size;
    UINT Ret;
    UINT i;

    SetLastError(0xdeadbeef);
    ok(GetRawInputDeviceList(NULL, NULL, 0) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(GetRawInputDeviceList(NULL, NULL, sizeof(Devices[0])) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_NOACCESS, "error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Count = 0;
    ok(GetRawInputDeviceList(NULL, &Count, sizeof(Devices[0]) + 1) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    Count = 0;
    ok(GetRawInputDeviceList(NULL, &Count, sizeof(Devices[0])) == 0, "expected 0\n");
    ok(Count >= 2 && Count <= ARRAYSIZE(Devices), "count %u\n", Count);

    SetLastError(0xdeadbeef);
    Size = 0;
    ok(GetRawInputDeviceList(Devices, &Size, sizeof(Devices[0])) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "error %lu\n", GetLastError());
    ok(Size == Count, "count %u, expected %u\n", Size, Count);

    Size = ARRAYSIZE(Devices);
    Ret = GetRawInputDeviceList(Devices, &Size, sizeof(Devices[0]));
    ok(Ret == Count, "returned %u, expected %u\n", Ret, Count);
    ok(Size == ARRAYSIZE(Devices), "count changed to %u\n", Size);
    if (Ret > ARRAYSIZE(Devices))
        return;
    Count = Ret;

    SetLastError(0xdeadbeef);
    Size = sizeof(Info);
    ok(GetRawInputDeviceInfoW(UlongToHandle(0xdeadbeef), RIDI_DEVICEINFO, &Info, &Size) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_INVALID_HANDLE, "error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Size = sizeof(Info);
    ok(GetRawInputDeviceInfoW(Devices[0].hDevice, 0xdeadbeef, &Info, &Size) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(GetRawInputDeviceInfoW(Devices[0].hDevice, RIDI_DEVICEINFO, &Info, NULL) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_NOACCESS, "error %lu\n", GetLastError());

    for (i = 0; i < Count; i++)
    {
        if (Devices[i].dwType == RIM_TYPEKEYBOARD)
            Keyboards++;
        else if (Devices[i].dwType == RIM_TYPEMOUSE)
            Mice++;

        Size = 0;
        ok(GetRawInputDeviceInfoW(Devices[i].hDevice, RIDI_DEVICENAME, NULL, &Size) == 0, "size query failed\n");
        ok(Size > 5 && Size < ARRAYSIZE(Name), "name size %u\n", Size);

        SetLastError(0xdeadbeef);
        Size = 5;
        ok(GetRawInputDeviceInfoW(Devices[i].hDevice, RIDI_DEVICENAME, Name, &Size) == (UINT)-1, "expected -1\n");
        ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "error %lu\n", GetLastError());
        ok(Size > 5 && Size < ARRAYSIZE(Name), "name size %u\n", Size);

        Size = ARRAYSIZE(Name);
        Name[0] = 0;
        Ret = GetRawInputDeviceInfoW(Devices[i].hDevice, RIDI_DEVICENAME, Name, &Size);
        ok(Ret == wcslen(Name) + 1, "returned %u for %ls\n", Ret, Name);
        ok(Size == ARRAYSIZE(Name), "size changed to %u\n", Size);
        ok(wcsncmp(Name, L"\\\\?\\", 4) == 0, "name %ls\n", Name);
        if (Devices[i].dwType == RIM_TYPEKEYBOARD)
            ok(EndsWith(Name, KEYBOARD_INTERFACE), "keyboard name %ls\n", Name);
        else if (Devices[i].dwType == RIM_TYPEMOUSE)
            ok(EndsWith(Name, MOUSE_INTERFACE), "mouse name %ls\n", Name);

        Size = ARRAYSIZE(NameA);
        Ret = GetRawInputDeviceInfoA(Devices[i].hDevice, RIDI_DEVICENAME, NameA, &Size);
        ok(Ret == strlen(NameA) + 1, "ANSI returned %u for %s\n", Ret, NameA);

        SetLastError(0xdeadbeef);
        ZeroMemory(&Info, sizeof(Info));
        Info.cbSize = sizeof(Info);
        Size = sizeof(Info) - 1;
        ok(GetRawInputDeviceInfoW(Devices[i].hDevice, RIDI_DEVICEINFO, &Info, &Size) == (UINT)-1, "expected -1\n");
        ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "error %lu\n", GetLastError());
        ok(Size == sizeof(Info), "info size %u\n", Size);

        Ret = GetRawInputDeviceInfoW(Devices[i].hDevice, RIDI_DEVICEINFO, &Info, &Size);
        ok(Ret == sizeof(Info), "returned %u\n", Ret);
        ok(Info.cbSize == sizeof(Info), "cbSize %lu\n", Info.cbSize);
        ok(Info.dwType == Devices[i].dwType, "info type %lu\n", Info.dwType);
        if (Info.dwType == RIM_TYPEKEYBOARD)
        {
            ok(Info.keyboard.dwNumberOfKeysTotal != 0, "no keys\n");
            ok(Info.keyboard.dwNumberOfFunctionKeys != 0, "no function keys\n");
        }
        else if (Info.dwType == RIM_TYPEMOUSE)
        {
            ok(Info.mouse.dwNumberOfButtons != 0, "no buttons\n");
        }

        SetLastError(0xdeadbeef);
        ZeroMemory(&Info, sizeof(Info));
        Size = sizeof(Info);
        Ret = GetRawInputDeviceInfoW(Devices[i].hDevice, RIDI_DEVICEINFO, &Info, &Size);
        ok(Ret == sizeof(Info), "zero cbSize returned %u\n", Ret);
        ok(GetLastError() == 0xdeadbeef, "zero cbSize error %lu\n", GetLastError());
        ok(Info.cbSize == sizeof(Info), "zero cbSize left %lu\n", Info.cbSize);
        ok(Info.dwType == Devices[i].dwType, "zero cbSize type %lu\n", Info.dwType);

        if (Devices[i].dwType != RIM_TYPEHID)
        {
            Size = 1;
            ok(GetRawInputDeviceInfoW(Devices[i].hDevice, RIDI_PREPARSEDDATA, NULL, &Size) == 0, "preparsed data query\n");
            ok(Size == 0, "preparsed size %u\n", Size);
        }
    }
    ok(Keyboards != 0, "no keyboard\n");
    ok(Mice != 0, "no mouse\n");
}

static void Test_Registration(void)
{
    RAWINPUTDEVICE Devices[2];
    UINT Count;

    ZeroMemory(Devices, sizeof(Devices));
    Devices[0].usUsagePage = USAGE_PAGE_GENERIC;
    Devices[0].usUsage = USAGE_GAMEPAD;
    Devices[1].usUsagePage = USAGE_PAGE_GENERIC;
    Devices[1].usUsage = USAGE_JOYSTICK;

    SetLastError(0xdeadbeef);
    ok(!RegisterRawInputDevices(NULL, 0, 0), "registered nothing\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!RegisterRawInputDevices(Devices, 2, 0), "registered with size 0\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!RegisterRawInputDevices(NULL, 1, sizeof(Devices[0])), "registered from NULL\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "NULL array error %lu\n", GetLastError());

    ok(RegisterRawInputDevices(Devices, 2, sizeof(Devices[0])), "register failed %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(GetRegisteredRawInputDevices(NULL, NULL, 0) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Count = 0;
    ok(GetRegisteredRawInputDevices(NULL, &Count, 0) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    Count = 0;
    ok(GetRegisteredRawInputDevices(NULL, &Count, sizeof(Devices[0])) == 0, "count query failed\n");
    ok(Count == 2, "count %u\n", Count);

    SetLastError(0xdeadbeef);
    Count = 1;
    ok(GetRegisteredRawInputDevices(Devices, &Count, sizeof(Devices[0])) == (UINT)-1, "expected -1\n");
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "error %lu\n", GetLastError());
    ok(Count == 2, "count %u\n", Count);

    ZeroMemory(Devices, sizeof(Devices));
    Count = 2;
    ok(GetRegisteredRawInputDevices(Devices, &Count, sizeof(Devices[0])) == 2, "list failed\n");
    ok(Devices[0].usUsagePage == USAGE_PAGE_GENERIC && Devices[0].usUsage == USAGE_JOYSTICK,
       "first %x:%x\n", Devices[0].usUsagePage, Devices[0].usUsage);
    ok(Devices[1].usUsagePage == USAGE_PAGE_GENERIC && Devices[1].usUsage == USAGE_GAMEPAD,
       "second %x:%x\n", Devices[1].usUsagePage, Devices[1].usUsage);
    ok(Devices[0].dwFlags == 0 && Devices[0].hwndTarget == NULL, "first flags %lx target %p\n", Devices[0].dwFlags,
       Devices[0].hwndTarget);

    SetLastError(0xdeadbeef);
    ok(!Register(USAGE_GAMEPAD, RIDEV_INPUTSINK, NULL), "input sink without a window\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!Register(USAGE_GAMEPAD, RIDEV_REMOVE, s_Window), "removed with a window\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!Register(USAGE_GAMEPAD, 0x80000000, NULL), "unknown flag\n");
    ok(GetLastError() == ERROR_INVALID_FLAGS, "unknown flag error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!Register(USAGE_GAMEPAD, 0, (HWND)UlongToHandle(0xdead0)), "bogus window\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "bogus window error %lu\n", GetLastError());

    ok(Register(USAGE_GAMEPAD, RIDEV_INPUTSINK, s_Window), "input sink failed %lu\n", GetLastError());
    ZeroMemory(Devices, sizeof(Devices));
    Count = 2;
    ok(GetRegisteredRawInputDevices(Devices, &Count, sizeof(Devices[0])) == 2, "list failed\n");
    ok(Devices[1].usUsage == USAGE_GAMEPAD && Devices[1].dwFlags == RIDEV_INPUTSINK && Devices[1].hwndTarget == s_Window,
       "updated entry %x flags %lx target %p\n", Devices[1].usUsage, Devices[1].dwFlags, Devices[1].hwndTarget);

    SetLastError(0xdeadbeef);
    ok(Register(USAGE_GAMEPAD, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
    ok(Register(USAGE_JOYSTICK, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
    ok(Register(USAGE_JOYSTICK, RIDEV_REMOVE, NULL), "second remove failed %lu\n", GetLastError());
    Count = 5;
    ok(GetRegisteredRawInputDevices(NULL, &Count, sizeof(Devices[0])) == 0, "count query failed\n");
    ok(Count == 0, "count %u after removal\n", Count);

    ok(DefRawInputProc(NULL, 0, sizeof(RAWINPUTHEADER)) == 0, "DefRawInputProc failed\n");
    ok(DefRawInputProc(NULL, 0, sizeof(RAWINPUTHEADER) - 1) == -1, "DefRawInputProc took a short header\n");
}

static void Test_DeviceNotify(void)
{
    RAWINPUTDEVICELIST Devices[32];
    const SEEN *Seen;
    UINT Count = ARRAYSIZE(Devices);
    UINT Total;
    UINT Arrivals;
    UINT i;
    UINT j;

    Total = GetRawInputDeviceList(Devices, &Count, sizeof(Devices[0]));
    ok(Total != (UINT)-1, "device list failed\n");
    if (Total == (UINT)-1)
        return;

    ok(Register(USAGE_KEYBOARD, RIDEV_DEVNOTIFY, NULL), "register failed %lu\n", GetLastError());
    Collect();
    ok(CountSeen(WM_INPUT_DEVICE_CHANGE) == 0, "%u notifications without a window\n", CountSeen(WM_INPUT_DEVICE_CHANGE));

    ok(Register(USAGE_KEYBOARD, RIDEV_DEVNOTIFY, s_Window), "register failed %lu\n", GetLastError());
    Collect();
    Arrivals = CountSeen(WM_INPUT_DEVICE_CHANGE);
    for (i = 0, Count = 0; i < Total; i++)
    {
        if (Devices[i].dwType == RIM_TYPEKEYBOARD)
            Count++;
    }
    ok(Arrivals == Count, "%u notifications for %u keyboards\n", Arrivals, Count);
    for (i = 0; (Seen = FindSeen(WM_INPUT_DEVICE_CHANGE, i)) != NULL; i++)
    {
        ok(Seen->WParam == GIDC_ARRIVAL, "notification %u wParam %Iu\n", i, Seen->WParam);
        for (j = 0; j < Total; j++)
        {
            if ((LPARAM)Devices[j].hDevice == Seen->LParam)
                break;
        }
        ok(j < Total && Devices[j].dwType == RIM_TYPEKEYBOARD, "notification %u device %Ix\n", i, (size_t)Seen->LParam);
    }

    ok(Register(USAGE_KEYBOARD, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
    Collect();
}

static void Test_Keyboard(void)
{
    const SEEN *Seen;
    RAWINPUT Raw;
    UINT Size;
    UINT Ret;

    Collect();
    ok(SendKey('A', 0, 0) == 1, "SendInput failed\n");
    ok(SendKey('A', 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 0, "%u WM_INPUT before registration\n", CountSeen(WM_INPUT));
    ok(CountSeen(WM_KEYDOWN) == 1 && CountSeen(WM_KEYUP) == 1, "legacy %u/%u\n", CountSeen(WM_KEYDOWN), CountSeen(WM_KEYUP));

    ok(Register(USAGE_KEYBOARD, 0, s_Window), "register failed %lu\n", GetLastError());
    ok(SendKey('A', 0, 0) == 1, "SendInput failed\n");
    ok(SendKey('A', 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    Collect();
    ok(s_SeenCount == 4, "%u messages\n", s_SeenCount);
    ok(s_Seen[0].Message == WM_INPUT, "first %x\n", s_Seen[0].Message);
    ok(s_Seen[1].Message == WM_KEYDOWN, "second %x\n", s_Seen[1].Message);
    ok(s_Seen[2].Message == WM_INPUT, "third %x\n", s_Seen[2].Message);
    ok(s_Seen[3].Message == WM_KEYUP, "fourth %x\n", s_Seen[3].Message);

    Seen = FindSeen(WM_INPUT, 0);
    ok(Seen != NULL, "no key down WM_INPUT\n");
    if (Seen != NULL)
    {
        ok(Seen->WParam == RIM_INPUT, "wParam %Iu\n", Seen->WParam);
        ok(Seen->Size == FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWKEYBOARD), "size %u\n", Seen->Size);
        ok(Seen->Raw.header.dwType == RIM_TYPEKEYBOARD, "type %lu\n", Seen->Raw.header.dwType);
        ok(Seen->Raw.header.dwSize == Seen->Size, "header size %lu\n", Seen->Raw.header.dwSize);
        ok(Seen->Raw.header.hDevice == NULL, "injected device %p\n", Seen->Raw.header.hDevice);
        ok(Seen->Raw.header.wParam == RIM_INPUT, "header wParam %Iu\n", Seen->Raw.header.wParam);
        ok(Seen->Raw.data.keyboard.MakeCode == 0, "make code %x\n", Seen->Raw.data.keyboard.MakeCode);
        ok(Seen->Raw.data.keyboard.Flags == RI_KEY_MAKE, "flags %x\n", Seen->Raw.data.keyboard.Flags);
        ok(Seen->Raw.data.keyboard.Reserved == 0, "reserved %x\n", Seen->Raw.data.keyboard.Reserved);
        ok(Seen->Raw.data.keyboard.VKey == 'A', "vkey %x\n", Seen->Raw.data.keyboard.VKey);
        ok(Seen->Raw.data.keyboard.Message == WM_KEYDOWN, "message %x\n", Seen->Raw.data.keyboard.Message);
        ok(Seen->Raw.data.keyboard.ExtraInformation == EXTRA_INFO, "extra %lx\n", Seen->Raw.data.keyboard.ExtraInformation);
    }
    Seen = FindSeen(WM_INPUT, 1);
    ok(Seen != NULL, "no key up WM_INPUT\n");
    if (Seen != NULL)
    {
        ok(Seen->Raw.data.keyboard.Flags == RI_KEY_BREAK, "flags %x\n", Seen->Raw.data.keyboard.Flags);
        ok(Seen->Raw.data.keyboard.Message == WM_KEYUP, "message %x\n", Seen->Raw.data.keyboard.Message);
        ok(Seen->Raw.data.keyboard.VKey == 'A', "vkey %x\n", Seen->Raw.data.keyboard.VKey);
    }

    ok(SendKey(VK_RIGHT, 0, KEYEVENTF_EXTENDEDKEY) == 1, "SendInput failed\n");
    ok(SendKey(VK_RIGHT, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    ok(SendKey(0, 0x1f, KEYEVENTF_SCANCODE) == 1, "SendInput failed\n");
    ok(SendKey(0, 0x1f, KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    ok(SendKey(VK_MENU, 0, 0) == 1, "SendInput failed\n");
    ok(SendKey(VK_MENU, 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    ok(SendKey('A', 0x30, 0) == 1, "SendInput failed\n");
    ok(SendKey('A', 0x30, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 8, "%u WM_INPUT\n", CountSeen(WM_INPUT));
    if ((Seen = FindSeen(WM_INPUT, 0)) != NULL)
    {
        ok(Seen->Raw.data.keyboard.MakeCode == 0, "right make code %x\n", Seen->Raw.data.keyboard.MakeCode);
        ok(Seen->Raw.data.keyboard.Flags == RI_KEY_E0, "right flags %x\n", Seen->Raw.data.keyboard.Flags);
        ok(Seen->Raw.data.keyboard.VKey == VK_RIGHT, "right vkey %x\n", Seen->Raw.data.keyboard.VKey);
    }
    if ((Seen = FindSeen(WM_INPUT, 1)) != NULL)
        ok(Seen->Raw.data.keyboard.Flags == (RI_KEY_E0 | RI_KEY_BREAK), "right up flags %x\n", Seen->Raw.data.keyboard.Flags);
    if ((Seen = FindSeen(WM_INPUT, 2)) != NULL)
    {
        ok(Seen->Raw.data.keyboard.MakeCode == 0x1f, "scan make code %x\n", Seen->Raw.data.keyboard.MakeCode);
        ok(Seen->Raw.data.keyboard.VKey == 'S', "scan vkey %x\n", Seen->Raw.data.keyboard.VKey);
        ok(Seen->Raw.data.keyboard.Message == WM_KEYDOWN, "scan message %x\n", Seen->Raw.data.keyboard.Message);
    }
    if ((Seen = FindSeen(WM_INPUT, 4)) != NULL)
    {
        ok(Seen->Raw.data.keyboard.VKey == VK_MENU, "alt vkey %x\n", Seen->Raw.data.keyboard.VKey);
        ok(Seen->Raw.data.keyboard.Message == WM_SYSKEYDOWN, "alt message %x\n", Seen->Raw.data.keyboard.Message);
    }
    if ((Seen = FindSeen(WM_INPUT, 5)) != NULL)
        ok(Seen->Raw.data.keyboard.Message == WM_KEYUP, "alt up message %x\n", Seen->Raw.data.keyboard.Message);
    if ((Seen = FindSeen(WM_INPUT, 6)) != NULL)
    {
        ok(Seen->Raw.data.keyboard.MakeCode == 0x30, "given scan make code %x\n", Seen->Raw.data.keyboard.MakeCode);
        ok(Seen->Raw.data.keyboard.VKey == 'A', "given scan vkey %x\n", Seen->Raw.data.keyboard.VKey);
    }

    ok(SendKey('A', 0, 0) == 1, "SendInput failed\n");
    ok(SendKey('A', 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    Collect();
    Seen = FindSeen(WM_INPUT, 0);
    ok(Seen != NULL, "no WM_INPUT\n");
    if (Seen != NULL)
    {
        SetLastError(0xdeadbeef);
        Size = 0;
        Ret = GetRawInputData((HRAWINPUT)Seen->LParam, RID_INPUT, NULL, &Size, sizeof(RAWINPUTHEADER));
        ok(Ret == (UINT)-1, "dispatched handle returned %u\n", Ret);
        ok(GetLastError() == ERROR_INVALID_HANDLE, "dispatched handle error %lu\n", GetLastError());
    }

    ok(SendKey('A', 0, 0) == 1, "SendInput failed\n");
    Size = 0;
    ok(GetRawInputBuffer(NULL, &Size, sizeof(RAWINPUTHEADER)) == 0, "buffer size query failed\n");
    ok(Size == FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWKEYBOARD), "buffer size %u\n", Size);
    SetLastError(0xdeadbeef);
    ok(GetRawInputBuffer(NULL, &Size, sizeof(RAWINPUTHEADER) - 1) == (UINT)-1, "short header accepted\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "short header error %lu\n", GetLastError());
    {
        MSG Msg;

        ok(PeekMessageW(&Msg, NULL, WM_INPUT, WM_INPUT, PM_REMOVE), "no WM_INPUT\n");
        Size = 0;
        Ret = GetRawInputData((HRAWINPUT)Msg.lParam, RID_INPUT, NULL, &Size, sizeof(RAWINPUTHEADER));
        ok(Ret == 0, "size query returned %u\n", Ret);
        ok(Size == FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWKEYBOARD), "size %u\n", Size);
        Size = 0;
        ok(GetRawInputData((HRAWINPUT)Msg.lParam, RID_HEADER, NULL, &Size, sizeof(RAWINPUTHEADER)) == 0, "header query\n");
        ok(Size == sizeof(RAWINPUTHEADER), "header size %u\n", Size);
        SetLastError(0xdeadbeef);
        Size = sizeof(RAWINPUTHEADER);
        ok(GetRawInputData((HRAWINPUT)Msg.lParam, RID_INPUT, &Raw, &Size, sizeof(RAWINPUTHEADER)) == (UINT)-1, "short buffer\n");
        ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "short buffer error %lu\n", GetLastError());
        SetLastError(0xdeadbeef);
        Size = sizeof(Raw);
        ok(GetRawInputData((HRAWINPUT)Msg.lParam, RID_INPUT, &Raw, &Size, sizeof(RAWINPUTHEADER) + 1) == (UINT)-1, "long header\n");
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "long header error %lu\n", GetLastError());
        SetLastError(0xdeadbeef);
        Size = sizeof(Raw);
        ok(GetRawInputData((HRAWINPUT)Msg.lParam, 0, &Raw, &Size, sizeof(RAWINPUTHEADER)) == (UINT)-1, "bad command\n");
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "bad command error %lu\n", GetLastError());
        Size = sizeof(Raw);
        ok(GetRawInputData((HRAWINPUT)Msg.lParam, RID_HEADER, &Raw, &Size, sizeof(RAWINPUTHEADER)) == sizeof(RAWINPUTHEADER),
           "header read\n");
        ok(Raw.header.dwType == RIM_TYPEKEYBOARD, "header type %lu\n", Raw.header.dwType);
        SetLastError(0xdeadbeef);
        Size = sizeof(Raw);
        ok(GetRawInputData(NULL, RID_INPUT, &Raw, &Size, sizeof(RAWINPUTHEADER)) == (UINT)-1, "NULL handle\n");
        ok(GetLastError() == ERROR_INVALID_HANDLE, "NULL handle error %lu\n", GetLastError());
        DispatchMessageW(&Msg);
        SetLastError(0xdeadbeef);
        Size = 0;
        Ret = GetRawInputData((HRAWINPUT)Msg.lParam, RID_HEADER, NULL, &Size, sizeof(RAWINPUTHEADER));
        ok(Ret == 0, "handle after DefWindowProc returned %u error %lu\n", Ret, GetLastError());
    }
    ok(SendKey('A', 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    Collect();

    ok(Register(USAGE_KEYBOARD, RIDEV_NOLEGACY, s_Window), "no-legacy register failed %lu\n", GetLastError());
    ok(SendKey('A', 0, 0) == 1, "SendInput failed\n");
    ok(SendKey('A', 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 2, "%u WM_INPUT without legacy messages\n", CountSeen(WM_INPUT));
    ok(CountSeen(WM_KEYDOWN) == 0 && CountSeen(WM_KEYUP) == 0, "legacy %u/%u\n", CountSeen(WM_KEYDOWN), CountSeen(WM_KEYUP));

    ok(Register(USAGE_KEYBOARD, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
    ok(SendKey('A', 0, 0) == 1, "SendInput failed\n");
    ok(SendKey('A', 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 0, "%u WM_INPUT after removal\n", CountSeen(WM_INPUT));
    ok(CountSeen(WM_KEYDOWN) == 1, "%u key downs after removal\n", CountSeen(WM_KEYDOWN));
}

static UINT s_HookRawPending;
static UINT s_HookCalls;

static LRESULT CALLBACK BlockingHook(int Code, WPARAM WParam, LPARAM LParam)
{
    s_HookCalls++;
    s_HookRawPending = HIWORD(GetQueueStatus(QS_RAWINPUT));
    return 1;
}

static void Test_HookOrder(void)
{
    const SEEN *Seen;
    HHOOK Hook;

    ok(Register(USAGE_KEYBOARD, 0, NULL), "register failed %lu\n", GetLastError());
    ok(Register(USAGE_MOUSE, 0, NULL), "register failed %lu\n", GetLastError());
    Collect();
    ok(SendKey('C', 0, 0) == 1, "SendInput failed\n");
    ok(SendKey('C', 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 3, "%u WM_INPUT without a target\n", CountSeen(WM_INPUT));
    Seen = FindSeen(WM_INPUT, 0);
    ok(Seen != NULL && Seen->Window == s_Window, "keyboard WM_INPUT went to %p\n", Seen ? Seen->Window : NULL);
    Seen = FindSeen(WM_INPUT, 2);
    ok(Seen != NULL && Seen->Window == s_Window, "mouse WM_INPUT went to %p\n", Seen ? Seen->Window : NULL);

    Hook = SetWindowsHookExW(WH_KEYBOARD_LL, BlockingHook, GetModuleHandleW(NULL), 0);
    ok(Hook != NULL, "keyboard hook failed %lu\n", GetLastError());
    s_HookCalls = 0;
    s_HookRawPending = 0xffff;
    ok(SendKey('C', 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(s_HookCalls == 0, "%u calls of the hook of the raw input receiver\n", s_HookCalls);
    ok(CountSeen(WM_INPUT) == 1, "%u WM_INPUT past the skipped hook\n", CountSeen(WM_INPUT));
    ok(CountSeen(WM_KEYDOWN) == 1, "%u key downs past the skipped hook\n", CountSeen(WM_KEYDOWN));
    s_HookCalls = 0;
    ok(SendKey('D', 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(s_HookCalls == 0 && CountSeen(WM_INPUT) == 1 && CountSeen(WM_KEYDOWN) == 1, "second key: calls %u input %u down %u\n",
       s_HookCalls, CountSeen(WM_INPUT), CountSeen(WM_KEYDOWN));
    UnhookWindowsHookEx(Hook);
    ok(Register(USAGE_KEYBOARD, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
    Hook = SetWindowsHookExW(WH_KEYBOARD_LL, BlockingHook, GetModuleHandleW(NULL), 0);
    s_HookCalls = 0;
    s_HookRawPending = 0xffff;
    ok(SendKey('E', 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(s_HookCalls == 1 && CountSeen(WM_INPUT) == 0 && CountSeen(WM_KEYDOWN) == 0, "unregistered key: calls %u input %u down %u\n",
       s_HookCalls, CountSeen(WM_INPUT), CountSeen(WM_KEYDOWN));
    ok(s_HookRawPending == 0, "raw input pending in the keyboard hook %x\n", s_HookRawPending);
    ok(Register(USAGE_KEYBOARD, 0, s_Window), "register failed %lu\n", GetLastError());
    s_HookCalls = 0;
    s_HookRawPending = 0xffff;
    ok(SendKey('F', 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(s_HookCalls == 0 && CountSeen(WM_INPUT) == 1 && CountSeen(WM_KEYDOWN) == 1, "target key: calls %u input %u down %u\n",
       s_HookCalls, CountSeen(WM_INPUT), CountSeen(WM_KEYDOWN));
    UnhookWindowsHookEx(Hook);
    SendKey('D', 0, KEYEVENTF_KEYUP);
    SendKey('E', 0, KEYEVENTF_KEYUP);
    SendKey('F', 0, KEYEVENTF_KEYUP);
    Collect();

    Hook = SetWindowsHookExW(WH_MOUSE_LL, BlockingHook, GetModuleHandleW(NULL), 0);
    ok(Hook != NULL, "mouse hook failed %lu\n", GetLastError());
    s_HookCalls = 0;
    s_HookRawPending = 0xffff;
    ok(SendMouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA) == 1, "SendInput failed\n");
    Collect();
    ok(s_HookCalls == 1, "%u mouse hook calls\n", s_HookCalls);
    ok(s_HookRawPending == QS_RAWINPUT, "raw input pending in the mouse hook %x\n", s_HookRawPending);
    ok(CountSeen(WM_INPUT) == 1, "%u WM_INPUT for a blocked wheel\n", CountSeen(WM_INPUT));
    ok(CountSeen(WM_MOUSEWHEEL) == 0, "%u wheels past the blocking hook\n", CountSeen(WM_MOUSEWHEEL));
    UnhookWindowsHookEx(Hook);

    ok(SendKey('C', 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    Collect();
    ok(Register(USAGE_KEYBOARD, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
    ok(Register(USAGE_MOUSE, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
}

static HANDLE s_HookReady;

static DWORD WINAPI HookThread(LPVOID Parameter)
{
    HHOOK Hook = SetWindowsHookExW(WH_KEYBOARD_LL, BlockingHook, GetModuleHandleW(NULL), 0);
    MSG Msg;

    SetEvent(s_HookReady);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    UnhookWindowsHookEx(Hook);
    return 0;
}

static void HookHost(int Type, BOOL Raw)
{
    HANDLE Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"RawInputTestHookReady");
    HANDLE Quit = OpenEventW(SYNCHRONIZE, FALSE, L"RawInputTestHookQuit");
    HHOOK Hook = SetWindowsHookExW(Type, BlockingHook, GetModuleHandleW(NULL), 0);
    MSG Msg;

    if (Raw)
        Register(USAGE_KEYBOARD, 0, NULL);

    SetEvent(Ready);
    while (MsgWaitForMultipleObjects(1, &Quit, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
    UnhookWindowsHookEx(Hook);
}

static BOOL StartHookHost(const WCHAR *Mode, PROCESS_INFORMATION *Process, HANDLE Ready)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Command[MAX_PATH + 64];
    WCHAR Exe[MAX_PATH];

    GetModuleFileNameW(NULL, Exe, ARRAYSIZE(Exe));
    wsprintfW(Command, L"\"%s\" RawInput %s", Exe, Mode);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, Process))
        return FALSE;
    return WaitForSingleObject(Ready, 10000) == WAIT_OBJECT_0;
}

static void StopHookHost(PROCESS_INFORMATION *Process, HANDLE Quit)
{
    SetEvent(Quit);
    WaitForSingleObject(Process->hProcess, 10000);
    CloseHandle(Process->hProcess);
    CloseHandle(Process->hThread);
    ResetEvent(Quit);
}

static void Test_HookScope(void)
{
    PROCESS_INFORMATION Process;
    HANDLE Ready;
    HANDLE Quit;
    HANDLE Thread;
    DWORD ThreadId;

    ok(Register(USAGE_KEYBOARD, 0, s_Window), "register failed %lu\n", GetLastError());
    s_HookReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, HookThread, NULL, 0, &ThreadId);
    ok(WaitForSingleObject(s_HookReady, 10000) == WAIT_OBJECT_0, "hook thread not ready\n");
    Collect();
    s_HookCalls = 0;
    ok(SendKey('G', 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(s_HookCalls == 0 && CountSeen(WM_INPUT) == 1 && CountSeen(WM_KEYDOWN) == 1, "other thread hook: calls %u input %u down %u\n",
       s_HookCalls, CountSeen(WM_INPUT), CountSeen(WM_KEYDOWN));
    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, 10000);
    CloseHandle(Thread);
    CloseHandle(s_HookReady);

    Ready = CreateEventW(NULL, FALSE, FALSE, L"RawInputTestHookReady");
    Quit = CreateEventW(NULL, TRUE, FALSE, L"RawInputTestHookQuit");
    ok(StartHookHost(L"hookhost", &Process, Ready), "child failed %lu\n", GetLastError());
    SetForegroundWindow(s_Window);
    Collect();
    ok(SendKey('H', 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 0 && CountSeen(WM_KEYDOWN) == 0, "child hook, registered: input %u down %u\n",
       CountSeen(WM_INPUT), CountSeen(WM_KEYDOWN));
    ok(Register(USAGE_KEYBOARD, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
    ok(SendKey('J', 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 0 && CountSeen(WM_KEYDOWN) == 0, "child hook, unregistered: input %u down %u\n",
       CountSeen(WM_INPUT), CountSeen(WM_KEYDOWN));
    StopHookHost(&Process, Quit);

    ok(StartHookHost(L"rawhookhost", &Process, Ready), "raw child failed %lu\n", GetLastError());
    SetForegroundWindow(s_Window);
    Collect();
    ok(SendKey('K', 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_KEYDOWN) == 0, "registered background child hook: down %u\n", CountSeen(WM_KEYDOWN));
    StopHookHost(&Process, Quit);

    ok(Register(USAGE_MOUSE, 0, s_Window), "register failed %lu\n", GetLastError());
    ok(StartHookHost(L"mousehookhost", &Process, Ready), "mouse child failed %lu\n", GetLastError());
    SetForegroundWindow(s_Window);
    Collect();
    ok(SendMouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 1 && CountSeen(WM_MOUSEWHEEL) == 0, "child mouse hook: input %u wheel %u\n", CountSeen(WM_INPUT),
       CountSeen(WM_MOUSEWHEEL));
    StopHookHost(&Process, Quit);
    ok(Register(USAGE_MOUSE, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
    CloseHandle(Ready);
    CloseHandle(Quit);
    SendKey('G', 0, KEYEVENTF_KEYUP);
    SendKey('H', 0, KEYEVENTF_KEYUP);
    SendKey('J', 0, KEYEVENTF_KEYUP);
    SendKey('K', 0, KEYEVENTF_KEYUP);
    Collect();
}

static void Test_BufferRead(void)
{
    union
    {
        RAWINPUT Raw;
        BYTE Bytes[512];
    } Buffer;
    PRAWINPUT Item;
    UINT Size;
    UINT Ret;

    ok(Register(USAGE_KEYBOARD, 0, s_Window), "register failed %lu\n", GetLastError());
    Collect();
    ok(SendKey('B', 0, 0) == 1, "SendInput failed\n");
    ok(SendKey('B', 0, KEYEVENTF_KEYUP) == 1, "SendInput failed\n");
    Size = sizeof(Buffer);
    Ret = GetRawInputBuffer(&Buffer.Raw, &Size, sizeof(RAWINPUTHEADER));
    ok(Ret == 2, "buffer read returned %u\n", Ret);
    ok(Size == sizeof(Buffer), "buffer size changed to %u\n", Size);
    if (Ret == 2)
    {
        Item = &Buffer.Raw;
        ok(Item->header.dwType == RIM_TYPEKEYBOARD, "first type %lu\n", Item->header.dwType);
        ok(Item->data.keyboard.VKey == 'B' && Item->data.keyboard.Flags == RI_KEY_MAKE, "first %x/%x\n",
           Item->data.keyboard.VKey, Item->data.keyboard.Flags);
        Item = (PRAWINPUT)((BYTE *)Item + ((Item->header.dwSize + 7) & ~7));
        ok((BYTE *)Item - Buffer.Bytes == (LONG_PTR)((FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWKEYBOARD) + 7) & ~7),
           "second at %Id\n", (BYTE *)Item - Buffer.Bytes);
        ok(Item->data.keyboard.VKey == 'B' && Item->data.keyboard.Flags == RI_KEY_BREAK, "second %x/%x\n",
           Item->data.keyboard.VKey, Item->data.keyboard.Flags);
    }
    Size = sizeof(Buffer);
    ok(GetRawInputBuffer(&Buffer.Raw, &Size, sizeof(RAWINPUTHEADER)) == 0, "second buffer read not empty\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 0, "%u WM_INPUT left after the buffer read\n", CountSeen(WM_INPUT));
    ok(CountSeen(WM_KEYDOWN) == 1, "%u key downs\n", CountSeen(WM_KEYDOWN));
    ok(Register(USAGE_KEYBOARD, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
}

static void Test_Mouse(void)
{
    const SEEN *Seen;
    POINT Before;
    POINT After;

    ok(Register(USAGE_MOUSE, 0, s_Window), "register failed %lu\n", GetLastError());
    SetCursorPos(100, 100);
    Collect();

    GetCursorPos(&Before);
    ok(SendMouse(MOUSEEVENTF_MOVE, 5, -3, 0) == 1, "SendInput failed\n");
    Collect();
    GetCursorPos(&After);
    Seen = FindSeen(WM_INPUT, 0);
    ok(Seen != NULL, "no move WM_INPUT\n");
    if (Seen != NULL)
    {
        ok(Seen->Size == FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWMOUSE), "move size %u\n", Seen->Size);
        ok(Seen->Raw.header.dwType == RIM_TYPEMOUSE, "move type %lu\n", Seen->Raw.header.dwType);
        ok(Seen->Raw.header.hDevice == NULL, "injected device %p\n", Seen->Raw.header.hDevice);
        ok(Seen->Raw.data.mouse.usFlags == MOUSE_MOVE_RELATIVE, "move flags %x\n", Seen->Raw.data.mouse.usFlags);
        ok(Seen->Raw.data.mouse.lLastX == 5 && Seen->Raw.data.mouse.lLastY == -3, "move %ld,%ld\n",
           Seen->Raw.data.mouse.lLastX, Seen->Raw.data.mouse.lLastY);
        ok(Seen->Raw.data.mouse.usButtonFlags == 0, "move buttons %x\n", Seen->Raw.data.mouse.usButtonFlags);
        ok(Seen->Raw.data.mouse.ulExtraInformation == EXTRA_INFO, "move extra %lx\n", Seen->Raw.data.mouse.ulExtraInformation);
        ok(Seen->Raw.data.mouse.ulRawButtons == 0, "move raw buttons %lx\n", Seen->Raw.data.mouse.ulRawButtons);
    }
    ok(CountSeen(WM_MOUSEMOVE) == 1, "%u moves\n", CountSeen(WM_MOUSEMOVE));
    ok(After.x != Before.x || After.y != Before.y, "pointer did not move\n");

    ok(SendMouse(MOUSEEVENTF_LEFTDOWN, 0, 0, 0) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_LEFTUP, 0, 0, 0) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_WHEEL, 0, 0, (DWORD)-WHEEL_DELTA) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_HWHEEL, 0, 0, WHEEL_DELTA) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_XDOWN, 0, 0, XBUTTON2) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_XUP, 0, 0, XBUTTON2) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_RIGHTDOWN | MOUSEEVENTF_RIGHTUP, 0, 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 7, "%u button WM_INPUT\n", CountSeen(WM_INPUT));
    if ((Seen = FindSeen(WM_INPUT, 0)) != NULL)
    {
        ok(Seen->Raw.data.mouse.usButtonFlags == RI_MOUSE_LEFT_BUTTON_DOWN, "left down %x\n", Seen->Raw.data.mouse.usButtonFlags);
        ok(Seen->Raw.data.mouse.lLastX == 0 && Seen->Raw.data.mouse.lLastY == 0, "left down move %ld,%ld\n",
           Seen->Raw.data.mouse.lLastX, Seen->Raw.data.mouse.lLastY);
    }
    if ((Seen = FindSeen(WM_INPUT, 1)) != NULL)
        ok(Seen->Raw.data.mouse.usButtonFlags == RI_MOUSE_LEFT_BUTTON_UP, "left up %x\n", Seen->Raw.data.mouse.usButtonFlags);
    if ((Seen = FindSeen(WM_INPUT, 2)) != NULL)
    {
        ok(Seen->Raw.data.mouse.usButtonFlags == RI_MOUSE_WHEEL, "wheel %x\n", Seen->Raw.data.mouse.usButtonFlags);
        ok((SHORT)Seen->Raw.data.mouse.usButtonData == -WHEEL_DELTA, "wheel data %d\n", (SHORT)Seen->Raw.data.mouse.usButtonData);
    }
    if ((Seen = FindSeen(WM_INPUT, 3)) != NULL)
    {
        ok(Seen->Raw.data.mouse.usButtonFlags == RI_MOUSE_HWHEEL, "hwheel %x\n", Seen->Raw.data.mouse.usButtonFlags);
        ok(Seen->Raw.data.mouse.usButtonData == WHEEL_DELTA, "hwheel data %u\n", Seen->Raw.data.mouse.usButtonData);
    }
    if ((Seen = FindSeen(WM_INPUT, 4)) != NULL)
    {
        ok(Seen->Raw.data.mouse.usButtonFlags == RI_MOUSE_BUTTON_5_DOWN, "x2 down %x\n", Seen->Raw.data.mouse.usButtonFlags);
        ok(Seen->Raw.data.mouse.usButtonData == 0, "x2 data %u\n", Seen->Raw.data.mouse.usButtonData);
    }
    if ((Seen = FindSeen(WM_INPUT, 5)) != NULL)
        ok(Seen->Raw.data.mouse.usButtonFlags == RI_MOUSE_BUTTON_5_UP, "x2 up %x\n", Seen->Raw.data.mouse.usButtonFlags);
    if ((Seen = FindSeen(WM_INPUT, 6)) != NULL)
        ok(Seen->Raw.data.mouse.usButtonFlags == (RI_MOUSE_RIGHT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_UP), "right %x\n",
           Seen->Raw.data.mouse.usButtonFlags);

    ok(SendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, 32768, 16384, 0) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK, 16384, 32768, 0) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 2, "%u absolute WM_INPUT\n", CountSeen(WM_INPUT));
    if ((Seen = FindSeen(WM_INPUT, 0)) != NULL)
    {
        ok(Seen->Raw.data.mouse.usFlags == MOUSE_MOVE_ABSOLUTE, "absolute flags %x\n", Seen->Raw.data.mouse.usFlags);
        ok(Seen->Raw.data.mouse.lLastX == 32768 && Seen->Raw.data.mouse.lLastY == 16384, "absolute %ld,%ld\n",
           Seen->Raw.data.mouse.lLastX, Seen->Raw.data.mouse.lLastY);
    }
    if ((Seen = FindSeen(WM_INPUT, 1)) != NULL)
    {
        ok(Seen->Raw.data.mouse.usFlags == (MOUSE_MOVE_ABSOLUTE | MOUSE_VIRTUAL_DESKTOP), "virtual flags %x\n",
           Seen->Raw.data.mouse.usFlags);
        ok(Seen->Raw.data.mouse.lLastX == 16384 && Seen->Raw.data.mouse.lLastY == 32768, "virtual %ld,%ld\n",
           Seen->Raw.data.mouse.lLastX, Seen->Raw.data.mouse.lLastY);
    }

    ok(Register(USAGE_MOUSE, RIDEV_NOLEGACY, s_Window), "no-legacy register failed %lu\n", GetLastError());
    ok(SendMouse(MOUSEEVENTF_MOVE, 2, 2, 0) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_LEFTDOWN, 0, 0, 0) == 1, "SendInput failed\n");
    ok(SendMouse(MOUSEEVENTF_LEFTUP, 0, 0, 0) == 1, "SendInput failed\n");
    Collect();
    ok(CountSeen(WM_INPUT) == 3, "%u no-legacy WM_INPUT\n", CountSeen(WM_INPUT));
    ok(CountSeen(WM_MOUSEMOVE) == 0 && CountSeen(WM_LBUTTONDOWN) == 0 && CountSeen(WM_LBUTTONUP) == 0,
       "legacy mouse messages %u/%u/%u\n", CountSeen(WM_MOUSEMOVE), CountSeen(WM_LBUTTONDOWN), CountSeen(WM_LBUTTONUP));
    ok(Register(USAGE_MOUSE, RIDEV_REMOVE, NULL), "remove failed %lu\n", GetLastError());
}

START_TEST(RawInput)
{
    WNDCLASSW Class = { 0 };
    char **Argv;

    if (winetest_get_mainargs(&Argv) >= 3)
    {
        if (!strcmp(Argv[2], "hookhost"))
            HookHost(WH_KEYBOARD_LL, FALSE);
        else if (!strcmp(Argv[2], "rawhookhost"))
            HookHost(WH_KEYBOARD_LL, TRUE);
        else if (!strcmp(Argv[2], "mousehookhost"))
            HookHost(WH_MOUSE_LL, FALSE);
        return;
    }

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    RegisterClassW(&Class);
    s_Window = CreateWindowW(CLASSNAME, L"raw input", WS_POPUP | WS_VISIBLE, 0, 0, 400, 300, NULL, NULL, Class.hInstance, NULL);
    ok(s_Window != NULL, "CreateWindow failed with %lu\n", GetLastError());
    SetForegroundWindow(s_Window);
    SetFocus(s_Window);
    Collect();

    Test_DeviceList();
    Test_Registration();
    Test_DeviceNotify();
    Test_Keyboard();
    Test_BufferRead();
    Test_HookOrder();
    Test_HookScope();
    Test_Mouse();

    DestroyWindow(s_Window);
    UnregisterClassW(CLASSNAME, Class.hInstance);
}
