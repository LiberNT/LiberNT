/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DefWindowProc for WM_SETCURSOR when the parent destroys the child
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND s_Child;
static BOOL s_Destroy;
static ULONG s_ParentCalls;

static
LRESULT
CALLBACK
ParentProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_SETCURSOR && (HWND)wParam == s_Child)
    {
        s_ParentCalls++;
        if (s_Destroy)
            ok(DestroyWindow(s_Child), "DestroyWindow failed with %lu\n", GetLastError());
        return FALSE;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static
VOID
TestHitCode(
    _In_ HWND Parent,
    _In_ WORD HitCode,
    _In_ BOOL Destroy)
{
    HCURSOR Previous = LoadCursorW(NULL, (PCWSTR)IDC_WAIT);
    HCURSOR Class = LoadCursorW(NULL, (PCWSTR)IDC_CROSS);
    LRESULT Result;

    s_Child = CreateWindowExW(0, L"SetCursorDestroyChild", NULL, WS_CHILD, 0, 0, 20, 20, Parent, NULL,
                              GetModuleHandleW(NULL), NULL);
    ok(s_Child != NULL, "Creating the child failed with %lu\n", GetLastError());
    if (!s_Child)
        return;

    SetCursor(Previous);
    s_Destroy = Destroy;
    s_ParentCalls = 0;
    Result = DefWindowProcW(s_Child, WM_SETCURSOR, (WPARAM)s_Child, MAKELPARAM(HitCode, WM_MOUSEMOVE));
    ok(Result == FALSE, "Hit code %u, destroy %d: DefWindowProcW returned %ld\n", HitCode, Destroy, (LONG)Result);
    ok(s_ParentCalls == 1, "Hit code %u, destroy %d: the parent got %lu messages\n", HitCode, Destroy, s_ParentCalls);
    ok(IsWindow(s_Child) == !Destroy, "Hit code %u, destroy %d: IsWindow is wrong\n", HitCode, Destroy);
    if (Destroy)
        ok(GetCursor() == Previous, "Hit code %u: the cursor changed to %p\n", HitCode, GetCursor());
    else if (HitCode == HTCLIENT)
        ok(GetCursor() == Class, "Hit code %u: the cursor is %p, not %p\n", HitCode, GetCursor(), Class);
    if (!Destroy)
        DestroyWindow(s_Child);
}

START_TEST(SetCursorDestroy)
{
    WNDCLASSW Class = { 0 };
    HWND Parent;

    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = ParentProc;
    Class.lpszClassName = L"SetCursorDestroyParent";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    Class.lpfnWndProc = DefWindowProcW;
    Class.lpszClassName = L"SetCursorDestroyChild";
    Class.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_CROSS);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());

    Parent = CreateWindowExW(0, L"SetCursorDestroyParent", NULL, WS_OVERLAPPED, 0, 0, 100, 100, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "Creating the parent failed with %lu\n", GetLastError());
    if (!Parent)
        return;

    TestHitCode(Parent, HTCLIENT, FALSE);
    TestHitCode(Parent, HTCLIENT, TRUE);
    TestHitCode(Parent, HTCAPTION, TRUE);
    TestHitCode(Parent, HTNOWHERE, TRUE);
    DestroyWindow(Parent);
}
