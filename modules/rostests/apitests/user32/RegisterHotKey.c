/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for RegisterHotKey
 * PROGRAMMERS:     Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"

#define msg_hotkey(msg, id, mod, vk) do                                                             \
    {                                                                                               \
        ok((msg)->message == WM_HOTKEY, "Unexpected message %u\n", (msg)->message);                 \
        ok((msg)->hwnd == NULL, "hwnd = %p\n", (msg)->hwnd);                                        \
        ok((msg)->wParam == (id), "wParam = 0x%Ix\n", (msg)->wParam);                               \
        ok((msg)->lParam == MAKELONG(mod, vk),                                                      \
           "wParam = 0x%Ix, expected 0x%lx\n", (size_t)((msg)->lParam), MAKELONG(mod, vk));                   \
    } while (0)
#define expect_hotkey(id, mod, vk) do                                                               \
    {                                                                                               \
        MSG msg;                                                                                    \
        int hotkey_count = 0;                                                                       \
        while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))                                               \
        {                                                                                           \
            msg_hotkey(&msg, id, mod, vk);                                                          \
            if (msg.message == WM_HOTKEY) hotkey_count++;                                           \
            DispatchMessageW(&msg);                                                                 \
        }                                                                                           \
        ok(hotkey_count == 1, "Received %d WM_HOTKEY messages, expected 1\n", hotkey_count);        \
    } while (0)
#define msg_no_hotkey(msg) do                                                                       \
    {                                                                                               \
        if ((msg)->message == WM_HOTKEY)                                                            \
            ok((msg)->message != WM_HOTKEY,                                                         \
               "Got WM_HOTKEY with hwnd=%p, wParam=0x%Ix, lParam=0x%Ix\n",                          \
               (msg)->hwnd, (msg)->wParam, (size_t)((msg)->lParam));                                          \
        else                                                                                        \
            ok(0,                                                                                   \
               "Unexpected message %u posted to thread with hwnd=%p, wParam=0x%Ix, lParam=0x%Ix\n", \
               (msg)->message, (msg)->hwnd, (msg)->wParam, (size_t)((msg)->lParam));                          \
    } while (0)
#define expect_no_hotkey() do                                                                       \
    {                                                                                               \
        MSG msg;                                                                                    \
        while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))                                               \
        {                                                                                           \
            msg_no_hotkey(&msg);                                                                    \
            DispatchMessageW(&msg);                                                                 \
        }                                                                                           \
    } while (0)

START_TEST(RegisterHotKey)
{
    BOOL Registered;
    DWORD Error;

    SetCursorPos(0, 0);

    RegisterHotKey(NULL, 1, MOD_CONTROL, 0);
    RegisterHotKey(NULL, 2, MOD_CONTROL, 'U');
    RegisterHotKey(NULL, 3, MOD_CONTROL | MOD_ALT, 0);
    RegisterHotKey(NULL, 4, MOD_CONTROL | MOD_ALT, 'U');

    expect_no_hotkey();

    trace("Ctrl only\n");
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_hotkey(1, 0, VK_CONTROL);

    trace("Ctrl+U\n");
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event('U', 0, 0, 0);
        expect_hotkey(2, MOD_CONTROL, 'U');
    keybd_event('U', 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Ctrl+U (with Ctrl up first)\n");
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event('U', 0, 0, 0);
        expect_hotkey(2, MOD_CONTROL, 'U');
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event('U', 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Ctrl+U (with U down first and Ctrl up first)\n");
    keybd_event('U', 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_hotkey(1, 0, VK_CONTROL);
    keybd_event('U', 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Ctrl+U (with U down first and U up first)\n");
    keybd_event('U', 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event('U', 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Ctrl+Alt\n");
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        expect_hotkey(3, MOD_CONTROL, VK_MENU);
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Ctrl+Alt (with Ctrl up first)\n");
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_hotkey(3, MOD_ALT, VK_CONTROL);
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Alt+Ctrl\n");
    keybd_event(VK_MENU, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_hotkey(3, MOD_ALT, VK_CONTROL);
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Alt+Ctrl (with Alt up first)\n");
    keybd_event(VK_MENU, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        expect_hotkey(3, MOD_CONTROL, VK_MENU);
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Alt+U\n");
    keybd_event(VK_MENU, 0, 0, 0);
        expect_no_hotkey();
    keybd_event('U', 0, 0, 0);
        expect_no_hotkey();
    keybd_event('U', 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Ctrl+Alt+U\n");
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, 0, 0);
        expect_no_hotkey();
    keybd_event('U', 0, 0, 0);
        expect_hotkey(4, MOD_CONTROL | MOD_ALT, 'U');
    keybd_event('U', 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Alt+Ctrl+U\n");
    keybd_event(VK_MENU, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event('U', 0, 0, 0);
        expect_hotkey(4, MOD_CONTROL | MOD_ALT, 'U');
    keybd_event('U', 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Ctrl+U+Alt\n");
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event('U', 0, 0, 0);
        expect_hotkey(2, MOD_CONTROL, 'U');
    keybd_event(VK_MENU, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        expect_hotkey(3, MOD_CONTROL, VK_MENU);
    keybd_event('U', 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    trace("Alt+U+Ctrl\n");
    keybd_event(VK_MENU, 0, 0, 0);
        expect_no_hotkey();
    keybd_event('U', 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, 0, 0);
        expect_no_hotkey();
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
        expect_hotkey(3, MOD_ALT, VK_CONTROL);
    keybd_event('U', 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        expect_no_hotkey();

    /* The remaining combinations are an exercise left to the reader */

    UnregisterHotKey(NULL, 4);
    UnregisterHotKey(NULL, 3);
    UnregisterHotKey(NULL, 2);
    UnregisterHotKey(NULL, 1);

    SetLastError(0xdeadbeef);
    Registered = RegisterHotKey(NULL, 5, MOD_WIN, VK_SPACE);
    Error = GetLastError();
    ok(!Registered, "RegisterHotKey(MOD_WIN, VK_SPACE) should fail\n");
    ok(Error == ERROR_HOTKEY_ALREADY_REGISTERED, "Win+Space registration got error %lu\n", Error);
    if (Registered)
        UnregisterHotKey(NULL, 5);

    SetLastError(0xdeadbeef);
    Registered = RegisterHotKey(NULL, 6, MOD_WIN | MOD_SHIFT, VK_SPACE);
    Error = GetLastError();
    ok(!Registered, "RegisterHotKey(MOD_WIN | MOD_SHIFT, VK_SPACE) should fail\n");
    ok(Error == ERROR_HOTKEY_ALREADY_REGISTERED, "Win+Shift+Space registration got error %lu\n", Error);
    if (Registered)
        UnregisterHotKey(NULL, 6);

    expect_no_hotkey();
}

static void
CheckHotKeyMessages(const char *Stage, INT Id, UINT Modifiers, UINT Key, UINT Expected)
{
    MSG Message;
    UINT Count = 0;

    while (PeekMessageW(&Message, NULL, WM_HOTKEY, WM_HOTKEY, PM_REMOVE))
    {
        ok(Message.hwnd == NULL, "%s: unexpected window %p\n", Stage, Message.hwnd);
        ok(Message.wParam == (WPARAM)Id, "%s: hotkey id %#Ix, expected %u\n",
           Stage, (size_t)Message.wParam, Id);
        ok(Message.lParam == MAKELONG(Modifiers, Key), "%s: hotkey lParam %#Ix, expected %#lx\n",
           Stage, (size_t)Message.lParam, MAKELONG(Modifiers, Key));
        Count++;
    }

    ok(Count == Expected, "%s: received %u hotkey messages, expected %u\n", Stage, Count, Expected);
}

START_TEST(RegisterHotKeyNoRepeat)
{
    const UINT Modifiers = MOD_CONTROL | MOD_SHIFT;
    BOOL Registered, Duplicate;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Registered = RegisterHotKey(NULL, 1, Modifiers | 0x80000000, VK_F8);
    Error = GetLastError();
    ok(!Registered && Error == ERROR_INVALID_FLAGS, "unknown flag: result %d error %lu\n",
       Registered, Error);
    if (Registered)
        UnregisterHotKey(NULL, 1);

    Registered = RegisterHotKey(NULL, 1, Modifiers, VK_F8);
    ok(Registered, "ordinary registration failed: %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Duplicate = RegisterHotKey(NULL, 2, Modifiers | MOD_NOREPEAT, VK_F8);
    Error = GetLastError();
    ok(!Duplicate && Error == ERROR_HOTKEY_ALREADY_REGISTERED,
       "flagged duplicate: result %d error %lu\n", Duplicate, Error);
    if (Duplicate)
        UnregisterHotKey(NULL, 2);

    keybd_event(VK_CONTROL, 0, 0, 0);
    keybd_event(VK_SHIFT, 0, 0, 0);
    keybd_event(VK_F8, 0, 0, 0);
    CheckHotKeyMessages("ordinary first down", 1, Modifiers, VK_F8, 1);
    keybd_event(VK_F8, 0, 0, 0);
    CheckHotKeyMessages("ordinary repeated down", 1, Modifiers, VK_F8, 1);
    keybd_event(VK_F8, 0, KEYEVENTF_KEYUP, 0);
    CheckHotKeyMessages("ordinary keyup", 1, Modifiers, VK_F8, 0);
    if (Registered)
        ok(UnregisterHotKey(NULL, 1), "ordinary unregistration failed: %lu\n", GetLastError());

    Registered = RegisterHotKey(NULL, 3, Modifiers | MOD_NOREPEAT, VK_F8);
    ok(Registered, "no-repeat registration failed: %lu\n", GetLastError());

    if (Registered)
    {
        SetLastError(0xdeadbeef);
        Duplicate = RegisterHotKey(NULL, 4, Modifiers, VK_F8);
        Error = GetLastError();
        ok(!Duplicate && Error == ERROR_HOTKEY_ALREADY_REGISTERED,
           "ordinary duplicate: result %d error %lu\n", Duplicate, Error);
        if (Duplicate)
            UnregisterHotKey(NULL, 4);
    }

    keybd_event(VK_F8, 0, 0, 0);
    CheckHotKeyMessages("no-repeat first down", 3, Modifiers, VK_F8, 1);
    keybd_event(VK_F8, 0, 0, 0);
    CheckHotKeyMessages("no-repeat repeated down", 3, Modifiers, VK_F8, 0);
    keybd_event(VK_F8, 0, KEYEVENTF_KEYUP, 0);
    CheckHotKeyMessages("no-repeat keyup", 3, Modifiers, VK_F8, 0);
    keybd_event(VK_F8, 0, 0, 0);
    CheckHotKeyMessages("no-repeat down after keyup", 3, Modifiers, VK_F8, 1);
    keybd_event(VK_F8, 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_SHIFT, 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
    CheckHotKeyMessages("no-repeat release", 3, Modifiers, VK_F8, 0);
    if (Registered)
        ok(UnregisterHotKey(NULL, 3), "no-repeat unregistration failed: %lu\n", GetLastError());
}
