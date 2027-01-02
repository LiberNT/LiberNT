/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether the next active window gets the focus when the last one had none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"EmptyFocusActivationTest"

typedef enum _LOSS
{
    KeepsFocus,
    SetFocusNull,
    Disabled,
    Minimized,
    ChildDestroyed
} LOSS;

typedef enum _STEP
{
    Activates,
    SetsForeground,
    Shows,
    Raises,
    DestroysFirst,
    HidesFirst,
    MinimizesFirst
} STEP;

static BOOL s_DefaultActivate;
static HWND s_First, s_Second, s_Child;

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ACTIVATE && !s_DefaultActivate)
        return 0;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HWND CreateTestWindow(INT X, BOOL Visible)
{
    return CreateWindowExW(0, CLASSNAME, L"", WS_OVERLAPPEDWINDOW | (Visible ? WS_VISIBLE : 0), X, 50, 200, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
}

static void Drain(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static void LoseFocus(LOSS Loss)
{
    switch (Loss)
    {
        case KeepsFocus:
            break;
        case SetFocusNull:
            SetFocus(NULL);
            break;
        case Disabled:
            EnableWindow(s_First, FALSE);
            break;
        case Minimized:
            ShowWindow(s_First, SW_SHOWMINIMIZED);
            break;
        case ChildDestroyed:
            SetFocus(s_Child);
            ok(GetFocus() == s_Child, "the child has no focus\n");
            DestroyWindow(s_Child);
            break;
    }
}

static void ActivateSecond(STEP Step)
{
    switch (Step)
    {
        case Activates:
            SetActiveWindow(s_Second);
            break;
        case SetsForeground:
            SetForegroundWindow(s_Second);
            break;
        case Shows:
            ShowWindow(s_Second, SW_SHOW);
            break;
        case Raises:
            SetWindowPos(s_Second, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            break;
        case DestroysFirst:
            DestroyWindow(s_First);
            break;
        case HidesFirst:
            ShowWindow(s_First, SW_HIDE);
            break;
        case MinimizesFirst:
            ShowWindow(s_First, SW_MINIMIZE);
            break;
    }
}

static void TestActivation(LOSS Loss, STEP Step)
{
    /* The parent of a destroyed window takes over its focus; a window loses the focus when it is minimized */
    BOOL KeepsWindow = Loss == KeepsFocus || Loss == ChildDestroyed;
    BOOL ExpectFocus = s_DefaultActivate || (KeepsWindow && Step != MinimizesFirst);

    winetest_push_context("loss %d, step %d, default WM_ACTIVATE %d", Loss, Step, s_DefaultActivate);

    s_Second = CreateTestWindow(250, Step != Shows);
    s_First = CreateTestWindow(20, TRUE);
    s_Child = CreateWindowExW(0, CLASSNAME, L"", WS_CHILD | WS_VISIBLE, 0, 0, 20, 20, s_First, NULL, GetModuleHandleW(NULL),
                              NULL);
    ok(s_First != NULL && s_Second != NULL && s_Child != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    Drain();
    SetForegroundWindow(s_First);
    SetFocus(s_First);
    ok(GetFocus() == s_First, "the first window has no focus\n");

    LoseFocus(Loss);
    ok(GetActiveWindow() == s_First, "the first window is not active\n");
    ok(GetFocus() == (KeepsWindow ? s_First : NULL), "the focus is %p\n", GetFocus());

    ActivateSecond(Step);
    ok(GetActiveWindow() == s_Second, "the second window is not active\n");
    ok(GetFocus() == (ExpectFocus ? s_Second : NULL), "the focus is %p, expected %p\n", GetFocus(),
       ExpectFocus ? s_Second : NULL);

    if (IsWindow(s_First))
        DestroyWindow(s_First);
    DestroyWindow(s_Second);
    Drain();
    winetest_pop_context();
}

static void TestSameWindow(void)
{
    s_First = CreateTestWindow(20, TRUE);
    s_Second = CreateTestWindow(250, TRUE);
    Drain();
    SetForegroundWindow(s_First);
    SetFocus(s_First);
    SetFocus(NULL);
    SetActiveWindow(s_First);
    SetForegroundWindow(s_First);
    ok(GetFocus() == NULL, "activating the active window gave the focus to %p\n", GetFocus());

    SetActiveWindow(s_Second);
    ok(GetFocus() == NULL, "the focus is %p\n", GetFocus());
    SetFocus(s_Second);
    SetActiveWindow(s_First);
    ok(GetFocus() == s_First, "the focus is %p, expected %p\n", GetFocus(), s_First);

    DestroyWindow(s_Second);
    DestroyWindow(s_First);
    Drain();
}

START_TEST(EmptyFocusActivation)
{
    WNDCLASSW Class = { 0 };
    LOSS Loss;
    STEP Step;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    for (s_DefaultActivate = FALSE; s_DefaultActivate <= TRUE; s_DefaultActivate++)
    {
        for (Loss = KeepsFocus; Loss <= ChildDestroyed; Loss++)
        {
            for (Step = Activates; Step <= MinimizesFirst; Step++)
            {
                if (Loss == Minimized && Step == MinimizesFirst)
                    continue;
                TestActivation(Loss, Step);
            }
        }
    }
    s_DefaultActivate = FALSE;
    TestSameWindow();

    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
}
