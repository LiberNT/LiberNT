/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for when a button is pushed and clicked by mouse messages, and for its invoked event
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

static WNDPROC OldParentProc;
static HWND TheButton;
static int Clicks, Invokes;

static void CALLBACK EventProc(HWINEVENTHOOK Hook, DWORD Event, HWND Wnd, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Event == EVENT_OBJECT_INVOKED && Wnd == TheButton && Object == OBJID_CLIENT && Child == 0)
        Invokes++;
}

static LRESULT CALLBACK ParentProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_COMMAND && HIWORD(wParam) == BN_CLICKED && (HWND)lParam == TheButton)
        Clicks++;
    return CallWindowProcA(OldParentProc, Wnd, Msg, wParam, lParam);
}

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageA(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Msg);
}

static void Click_(int Line, const char *Step, int DownX, int DownY, int UpX, int UpY, BOOL Move,
                   BOOL ExpectPushed, BOOL ExpectClick, BOOL ExpectInvoke)
{
    BOOL Pushed;

    Clicks = Invokes = 0;
    SendMessageA(TheButton, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DownX, DownY));
    Pushed = (SendMessageA(TheButton, BM_GETSTATE, 0, 0) & BST_PUSHED) != 0;
    ok_(__FILE__, Line)(Pushed == ExpectPushed, "%s: pushed %d after the button went down\n", Step, Pushed);
    ok_(__FILE__, Line)(GetCapture() == TheButton, "%s: the button did not take the capture\n", Step);
    if (Move)
        SendMessageA(TheButton, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(UpX, UpY));
    SendMessageA(TheButton, WM_LBUTTONUP, 0, MAKELPARAM(UpX, UpY));
    ok_(__FILE__, Line)(GetCapture() != TheButton, "%s: the button kept the capture\n", Step);
    ok_(__FILE__, Line)(!(SendMessageA(TheButton, BM_GETSTATE, 0, 0) & BST_PUSHED), "%s: the button stayed pushed\n", Step);
    ok_(__FILE__, Line)(Clicks == ExpectClick, "%s: %d BN_CLICKED\n", Step, Clicks);
    Pump();
    ok_(__FILE__, Line)(Invokes == ExpectInvoke, "%s: %d EVENT_OBJECT_INVOKED\n", Step, Invokes);
}
#define Click(Step, dx, dy, ux, uy, Move, Pushed, Clicked, Invoked) Click_(__LINE__, Step, dx, dy, ux, uy, Move, Pushed, Clicked, Invoked)

static void TestButton(DWORD Style, BOOL Version6)
{
    HWND Parent;

    winetest_push_context("style %lx", Style);
    Parent = CreateWindowExA(WS_EX_TOPMOST, "static", "parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 300, 200, NULL, NULL, NULL, NULL);
    TheButton = CreateWindowExA(0, "button", "button", WS_CHILD | WS_VISIBLE | Style, 20, 20, 100, 30, Parent, (HMENU)7, NULL, NULL);
    ok(TheButton != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    Pump();
    OldParentProc = (WNDPROC)SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)ParentProc);

    Click("down and up on the button", 10, 10, 10, 10, FALSE, TRUE, TRUE, Version6);
    Click("down on it, up elsewhere without a move", 10, 10, 500, 500, FALSE, TRUE, TRUE, Version6);
    Click("down on it, moved away, up", 10, 10, 500, 500, TRUE, TRUE, FALSE, FALSE);
    Click("down and up elsewhere", 500, 500, 500, 500, FALSE, FALSE, FALSE, FALSE);
    Click("down elsewhere, up on it without a move", 500, 500, 10, 10, FALSE, FALSE, FALSE, FALSE);
    Click("down elsewhere, moved onto it, up", 500, 500, 10, 10, TRUE, FALSE, TRUE, Version6);

    Clicks = Invokes = 0;
    SendMessageA(TheButton, BM_CLICK, 0, 0);
    Pump();
    ok(Clicks == 1, "BM_CLICK: %d BN_CLICKED\n", Clicks);
    ok(Invokes == (Version6 ? 1 : 0), "BM_CLICK: %d EVENT_OBJECT_INVOKED\n", Invokes);

    SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)OldParentProc);
    TheButton = NULL;
    DestroyWindow(Parent);
    Pump();
    winetest_pop_context();
}

static void TestAll(BOOL Version6)
{
    TestButton(BS_PUSHBUTTON, Version6);
    TestButton(BS_AUTOCHECKBOX, Version6);
    TestButton(BS_AUTORADIOBUTTON, Version6);
}

START_TEST(ButtonClickPoint)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    HWINEVENTHOOK Hook;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    Hook = SetWinEventHook(EVENT_OBJECT_INVOKED, EVENT_OBJECT_INVOKED, NULL, EventProc, GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed, error %lu\n", GetLastError());

    winetest_push_context("version 6");
    TestAll(TRUE);
    winetest_pop_context();

    GetModuleFileNameW(NULL, Path, MAX_PATH);
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    Context.lpSource = Path;
    ActCtx = CreateActCtxW(&Context);
    if (ActCtx == INVALID_HANDLE_VALUE || !ActivateActCtx(ActCtx, &Cookie))
    {
        skip("comctl32v5.manifest is not next to the test\n");
        UnhookWinEvent(Hook);
        return;
    }

    winetest_push_context("version 5");
    TestAll(FALSE);
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
    UnhookWinEvent(Hook);
}
