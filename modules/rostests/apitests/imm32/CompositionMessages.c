/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when a program that sets or completes the composition string gets the composition messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct
{
    UINT Message;
    LPARAM Flags;
} SEEN;

static SEEN Seen[32];
static UINT Count;

static LRESULT CALLBACK
CompositionProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if ((message == WM_IME_STARTCOMPOSITION || message == WM_IME_COMPOSITION || message == WM_IME_ENDCOMPOSITION) &&
        Count < _countof(Seen))
    {
        Seen[Count].Message = message;
        Seen[Count++].Flags = (message == WM_IME_COMPOSITION) ? (lParam & (GCS_COMPSTR | GCS_RESULTSTR)) : 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static void
Dispatch(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
}

static void
Expect(const char *Name, const SEEN *Expected, UINT Expects)
{
    UINT i;

    ok(Count == Expects, "%s: %u messages, expected %u\n", Name, Count, Expects);
    for (i = 0; i < Expects; i++)
    {
        ok(i < Count && Seen[i].Message == Expected[i].Message, "%s: message %u is %#x, expected %#x\n",
           Name, i, i < Count ? Seen[i].Message : 0, Expected[i].Message);
        ok(i < Count && Seen[i].Flags == Expected[i].Flags, "%s: message %u has %#lx, expected %#lx\n",
           Name, i, i < Count ? (ULONG)Seen[i].Flags : 0, (ULONG)Expected[i].Flags);
    }
    Count = 0;
}

START_TEST(CompositionMessages)
{
    static const SEEN Started[] = { { WM_IME_STARTCOMPOSITION, 0 }, { WM_IME_COMPOSITION, GCS_COMPSTR } };
    static const SEEN Changed[] = { { WM_IME_COMPOSITION, GCS_COMPSTR } };
    static const SEEN Completed[] = { { WM_IME_COMPOSITION, GCS_RESULTSTR }, { WM_IME_ENDCOMPOSITION, 0 } };
    static const SEEN Merged[] = { { WM_IME_STARTCOMPOSITION, 0 }, { WM_IME_COMPOSITION, GCS_RESULTSTR },
                                   { WM_IME_ENDCOMPOSITION, 0 } };
    static WCHAR Text[] = L"Wine", Other[] = L"abc";
    WNDCLASSW Class = { 0 };
    WCHAR Buffer[16];
    HIMC himc;
    HWND hwnd;
    LONG Size;

    Class.lpfnWndProc = CompositionProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"CompositionMessages";
    ok(RegisterClassW(&Class), "No class: %lu\n", GetLastError());
    hwnd = CreateWindowW(L"CompositionMessages", NULL, WS_POPUP | WS_VISIBLE, 50, 50, 200, 100, NULL, NULL, NULL, NULL);
    ok(hwnd != NULL, "No window: %lu\n", GetLastError());
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    Dispatch();
    himc = ImmGetContext(hwnd);
    if (himc == NULL || !ImmSetCompositionStringW(himc, SCS_SETSTR, Text, sizeof(Text) - sizeof(WCHAR), NULL, 0))
    {
        skip("The input method takes no composition string\n");
        DestroyWindow(hwnd);
        return;
    }

    /* The string and its messages come with the next messages the program reads */
    Expect("set", NULL, 0);
    Size = ImmGetCompositionStringW(himc, GCS_COMPSTR, Buffer, sizeof(Buffer));
    ok_long(Size, 0);
    Dispatch();
    Size = ImmGetCompositionStringW(himc, GCS_COMPSTR, Buffer, sizeof(Buffer));
    ok_long(Size, 4 * sizeof(WCHAR));
    Expect("set, read", Started, _countof(Started));
    ok(ImmSetCompositionStringW(himc, SCS_SETSTR, Other, sizeof(Other) - sizeof(WCHAR), NULL, 0), "Set failed\n");
    Dispatch();
    Expect("changed, read", Changed, _countof(Changed));
    ok(ImmNotifyIME(himc, NI_COMPOSITIONSTR, CPS_COMPLETE, 0), "Complete failed\n");
    Dispatch();
    Expect("completed", Completed, _countof(Completed));

    /* A string that is completed before the program reads messages is only a result */
    ok(ImmSetCompositionStringW(himc, SCS_SETSTR, Text, sizeof(Text) - sizeof(WCHAR), NULL, 0), "Set failed\n");
    ok(ImmNotifyIME(himc, NI_COMPOSITIONSTR, CPS_COMPLETE, 0), "Complete failed\n");
    Dispatch();
    Expect("set and completed", Merged, _countof(Merged));

    ImmReleaseContext(hwnd, himc);
    DestroyWindow(hwnd);
    UnregisterClassW(L"CompositionMessages", GetModuleHandleW(NULL));
}
