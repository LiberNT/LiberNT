/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the status window notifications the default IME window sends when the focus moves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

static HWND s_First, s_Second, s_Popup, s_ChildA, s_ChildB;
static HWND s_Control, s_ImeWindow;
static WNDPROC s_ControlProc, s_ImeProc;
static BOOL s_Swallow;
static char s_Log[512];

static void LogMessage(HWND Window, UINT Message, WPARAM WParam)
{
    const char *Event = NULL;

    switch (Message)
    {
        case WM_SETFOCUS: Event = "focus"; break;
        case WM_KILLFOCUS: Event = "blur"; break;
        case WM_IME_SETCONTEXT: Event = WParam ? "+" : "-"; break;
        case WM_IME_NOTIFY:
            if (WParam == IMN_OPENSTATUSWINDOW)
                Event = "open";
            else if (WParam == IMN_CLOSESTATUSWINDOW)
                Event = "close";
            break;
    }
    if (Event)
    {
        size_t Length = strlen(s_Log);

        StringCchPrintfA(s_Log + Length, _countof(s_Log) - Length, "%s%s:%s", Length ? " " : "",
                         Window == s_First ? "first" : Window == s_Second ? "second" : Window == s_Popup ? "popup" :
                         Window == s_ChildA ? "a" : Window == s_ChildB ? "b" : Window == s_Control ? "control" :
                         Window == s_ImeWindow ? "ime" : "?", Event);
    }
}

static LRESULT CALLBACK LogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    LogMessage(Window, Message, WParam);
    if (s_Swallow && Message == WM_IME_SETCONTEXT)
        return 0;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static LRESULT CALLBACK ControlProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    LogMessage(Window, Message, WParam);
    return CallWindowProcW(s_ControlProc, Window, Message, WParam, LParam);
}

static LRESULT CALLBACK ImeProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    LogMessage(Window, Message, WParam);
    return CallWindowProcW(s_ImeProc, Window, Message, WParam, LParam);
}

static void CheckLog(int Line, const char *Expected)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ok_(__FILE__, Line)(!strcmp(s_Log, Expected), "got '%s', expected '%s'\n", s_Log, Expected);
    s_Log[0] = 0;
}

#define CHECK(Call, Expected) do { Call; CheckLog(__LINE__, Expected); } while (0)

static HWND CreateLogWindow(DWORD Style, HWND Parent)
{
    HWND Window = CreateWindowW(L"StatusWindowNotify", NULL, Style, 0, 0, 100, 100, Parent, NULL, NULL, NULL);

    ok(Window != NULL, "CreateWindow failed, error %lu\n", GetLastError());
    return Window;
}

/* the controls pass the context message on to the IME window */
static void TestControls(void)
{
    static const PCWSTR Classes[] = { L"EDIT", L"BUTTON", L"LISTBOX", L"SCROLLBAR", L"STATIC" };
    UINT Index;

    s_ImeWindow = ImmGetDefaultIMEWnd(s_First);
    s_ImeProc = (WNDPROC)SetWindowLongPtrW(s_ImeWindow, GWLP_WNDPROC, (LONG_PTR)ImeProc);
    for (Index = 0; Index < _countof(Classes); Index++)
    {
        winetest_push_context("%ls", Classes[Index]);
        SetFocus(NULL);
        s_Control = CreateWindowW(Classes[Index], NULL, WS_CHILD | WS_VISIBLE, 0, 0, 50, 20, s_First, NULL, NULL, NULL);
        ok(s_Control != NULL, "CreateWindow failed, error %lu\n", GetLastError());
        s_ControlProc = (WNDPROC)SetWindowLongPtrW(s_Control, GWLP_WNDPROC, (LONG_PTR)ControlProc);
        s_Log[0] = 0;
        CHECK(SetFocus(s_Control), "control:+ ime:+ control:open ime:open control:focus");
        CHECK(SetFocus(NULL), "control:blur control:- ime:- control:close ime:close");
        CHECK(SetFocus(s_Control), "control:+ ime:+ control:open ime:open control:focus");
        CHECK(DestroyWindow(s_Control), "control:blur control:- ime:- first:+ ime:+ first:focus");
        winetest_pop_context();
    }
    SetWindowLongPtrW(s_ImeWindow, GWLP_WNDPROC, (LONG_PTR)s_ImeProc);
    s_ImeWindow = s_Control = NULL;
    SetFocus(NULL);
    s_Log[0] = 0;
}

START_TEST(StatusWindowNotify)
{
    BOOL (WINAPI *SetActiveContext)(HWND, HIMC, BOOL) = (void *)GetProcAddress(GetModuleHandleW(L"imm32.dll"), "ImmSetActiveContext");
    WNDCLASSW Class = { 0 };
    HIMC Context;

    Class.lpfnWndProc = LogProc;
    Class.lpszClassName = L"StatusWindowNotify";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed, error %lu\n", GetLastError());
    s_First = CreateLogWindow(WS_OVERLAPPEDWINDOW, NULL);
    s_Second = CreateLogWindow(WS_OVERLAPPEDWINDOW, NULL);
    s_Popup = CreateLogWindow(WS_POPUP, s_First);
    s_ChildA = CreateLogWindow(WS_CHILD | WS_VISIBLE, s_First);
    s_ChildB = CreateLogWindow(WS_CHILD | WS_VISIBLE, s_First);
    Context = ImmGetContext(s_First);
    ok(SetActiveContext != NULL, "ImmSetActiveContext is missing\n");
    if (!SetActiveContext || !ImmGetDefaultIMEWnd(s_First))
    {
        skip("no default IME window\n");
        return;
    }

    CHECK(ShowWindow(s_First, SW_SHOW), "first:+ first:open first:focus");

    /* inside one top-level window the status window stays open */
    CHECK(SetFocus(s_ChildA), "first:blur first:- a:+ a:focus");
    CHECK(SetFocus(s_ChildB), "a:blur a:- b:+ b:focus");

    /* another top-level window closes it for the last focus and opens it again */
    CHECK(ShowWindow(s_Second, SW_SHOW), "b:blur b:- second:+ b:close second:open second:focus");
    CHECK(SetActiveWindow(s_First), "second:blur second:- first:+ second:close first:open first:focus");
    CHECK(ShowWindow(s_Popup, SW_SHOW), "first:blur first:- popup:+ first:close popup:open popup:focus");
    CHECK(ShowWindow(s_Popup, SW_HIDE), "popup:blur popup:- first:+ popup:close first:open first:focus");

    CHECK(SetFocus(NULL), "first:blur first:- first:close");
    CHECK(SetFocus(s_ChildA), "a:+ a:open a:focus");

    /* a context message without a change of the focus changes nothing */
    CHECK(SetActiveContext(s_ChildA, Context, FALSE), "a:-");
    CHECK(SetActiveContext(s_ChildA, Context, TRUE), "a:+");
    CHECK(SetFocus(NULL), "a:blur a:- a:close");
    CHECK(SetActiveContext(s_ChildA, Context, TRUE), "a:+");
    CHECK(SetActiveContext(s_ChildA, Context, FALSE), "a:-");

    /* the IME window acts on the message only when the window passes it on */
    s_Swallow = TRUE;
    CHECK(SetFocus(s_ChildA), "a:+ a:focus");
    s_Swallow = FALSE;
    CHECK(SetFocus(s_ChildB), "a:blur a:- b:+ b:open b:focus");
    s_Swallow = TRUE;
    CHECK(SetFocus(NULL), "b:blur b:-");
    s_Swallow = FALSE;
    CHECK(SetFocus(s_ChildB), "b:+ b:focus");

    /* a window without an input context is notified too */
    ImmReleaseContext(s_First, Context);
    Context = ImmAssociateContext(s_ChildA, NULL);
    CHECK(SetFocus(NULL), "b:blur b:- b:close");
    CHECK(SetFocus(s_ChildA), "a:+ a:open a:focus");
    CHECK(SetFocus(NULL), "a:blur a:- a:close");
    ImmAssociateContext(s_ChildA, Context);

    TestControls();

    CHECK(SetFocus(s_ChildB), "b:+ b:open b:focus");
    CHECK(DestroyWindow(s_ChildB), "b:blur b:- first:+ first:focus");
    CHECK(SetFocus(s_ChildA), "first:blur first:- a:+ a:focus");
    CHECK(DestroyWindow(s_Second), "");
    CHECK(DestroyWindow(s_First), "a:blur a:- a:close");
    UnregisterClassW(L"StatusWindowNotify", NULL);
}
