/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for a range set over the default scroll range of a window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static void CheckRange_(int Line, HWND Wnd, int Bar, BOOL ExpectedResult, int ExpectedMin, int ExpectedMax)
{
    SCROLLINFO Info = { sizeof(Info), SIF_ALL };
    BOOL Result;

    Info.nMin = Info.nMax = -1;
    Result = GetScrollInfo(Wnd, Bar, &Info);
    ok_(__FILE__, Line)(Result == ExpectedResult, "GetScrollInfo returned %d, expected %d\n", Result, ExpectedResult);
    if (Result)
    {
        ok_(__FILE__, Line)(Info.nMin == ExpectedMin && Info.nMax == ExpectedMax, "Range is %d..%d, expected %d..%d\n",
                            Info.nMin, Info.nMax, ExpectedMin, ExpectedMax);
    }
}
#define CheckRange(Wnd, Bar, Result, Min, Max) CheckRange_(__LINE__, Wnd, Bar, Result, Min, Max)

static void SetRange(HWND Wnd, int Bar, UINT Mask, int Min, int Max)
{
    SCROLLINFO Info = { sizeof(Info), Mask };

    Info.nMin = Min;
    Info.nMax = Max;
    SetScrollInfo(Wnd, Bar, &Info, FALSE);
}

static void TestBar(int Bar, DWORD Style)
{
    static const UINT Masks[] = { SIF_RANGE, SIF_RANGE | SIF_DISABLENOSCROLL, SIF_PAGE | SIF_POS | SIF_RANGE | SIF_DISABLENOSCROLL };
    HWND Wnd;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Masks); i++)
    {
        winetest_push_context("bar %d, mask %#x", Bar, Masks[i]);

        Wnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 10, 10, 200, 200, NULL, NULL, NULL, NULL);
        ok(Wnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
        if (Wnd)
        {
            CheckRange(Wnd, Bar, FALSE, 0, 0);
            SetRange(Wnd, Bar, Masks[i], 0, 0);
            CheckRange(Wnd, Bar, TRUE, 0, 0);
            SetRange(Wnd, Bar, Masks[i], 0, 100);
            CheckRange(Wnd, Bar, TRUE, 0, 100);
            SetRange(Wnd, Bar, Masks[i], 0, 0);
            CheckRange(Wnd, Bar, TRUE, 0, 0);
            DestroyWindow(Wnd);
        }

        Wnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP | Style, 10, 10, 200, 200, NULL, NULL, NULL, NULL);
        ok(Wnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
        if (Wnd)
        {
            CheckRange(Wnd, Bar, TRUE, 0, 100);
            SetRange(Wnd, Bar, Masks[i], 0, 0);
            CheckRange(Wnd, Bar, TRUE, 0, 0);
            DestroyWindow(Wnd);
        }

        Wnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 10, 10, 200, 200, NULL, NULL, NULL, NULL);
        ok(Wnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
        if (Wnd)
        {
            SetRange(Wnd, Bar, Masks[i], 0, 100);
            CheckRange(Wnd, Bar, TRUE, 0, 100);
            SetRange(Wnd, Bar, Masks[i], 5, 5);
            CheckRange(Wnd, Bar, TRUE, 5, 5);
            DestroyWindow(Wnd);
        }

        winetest_pop_context();
    }
}

START_TEST(ScrollRangeDefault)
{
    TestBar(SB_VERT, WS_VSCROLL);
    TestBar(SB_HORZ, WS_HSCROLL);
}
