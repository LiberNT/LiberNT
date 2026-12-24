/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the conversion of long texts between ANSI and Unicode windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const UINT Lengths[] = { 0, 1, 1023, 1024, 5000, 32765, 32766, 32767, 32768, 40000, 65534, 65535, 65536, 70000, 200000 };

static UINT WatchedMessage;
static BOOL ReceivedAnsi;
static SIZE_T ReceivedLength;
static BOOL ReceivedContent;
static UINT ReceivedCount;
static WNDPROC OldProc;

static CHAR ExpectedChar(SIZE_T Index)
{
    return (CHAR)('a' + Index % 23);
}

static PSTR MakeTextA(UINT Length)
{
    PSTR Text = HeapAlloc(GetProcessHeap(), 0, Length + 1);
    UINT i;

    if (!Text)
        return NULL;
    for (i = 0; i < Length; i++)
        Text[i] = ExpectedChar(i);
    Text[Length] = 0;
    return Text;
}

static PWSTR MakeTextW(UINT Length)
{
    PWSTR Text = HeapAlloc(GetProcessHeap(), 0, (Length + 1) * sizeof(WCHAR));
    UINT i;

    if (!Text)
        return NULL;
    for (i = 0; i < Length; i++)
        Text[i] = ExpectedChar(i);
    Text[Length] = 0;
    return Text;
}

static BOOL CheckTextA(PCSTR Text, SIZE_T Length)
{
    SIZE_T i;

    for (i = 0; i < Length; i++)
    {
        if (Text[i] != ExpectedChar(i))
            return FALSE;
    }
    return Text[Length] == 0;
}

static BOOL CheckTextW(PCWSTR Text, SIZE_T Length)
{
    SIZE_T i;

    for (i = 0; i < Length; i++)
    {
        if (Text[i] != (WCHAR)ExpectedChar(i))
            return FALSE;
    }
    return Text[Length] == 0;
}

static void Receive(BOOL Ansi, LPARAM lParam)
{
    ReceivedCount++;
    ReceivedAnsi = Ansi;
    ReceivedLength = 0;
    ReceivedContent = FALSE;
    if (!lParam || WatchedMessage == LB_GETTEXTLEN || WatchedMessage == CB_GETLBTEXTLEN)
        return;
    ReceivedLength = Ansi ? strlen((PCSTR)lParam) : wcslen((PCWSTR)lParam);
    ReceivedContent = Ansi ? CheckTextA((PCSTR)lParam, ReceivedLength) : CheckTextW((PCWSTR)lParam, ReceivedLength);
}

static LRESULT CALLBACK RecordProcA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WatchedMessage)
        Receive(TRUE, Msg == WM_CREATE ? (LPARAM)((CREATESTRUCTA *)lParam)->lpszName : lParam);
    return DefWindowProcA(hWnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK RecordProcW(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WatchedMessage)
        Receive(FALSE, Msg == WM_CREATE ? (LPARAM)((CREATESTRUCTW *)lParam)->lpszName : lParam);
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK SubclassProcA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WatchedMessage)
        Receive(TRUE, lParam);
    return CallWindowProcA(OldProc, hWnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK SubclassProcW(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WatchedMessage)
        Receive(FALSE, lParam);
    return CallWindowProcW(OldProc, hWnd, Msg, wParam, lParam);
}

static void CheckReceived(PCSTR What, BOOL Ansi, UINT Length)
{
    ok(ReceivedCount == 1, "%s, length %u: received %u times\n", What, Length, ReceivedCount);
    ok(ReceivedAnsi == Ansi, "%s, length %u: received as %s\n", What, Length, ReceivedAnsi ? "ANSI" : "Unicode");
    ok(ReceivedLength == Length, "%s, length %u: received %lu characters\n", What, Length, (ULONG)ReceivedLength);
    ok(ReceivedContent, "%s, length %u: the text differs\n", What, Length);
    ReceivedCount = 0;
}

static void TestOwnWindow(BOOL UnicodeWindow)
{
    static const UINT Messages[] = { WM_SETTEXT, EM_REPLACESEL };
    WNDCLASSW ClassW = { 0 };
    WNDCLASSA ClassA = { 0 };
    PCSTR What = UnicodeWindow ? "ANSI to Unicode" : "Unicode to ANSI";
    UINT i, j;
    LRESULT Result;
    HWND hWnd;

    if (UnicodeWindow)
    {
        ClassW.lpfnWndProc = RecordProcW;
        ClassW.hInstance = GetModuleHandleW(NULL);
        ClassW.lpszClassName = L"LongTextMessagesW";
        ok(RegisterClassW(&ClassW) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    }
    else
    {
        ClassA.lpfnWndProc = RecordProcA;
        ClassA.hInstance = GetModuleHandleW(NULL);
        ClassA.lpszClassName = "LongTextMessagesA";
        ok(RegisterClassA(&ClassA) != 0, "RegisterClassA failed, error %lu\n", GetLastError());
    }

    for (i = 0; i < _countof(Lengths); i++)
    {
        PSTR TextA = MakeTextA(Lengths[i]);
        PWSTR TextW = MakeTextW(Lengths[i]);

        if (!TextA || !TextW)
        {
            skip("No memory for %u characters\n", Lengths[i]);
            HeapFree(GetProcessHeap(), 0, TextA);
            HeapFree(GetProcessHeap(), 0, TextW);
            continue;
        }

        ReceivedCount = 0;
        WatchedMessage = WM_CREATE;
        if (UnicodeWindow)
            hWnd = CreateWindowExA(0, "LongTextMessagesW", TextA, WS_POPUP, 0, 0, 10, 10, NULL, NULL, GetModuleHandleW(NULL), NULL);
        else
            hWnd = CreateWindowExW(0, L"LongTextMessagesA", TextW, WS_POPUP, 0, 0, 10, 10, NULL, NULL, GetModuleHandleW(NULL), NULL);
        WatchedMessage = 0;
        if (Lengths[i] > 0xFFFF)
        {
            ok(hWnd == NULL, "%s, length %u: a window was created\n", What, Lengths[i]);
            if (!hWnd)
                hWnd = CreateWindowExW(0, UnicodeWindow ? L"LongTextMessagesW" : L"LongTextMessagesA", L"old", WS_POPUP, 0, 0, 10, 10, NULL, NULL, GetModuleHandleW(NULL), NULL);
        }
        else if (hWnd)
        {
            CheckReceived(What, !UnicodeWindow, Lengths[i]);
        }
        ok(hWnd != NULL, "%s, length %u: no window, error %lu\n", What, Lengths[i], GetLastError());
        ReceivedCount = 0;
        if (hWnd)
        {
            for (j = 0; j < _countof(Messages); j++)
            {
                WatchedMessage = Messages[j];
                if (UnicodeWindow)
                    Result = SendMessageA(hWnd, Messages[j], 0, (LPARAM)TextA);
                else
                    Result = SendMessageW(hWnd, Messages[j], 0, (LPARAM)TextW);
                WatchedMessage = 0;
                ok(Result == (Messages[j] == WM_SETTEXT && Lengths[i] <= 0xFFFF), "%s, message %#x, length %u: result %ld\n",
                   What, Messages[j], Lengths[i], (LONG)Result);
                CheckReceived(What, !UnicodeWindow, Lengths[i]);
            }
            Result = GetWindowTextLengthW(hWnd);
            ok(Result == (Lengths[i] <= 0xFFFF ? Lengths[i] : 0), "%s, length %u: the window text has %ld characters\n", What, Lengths[i], (LONG)Result);
            DestroyWindow(hWnd);
        }
        HeapFree(GetProcessHeap(), 0, TextA);
        HeapFree(GetProcessHeap(), 0, TextW);
    }
}

static void TestList(PCWSTR ClassName, DWORD Style, UINT AddMessage, UINT FindMessage, UINT LengthMessage, UINT GetMessage, BOOL UnicodeProc)
{
    HWND hWnd;
    UINT i;
    LRESULT Index, Result;

    hWnd = CreateWindowExW(0, ClassName, NULL, WS_POPUP | Style, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "No %ls window, error %lu\n", ClassName, GetLastError());
    if (!hWnd)
        return;
    if (UnicodeProc)
        OldProc = (WNDPROC)SetWindowLongPtrW(hWnd, GWLP_WNDPROC, (LONG_PTR)SubclassProcW);
    else
        OldProc = (WNDPROC)SetWindowLongPtrA(hWnd, GWLP_WNDPROC, (LONG_PTR)SubclassProcA);

    for (i = 1; i < _countof(Lengths); i++)
    {
        PSTR TextA = MakeTextA(Lengths[i]);
        PWSTR TextW = MakeTextW(Lengths[i]);
        SIZE_T Size = (Lengths[i] + 1) * sizeof(WCHAR);
        PVOID Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);

        if (!TextA || !TextW || !Buffer)
        {
            skip("No memory for %u characters\n", Lengths[i]);
            HeapFree(GetProcessHeap(), 0, TextA);
            HeapFree(GetProcessHeap(), 0, TextW);
            HeapFree(GetProcessHeap(), 0, Buffer);
            continue;
        }

        ReceivedCount = 0;
        WatchedMessage = AddMessage;
        if (UnicodeProc)
            Index = SendMessageA(hWnd, AddMessage, 0, (LPARAM)TextA);
        else
            Index = SendMessageW(hWnd, AddMessage, 0, (LPARAM)TextW);
        ok(Index == 0, "%ls, length %u: added at %ld\n", ClassName, Lengths[i], (LONG)Index);
        CheckReceived("Add", !UnicodeProc, Lengths[i]);
        WatchedMessage = FindMessage;
        if (UnicodeProc)
            Result = SendMessageA(hWnd, FindMessage, (WPARAM)-1, (LPARAM)TextA);
        else
            Result = SendMessageW(hWnd, FindMessage, (WPARAM)-1, (LPARAM)TextW);
        ok(Result == Index, "%ls, length %u: found at %ld\n", ClassName, Lengths[i], (LONG)Result);
        CheckReceived("Find", !UnicodeProc, Lengths[i]);
        WatchedMessage = 0;

        if (!UnicodeProc && LengthMessage == CB_GETLBTEXTLEN && Lengths[i] > 1024)
        {
            /* Windows 11 overruns a buffer when it converts a long item for an ANSI window procedure */
            SendMessageW(hWnd, CB_RESETCONTENT, 0, 0);
            HeapFree(GetProcessHeap(), 0, TextA);
            HeapFree(GetProcessHeap(), 0, TextW);
            HeapFree(GetProcessHeap(), 0, Buffer);
            continue;
        }

        Result = SendMessageW(hWnd, LengthMessage, 0, 0);
        ok(Result == Lengths[i], "%ls, length %u: item length %ld\n", ClassName, Lengths[i], (LONG)Result);
        if (Result == Lengths[i])
        {
            ReceivedCount = 0;
            WatchedMessage = LengthMessage;
            if (UnicodeProc)
            {
                Result = SendMessageA(hWnd, GetMessage, 0, (LPARAM)Buffer);
                ok(CheckTextA(Buffer, Lengths[i]), "%ls, length %u: the ANSI item differs\n", ClassName, Lengths[i]);
            }
            else
            {
                Result = SendMessageW(hWnd, GetMessage, 0, (LPARAM)Buffer);
                ok(CheckTextW(Buffer, Lengths[i]), "%ls, length %u: the Unicode item differs\n", ClassName, Lengths[i]);
            }
            WatchedMessage = 0;
            ok(ReceivedCount == 1, "%ls, length %u: %u length messages\n", ClassName, Lengths[i], ReceivedCount);
            ok(Result == Lengths[i], "%ls, length %u: item read with result %ld\n", ClassName, Lengths[i], (LONG)Result);
        }
        SendMessageW(hWnd, ClassName[0] == L'L' ? LB_RESETCONTENT : CB_RESETCONTENT, 0, 0);
        HeapFree(GetProcessHeap(), 0, TextA);
        HeapFree(GetProcessHeap(), 0, TextW);
        HeapFree(GetProcessHeap(), 0, Buffer);
    }
    DestroyWindow(hWnd);
}

START_TEST(LongTextMessages)
{
    UINT i;

    TestOwnWindow(TRUE);
    TestOwnWindow(FALSE);
    for (i = 0; i < 2; i++)
    {
        TestList(L"LISTBOX", 0, LB_ADDSTRING, LB_FINDSTRINGEXACT, LB_GETTEXTLEN, LB_GETTEXT, i == 0);
        TestList(L"COMBOBOX", CBS_DROPDOWNLIST, CB_ADDSTRING, CB_FINDSTRINGEXACT, CB_GETLBTEXTLEN, CB_GETLBTEXT, i == 0);
    }
}
