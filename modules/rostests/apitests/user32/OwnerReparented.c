/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for an owned window that moved under another parent when its owner goes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
HWND
CreateTop(
    _In_ DWORD Style,
    _In_opt_ HWND Owner)
{
    HWND Window = CreateWindowExW(0, L"static", L"owner test", Style, 20, 20, 200, 120, Owner, NULL, NULL, NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    return Window;
}

static
VOID
TestReparented(
    _In_ BOOL Message)
{
    HWND Owner = CreateTop(WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
    HWND Other = CreateTop(WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
    HWND Popup = CreateTop(WS_POPUP | WS_VISIBLE, Owner);
    HWND Parent = Message ? HWND_MESSAGE : Other;
    HWND Previous;

    winetest_push_context("%s", Message ? "message parent" : "window parent");
    ok(GetWindow(Popup, GW_OWNER) == Owner, "owner %p, expected %p\n", GetWindow(Popup, GW_OWNER), Owner);
    Previous = SetParent(Popup, Parent);
    ok(Previous == GetDesktopWindow(), "previous parent %p\n", Previous);
    ok(GetWindow(Popup, GW_OWNER) == Owner, "moved: owner %p, expected %p\n", GetWindow(Popup, GW_OWNER), Owner);

    ok(DestroyWindow(Owner), "DestroyWindow failed, error %lu\n", GetLastError());
    ok(!IsWindow(Owner), "the owner is still there\n");
    ok(IsWindow(Popup), "the moved window went with its owner\n");
    ok(GetWindow(Popup, GW_OWNER) == Owner, "gone: owner %p, expected %p\n", GetWindow(Popup, GW_OWNER), Owner);
    SetWindowLongW(Popup, GWL_STYLE, GetWindowLongW(Popup, GWL_STYLE) | WS_BORDER);
    ok(GetWindow(Popup, GW_OWNER) == Owner, "styled: owner %p, expected %p\n", GetWindow(Popup, GW_OWNER), Owner);

    Previous = SetParent(Popup, NULL);
    ok(Message || Previous == Other, "previous parent %p, expected %p\n", Previous, Other);
    ok(GetAncestor(Popup, GA_PARENT) == GetDesktopWindow(), "parent %p\n", GetAncestor(Popup, GA_PARENT));
    ok(GetAncestor(Popup, GA_ROOTOWNER) == Owner, "root owner %p, expected %p\n", GetAncestor(Popup, GA_ROOTOWNER), Owner);
    ok(GetWindow(Popup, GW_OWNER) == Owner, "back: owner %p, expected %p\n", GetWindow(Popup, GW_OWNER), Owner);
    SetActiveWindow(Popup);
    ok(GetActiveWindow() == Popup, "active %p, expected %p\n", GetActiveWindow(), Popup);
    ok(DestroyWindow(Popup), "DestroyWindow failed, error %lu\n", GetLastError());
    ok(!IsWindow(Popup), "the moved window is still there\n");
    DestroyWindow(Other);
    winetest_pop_context();
}

START_TEST(OwnerReparented)
{
    TestReparented(FALSE);
    TestReparented(TRUE);
}
