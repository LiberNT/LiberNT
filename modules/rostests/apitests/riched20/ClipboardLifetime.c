/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that text copied from a rich edit control outlives the control
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <ole2.h>
#include <richedit.h>

static void
OwnerClass(PSTR Name, INT Size)
{
    HWND Owner = GetClipboardOwner();

    Name[0] = 0;
    if (!Owner)
        lstrcpynA(Name, "(none)", Size);
    else if (!GetClassNameA(Owner, Name, Size))
        lstrcpynA(Name, "(dead)", Size);
}

static BOOL
ReadClipboardText(PSTR Buffer, INT Size)
{
    HANDLE Data;
    PCSTR Text;
    BOOL Result = FALSE;

    Buffer[0] = 0;
    if (!OpenClipboard(NULL))
        return FALSE;
    Data = GetClipboardData(CF_TEXT);
    if (Data)
    {
        Text = GlobalLock(Data);
        if (Text)
        {
            lstrcpynA(Buffer, Text, Size);
            GlobalUnlock(Data);
            Result = TRUE;
        }
    }
    CloseClipboard();
    return Result;
}

static void
CopyAndDestroy(PCSTR Context, BOOL HoldOle)
{
    CHAR Class[64], Text[64];
    HWND hWnd;
    BOOL Read;

    if (HoldOle)
        ok(SUCCEEDED(OleInitialize(NULL)), "%s: OleInitialize failed\n", Context);

    hWnd = CreateWindowExA(0, RICHEDIT_CLASS20A, NULL, WS_POPUP | ES_MULTILINE,
                           0, 0, 200, 60, NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "%s: CreateWindowExA failed: %lu\n", Context, GetLastError());
    if (!hWnd)
        return;
    SendMessageA(hWnd, WM_SETTEXT, 0, (LPARAM)"Stayin' alive");
    SendMessageA(hWnd, EM_SETSEL, 8, -1);
    SendMessageA(hWnd, WM_COPY, 0, 0);
    OwnerClass(Class, sizeof(Class));
    ok(!lstrcmpA(Class, "CLIPBRDWNDCLASS"), "%s: owner after copy %s\n", Context, Class);

    DestroyWindow(hWnd);
    OwnerClass(Class, sizeof(Class));
    ok(!lstrcmpA(Class, HoldOle ? "CLIPBRDWNDCLASS" : "(none)"), "%s: owner after destroy %s\n", Context, Class);
    Read = ReadClipboardText(Text, sizeof(Text));
    ok(Read, "%s: no CF_TEXT after destroy, error %lu\n", Context, GetLastError());
    ok(!lstrcmpA(Text, "alive"), "%s: clipboard text %s\n", Context, Text);

    if (HoldOle)
    {
        OleUninitialize();
        OwnerClass(Class, sizeof(Class));
        ok(!lstrcmpA(Class, "(none)"), "%s: owner after OleUninitialize %s\n", Context, Class);
        Read = ReadClipboardText(Text, sizeof(Text));
        ok(Read, "%s: no CF_TEXT after OleUninitialize, error %lu\n", Context, GetLastError());
        ok(!lstrcmpA(Text, "alive"), "%s: clipboard text %s\n", Context, Text);
    }
}

static DWORD
ItalicAt(HWND hWnd, LONG Pos)
{
    CHARFORMAT2A Format;

    memset(&Format, 0, sizeof(Format));
    Format.cbSize = sizeof(Format);
    SendMessageA(hWnd, EM_SETSEL, Pos, Pos + 1);
    SendMessageA(hWnd, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
    return Format.dwEffects & CFE_ITALIC;
}

static void
TestRichPaste(BOOL PlainRoundTrip)
{
    CHARFORMAT2A Format;
    HWND hWnd;

    hWnd = CreateWindowExA(0, RICHEDIT_CLASS20A, NULL, WS_POPUP | ES_MULTILINE,
                           0, 0, 200, 60, NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExA failed: %lu\n", GetLastError());
    if (!hWnd)
        return;
    memset(&Format, 0, sizeof(Format));
    Format.cbSize = sizeof(Format);
    SendMessageA(hWnd, EM_GETCHARFORMAT, SCF_DEFAULT, (LPARAM)&Format);
    Format.dwMask |= CFM_ITALIC;
    Format.dwEffects |= CFE_ITALIC;
    ok(SendMessageA(hWnd, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&Format) == 1, "SCF_ALL failed\n");
    SendMessageA(hWnd, WM_SETTEXT, 0, (LPARAM)"wine");
    ok(ItalicAt(hWnd, 1) == CFE_ITALIC, "WM_SETTEXT dropped the SCF_ALL format\n");
    SendMessageA(hWnd, EM_SETSEL, 0, 4);
    SendMessageA(hWnd, WM_COPY, 0, 0);
    Format.dwEffects &= ~CFE_ITALIC;
    ok(SendMessageA(hWnd, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&Format) == 1, "SCF_ALL failed\n");
    ok(ItalicAt(hWnd, 1) == 0, "SCF_ALL left the text italic\n");
    SendMessageA(hWnd, WM_SETTEXT, 0, (LPARAM)"");
    if (PlainRoundTrip)
    {
        ok(SendMessageA(hWnd, EM_SETTEXTMODE, TM_PLAINTEXT, 0) == 0, "TM_PLAINTEXT failed\n");
        SendMessageA(hWnd, WM_SETTEXT, 0, (LPARAM)"wine");
        SendMessageA(hWnd, EM_SETSEL, 4, 4);
        SendMessageA(hWnd, WM_PASTE, 0, 0);
        ok(SendMessageA(hWnd, WM_GETTEXTLENGTH, 0, 0) == 8, "plain paste length %Id\n", (INT_PTR)SendMessageA(hWnd, WM_GETTEXTLENGTH, 0, 0));
        ok(ItalicAt(hWnd, 5) == ItalicAt(hWnd, 2), "plain paste kept the italic format\n");
        SendMessageA(hWnd, WM_SETTEXT, 0, (LPARAM)"");
        ok(SendMessageA(hWnd, EM_SETTEXTMODE, TM_RICHTEXT, 0) == 0, "TM_RICHTEXT failed\n");
    }
    SendMessageA(hWnd, WM_SETTEXT, 0, (LPARAM)"wine");
    ok(ItalicAt(hWnd, 1) == 0, "new text is italic\n");
    SendMessageA(hWnd, EM_SETSEL, 4, 4);
    SendMessageA(hWnd, WM_PASTE, 0, 0);
    ok(SendMessageA(hWnd, WM_GETTEXTLENGTH, 0, 0) == 8, "paste length %Id\n", (INT_PTR)SendMessageA(hWnd, WM_GETTEXTLENGTH, 0, 0));
    ok(ItalicAt(hWnd, 5) == CFE_ITALIC, "round trip %d: pasted text lost its italic format\n", PlainRoundTrip);
    ok(ItalicAt(hWnd, 2) == 0, "typed text became italic\n");
    DestroyWindow(hWnd);
}

START_TEST(ClipboardLifetime)
{
    LoadLibraryA("riched20.dll");
    CopyAndDestroy("control only", FALSE);
    CopyAndDestroy("caller holds OLE", TRUE);
    TestRichPaste(FALSE);
    TestRichPaste(TRUE);
}
