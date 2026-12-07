/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test BeginPanningFeedback, UpdatePanningFeedback and EndPanningFeedback
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

static void
GetOrigin(HWND hwnd, POINT *pt)
{
    RECT rc;

    GetWindowRect(hwnd, &rc);
    pt->x = rc.left;
    pt->y = rc.top;
}

START_TEST(PanningFeedback)
{
    HWND Window, Child;
    POINT Start, Pt;
    BOOL Ret;

    Window = CreateWindowExW(0, L"STATIC", L"panning", WS_OVERLAPPEDWINDOW, 100, 100, 300, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Window) return;
    Child = CreateWindowExW(0, L"STATIC", L"child", WS_CHILD, 0, 0, 50, 50, Window, NULL, NULL, NULL);
    GetOrigin(Window, &Start);

    SetLastError(0xdeadbeef);
    Ret = UpdatePanningFeedback(Window, 10, 10, FALSE);
    ok(!Ret, "an update without a begin succeeded\n");
    ok(GetLastError() == 0xdeadbeef, "UpdatePanningFeedback without a begin set error %lu\n", GetLastError());
    Ret = EndPanningFeedback(Window, FALSE);
    ok(!Ret, "an end without a begin succeeded\n");

    Ret = BeginPanningFeedback(Window);
    ok(Ret, "BeginPanningFeedback failed: %lu\n", GetLastError());
    Ret = UpdatePanningFeedback(Window, 15, -7, FALSE);
    ok(Ret, "UpdatePanningFeedback failed: %lu\n", GetLastError());
    GetOrigin(Window, &Pt);
    trace("after a (15, -7) overpan the window moved by (%ld, %ld)\n", Pt.x - Start.x, Pt.y - Start.y);
    ok(Pt.x == Start.x && Pt.y == Start.y, "an overpan moved the window rectangle\n");
    Ret = UpdatePanningFeedback(Window, 30, 0, TRUE);
    ok(Ret, "an inertia update failed: %lu\n", GetLastError());
    Ret = EndPanningFeedback(Window, FALSE);
    ok(Ret, "EndPanningFeedback failed: %lu\n", GetLastError());
    GetOrigin(Window, &Pt);
    ok(Pt.x == Start.x && Pt.y == Start.y, "the window was not restored: (%ld, %ld) instead of (%ld, %ld)\n", Pt.x, Pt.y, Start.x, Start.y);
    Ret = EndPanningFeedback(Window, TRUE);
    ok(!Ret, "a second end succeeded\n");

    if (Child)
    {
        ok(BeginPanningFeedback(Child), "BeginPanningFeedback on a child failed\n");
        ok(UpdatePanningFeedback(Child, 5, 5, FALSE), "UpdatePanningFeedback on a child failed\n");
        GetOrigin(Window, &Pt);
        ok(Pt.x == Start.x && Pt.y == Start.y, "panning a child moved its top-level window rectangle\n");
        ok(EndPanningFeedback(Child, FALSE), "EndPanningFeedback on a child failed\n");
        GetOrigin(Window, &Pt);
        ok(Pt.x == Start.x && Pt.y == Start.y, "the top-level window was not restored\n");
    }

    DestroyWindow(Window);
    SetLastError(0xdeadbeef);
    Ret = BeginPanningFeedback(Window);
    ok(Ret, "BeginPanningFeedback on a destroyed window failed: %lu\n", GetLastError());
    if (Ret)
        ok(EndPanningFeedback(Window, FALSE), "EndPanningFeedback on a destroyed window failed\n");
    Ret = BeginPanningFeedback(NULL);
    ok(Ret, "BeginPanningFeedback(NULL) failed: %lu\n", GetLastError());
    if (Ret)
        ok(EndPanningFeedback(NULL, FALSE), "EndPanningFeedback(NULL) failed\n");
}
