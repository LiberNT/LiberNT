/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests hiding the system scroll bar of a control of the lntget catalog window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include "scrollclip.hpp"

using namespace lntget;

static void CheckSize(HWND window, int width, int height)
{
    RECT rect;

    GetWindowRect(window, &rect);
    ok(rect.right - rect.left == width, "width %ld, expected %d\n", rect.right - rect.left, width);
    ok(rect.bottom - rect.top == height, "height %ld, expected %d\n", rect.bottom - rect.top, height);
}

static void TestFailedClipFreesRegion(HWND parent)
{
    HWND window = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 10, 10, parent, NULL, NULL, NULL);
    DWORD before, after;
    int i;

    ok(window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    DestroyWindow(window);
    ok(!ClipWindow(window, 50, 40), "a destroyed window was clipped\n");
    for (i = 0; i < 200; i++)
        ClipWindow(window, 50, 40);
    before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (i = 0; i < 200; i++)
        ClipWindow(window, 50, 40);
    after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    ok(after == before, "%lu GDI objects before, %lu after 200 more failed clips\n", before, after);
}

static void TestPlacement(HWND parent)
{
    const int bar = GetSystemMetrics(SM_CXVSCROLL);
    const RECT rect = {5, 6, 105, 86}, larger = {5, 6, 155, 116};
    HWND target, replacement;
    RECT region;

    target = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_DISABLENOSCROLL | LBS_NOINTEGRALHEIGHT,
                             0, 0, 10, 10, parent, NULL, NULL, NULL);
    replacement = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 10, 10, parent, NULL, NULL, NULL);
    ok(target && replacement, "CreateWindowEx failed with %lu\n", GetLastError());

    ok(!PlaceWithoutScrollBar(target, NULL, rect), "the system bar is hidden without a replacement\n");
    ok(GetWindowRgnBox(target, &region) == ERROR, "the window is clipped without a replacement\n");
    CheckSize(target, 100, 80);

    ok(PlaceWithoutScrollBar(target, replacement, rect), "the system bar is not hidden\n");
    ok(GetWindowRgnBox(target, &region) == SIMPLEREGION, "the window is not clipped\n");
    ok(region.right - region.left == 100 && region.bottom - region.top == 80, "region %ld x %ld\n",
       region.right - region.left, region.bottom - region.top);
    CheckSize(target, 100 + bar, 80);

    ok(PlaceWithoutScrollBar(target, replacement, larger), "the system bar is not hidden after a resize\n");
    ok(GetWindowRgnBox(target, &region) == SIMPLEREGION, "the window is not clipped after a resize\n");
    ok(region.right - region.left == 150 && region.bottom - region.top == 110, "region %ld x %ld\n",
       region.right - region.left, region.bottom - region.top);
    CheckSize(target, 150 + bar, 110);

    ok(!PlaceWithoutScrollBar(target, NULL, rect), "the system bar stays hidden when the replacement is gone\n");
    ok(GetWindowRgnBox(target, &region) == ERROR, "the window stays clipped when the replacement is gone\n");
    CheckSize(target, 100, 80);

    DestroyWindow(replacement);
    DestroyWindow(target);
}

START_TEST(ScrollClip)
{
    HWND parent = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 300, 200, NULL, NULL, NULL, NULL);

    ok(parent != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    TestFailedClipFreesRegion(parent);
    TestPlacement(parent);
    DestroyWindow(parent);
}
