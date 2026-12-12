/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Caption tracking, reentrant hit tests and cancellation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <apitest.h>
#include <windows.h>
#include "../../../../dll/win32/uxtheme/captioninput.h"

static VOID CaptionPublication(void)
{
    static const WCHAR Prop[] = L"LiberNT.CaptionPublicationTest";
    ULONG Cached = 0;
    HWND Window;
    THEME_CAPTION_INPUT Input;

    Input = ThemeCaptionInput(HTCLOSE, HTCLOSE, TRUE);
    ok_eq_int(Input.Down, HTCLOSE);
    ok_eq_int(Input.Hot, HTNOWHERE);
    Input = ThemeCaptionInput(HTMINBUTTON, HTCLOSE, TRUE);
    ok_eq_int(Input.Down, HTNOWHERE);
    ok_eq_int(Input.Hot, HTNOWHERE);
    Input = ThemeCaptionInput(HTCLOSE, HTCLOSE, FALSE);
    ok_eq_int(Input.Down, HTNOWHERE);
    Input = ThemeCaptionInput(HTMINBUTTON, HTNOWHERE, FALSE);
    ok_eq_int(Input.Hot, HTMINBUTTON);
    ok_eq_int(Input.Down, HTNOWHERE);
    Input = ThemeCaptionInput(HTCLIENT, HTNOWHERE, FALSE);
    ok_eq_int(Input.Hot, HTNOWHERE);

    Window = CreateWindowW(L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    ok(Window != NULL, "Failed to create a test window\n");
    if (!Window)
        return;

    ok(ThemeCaptionCommitProperty(Window, &Cached, Prop, 20), "Failed to publish span\n");
    ok_eq_int(Cached, 20);
    ok(GetPropW(Window, Prop) == (HANDLE)(ULONG_PTR)20, "Published a different span\n");
    ok(ThemeCaptionCommitProperty(Window, &Cached, Prop, 0), "Failed to clear caption span\n");
    ok(!GetPropW(Window, Prop), "Did not remove span\n");
    DestroyWindow(Window);
    ok(!ThemeCaptionCommitProperty(Window, &Cached, Prop, 21), "Failed publication reported success\n");
    ok_eq_int(Cached, 0);
}

static UINT Commands;
static UINT Action;
static HWND Other, Target;
static BOOL Intercepted;

enum { ReleaseOutside, LoseCapture, DestroyOnMove, QuitTracking };

static LRESULT CALLBACK MouseHook(INT Code, WPARAM Remove, LPARAM Param)
{
    const MSG *Msg = (const MSG *)Param;
    if (Code == HC_ACTION && Remove == PM_REMOVE && Msg->message == WM_MOUSEMOVE &&
        Msg->hwnd == Target && GetCapture() == Target && !Intercepted)
    {
        Intercepted = TRUE;
        if (Action == LoseCapture)
            SetCapture(Other);
        if (Action == DestroyOnMove)
            DestroyWindow(Target);
    }
    return CallNextHookEx(NULL, Code, Remove, Param);
}

static LRESULT CALLBACK CaptionProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_SYSCOMMAND)
    {
        if ((WParam & 0xFFF0) == SC_CLOSE)
            Commands++;
        return 0;
    }
    if (Message == WM_NCHITTEST)
    {
        return (Action == ReleaseOutside ? HTCLIENT : HTCLOSE);
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

START_TEST(CaptionTracking)
{
    WNDCLASSW Class = {0};
    MSG Msg;
    HWND Window;
    BOOL Found;
    HHOOK Hook;

    CaptionPublication();
    Class.lpfnWndProc = CaptionProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"CaptionTrackTest";
    if (!RegisterClassW(&Class))
    {
        ok(FALSE, "Could not register caption class\n");
        return;
    }
    Other = CreateWindowW(L"STATIC", NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL, Class.hInstance, NULL);
    ok(Other != NULL, "Could not create second window\n");
    Hook = SetWindowsHookExW(WH_GETMESSAGE, MouseHook, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "Thread message hook unavailable\n");
    for (Action = ReleaseOutside; Action <= QuitTracking; ++Action)
    {
        Window = CreateWindowW(Class.lpszClassName, L"Caption", WS_OVERLAPPEDWINDOW,
                               100, 100, 400, 200, NULL, NULL, Class.hInstance, NULL);
        ok(Window != NULL, "Window creation failed\n");
        if (!Window)
            break;

        Target = Window;
        Intercepted = FALSE;
        Commands = 0;
        if (Action == QuitTracking)
            PostThreadMessageW(GetCurrentThreadId(), WM_QUIT, 37, 0);
        else if (Action != ReleaseOutside)
            PostMessageW(Window, WM_MOUSEMOVE, 0, 0);
        PostMessageW(Window, WM_LBUTTONUP, 0, 0);
        if (Action == DestroyOnMove)
            PostMessageW(Other, WM_LBUTTONUP, 0, 0);
        SendMessageW(Window, WM_NCLBUTTONDOWN, HTCLOSE, MAKELPARAM(480, 117));
        ok(!Commands, "Action %u sent %u close commands\n", Action, Commands);
        if (Action == LoseCapture)
            ok(GetCapture() == Other, "Caption tracking stole capture back\n");
        if (Action == DestroyOnMove)
        {
            ok(!IsWindow(Window), "Window was not destroyed in message hook\n");
            ok(PeekMessageW(&Msg, Other, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE),
               "Caption tracking consumed another window's input\n");
        }
        if (Action == QuitTracking)
        {
            Found = PeekMessageW(&Msg, NULL, WM_QUIT, WM_QUIT, PM_REMOVE);
            ok(Found && Msg.message == WM_QUIT && Msg.wParam == 37, "WM_QUIT was swallowed\n");
        }
        if (GetCapture())
            ReleaseCapture();
        while (PeekMessageW(&Msg, NULL, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE))
            ;
        if (IsWindow(Window))
            DestroyWindow(Window);
    }
    UnhookWindowsHookEx(Hook);
    DestroyWindow(Other);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
