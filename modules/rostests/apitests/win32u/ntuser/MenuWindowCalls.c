/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only menu windows are treated as menu windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

#ifndef MN_SETHMENU
#define MN_SETHMENU 0x01E0
#endif

#define CLASSNAME L"MenuWindowCalls"

static const struct
{
    WORD fnid;
    PCWSTR Name;
} Types[] =
{
    { 0x0299, NULL },
    { FNID_SCROLLBAR, L"ScrollBar" },
    { FNID_ICONTITLE, NULL },
    { FNID_MENU, NULL },
    { FNID_DESKTOP, NULL },
    { FNID_DEFWINDOWPROC, NULL },
    { FNID_BUTTON, L"Button" },
    { FNID_COMBOBOX, L"ComboBox" },
    { FNID_COMBOLBOX, L"ComboLBox" },
    { FNID_DIALOG, L"#32770" },
    { FNID_EDIT, L"Edit" },
    { FNID_LISTBOX, L"ListBox" },
    { FNID_MDICLIENT, L"MDIClient" },
    { FNID_STATIC, L"Static" },
    { FNID_IME, L"IME" },
    { FNID_GHOST, L"Ghost" },
    { FNID_CALLWNDPROC, NULL },
};

static HWND
NewWindow(PCWSTR Class)
{
    HWND Window = CreateWindowExW(0, Class, L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "%ls: no window, error %lu\n", Class, GetLastError());
    return Window;
}

static BOOL
IsRealClass(HWND Window, PCWSTR Expected)
{
    WCHAR Name[64] = L"";

    RealGetWindowClassW(Window, Name, _countof(Name));
    return !_wcsicmp(Name, Expected);
}

START_TEST(MenuWindowCalls)
{
    static const int Extra[] = { 32, 16, 8, 0 };
    WNDCLASSW Class = { 0 };
    WCHAR Name[64];
    HWND Window;
    BOOL Ret;
    UINT i;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = Name;
    for (i = 0; i < _countof(Extra); i++)
    {
        Class.cbWndExtra = Extra[i];
        swprintf(Name, _countof(Name), CLASSNAME L"%d", Extra[i]);
        ok(RegisterClassW(&Class) != 0, "RegisterClass failed with error %lu\n", GetLastError());
    }

    for (i = 0; i < _countof(Types); i++)
    {
        Window = NewWindow(CLASSNAME L"32");
        SetLastError(0xdeadbeef);
        Ret = NtUserSetWindowFNID(Window, Types[i].fnid);
        ok(Ret == (Types[i].Name != NULL), "type %x: returned %d\n", Types[i].fnid, Ret);
        ok(GetLastError() == (Types[i].Name ? 0xdeadbeef : ERROR_INVALID_PARAMETER), "type %x: error %lu\n",
           Types[i].fnid, GetLastError());
        ok(IsRealClass(Window, Types[i].Name ? Types[i].Name : CLASSNAME L"32"), "type %x: wrong class\n", Types[i].fnid);
        DestroyWindow(Window);
    }

    GetClassInfoW(NULL, MAKEINTRESOURCEW(32768), &Class);
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME L"Super";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with error %lu\n", GetLastError());
    Window = NewWindow(MAKEINTRESOURCEW(32768));
    ok(IsRealClass(Window, L"#32768"), "a menu window has the wrong class\n");
    DestroyWindow(Window);
    Window = NewWindow(CLASSNAME L"Super");
    ok(IsRealClass(Window, L"#32768"), "a window of a class made from the menu class has the wrong class\n");
    DestroyWindow(Window);

    for (i = 0; i < _countof(Extra); i++)
    {
        swprintf(Name, _countof(Name), CLASSNAME L"%d", Extra[i]);
        Window = NewWindow(Name);
        ok(NtUserMessageCall(Window, MN_GETHMENU, 0, 0, 0, FNID_MENU, FALSE) == 0, "%d: got a menu\n", Extra[i]);
        ok(NtUserMessageCall(Window, WM_NCCREATE, 0, 0, 0, FNID_MENU, FALSE) == 0,
           "%d: the window was created again\n", Extra[i]);
        ok(IsRealClass(Window, Name), "%d: the window became a menu window\n", Extra[i]);
        ok(NtUserMessageCall(Window, MN_GETHMENU, 0, 0, 0, FNID_MENU, FALSE) == 0, "%d: got a menu\n", Extra[i]);
        DestroyWindow(Window);
    }

    Window = NewWindow(CLASSNAME L"32");
    SetWindowLongPtrW(Window, 0, 0x1234);
    NtUserSetWindowFNID(Window, FNID_MENU);
    ok(NtUserMessageCall(Window, MN_GETHMENU, 0, 0, 0, FNID_MENU, FALSE) == 0, "got a menu\n");
    ok(GetWindowLongPtrW(Window, 0) == 0x1234, "the extra bytes changed\n");
    DestroyWindow(Window);
}
