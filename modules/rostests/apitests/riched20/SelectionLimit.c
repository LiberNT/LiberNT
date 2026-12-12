/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how far a rich edit selection may extend and how SCF_WORD applies formats
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <richedit.h>

typedef struct _SEL_CASE
{
    DWORD Style;
    BOOL PlainText;
    PCWSTR Text;
    LONG Min;
    LONG Max;
    LONG ExpectedMin;
    LONG ExpectedMax;
} SEL_CASE;

static const SEL_CASE SelCases[] =
{
    { ES_MULTILINE, FALSE, L"abc", 0, 100, 0, 4 },
    { ES_MULTILINE, FALSE, L"", 0, 20, 0, 1 },
    { ES_MULTILINE, TRUE, L"abc", 0, 100, 0, 3 },
    { ES_MULTILINE, TRUE, L"", 0, 20, 0, 0 },
    { 0, FALSE, L"abc", 0, 100, 0, 4 },
    { 0, FALSE, L"", 0, 20, 0, 1 },
    { 0, TRUE, L"abc", 0, 100, 0, 3 },
    { 0, TRUE, L"", 0, 20, 0, 0 },
    { 0, TRUE, L"abc", 0, -1, 0, 3 },
    { 0, TRUE, L"abc", 2, 100, 2, 3 },
};

static HWND
CreateRichEdit(DWORD Style)
{
    HWND hWnd;

    hWnd = CreateWindowExW(0, RICHEDIT_CLASSW, L"", WS_POPUP | WS_VISIBLE | Style,
                           0, 0, 200, 60, NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    return hWnd;
}

static void
TestSelectionLimits(void)
{
    CHARRANGE Range;
    HWND hWnd;
    UINT i;

    for (i = 0; i < ARRAYSIZE(SelCases); i++)
    {
        const SEL_CASE *Case = &SelCases[i];

        hWnd = CreateRichEdit(Case->Style);
        if (!hWnd)
            continue;
        if (Case->PlainText)
            SendMessageW(hWnd, EM_SETTEXTMODE, TM_PLAINTEXT, 0);
        SetWindowTextW(hWnd, Case->Text);
        SendMessageW(hWnd, EM_SETSEL, Case->Min, Case->Max);
        Range.cpMin = Range.cpMax = -2;
        SendMessageW(hWnd, EM_EXGETSEL, 0, (LPARAM)&Range);
        ok(Range.cpMin == Case->ExpectedMin && Range.cpMax == Case->ExpectedMax,
           "case %u: got %ld,%ld, expected %ld,%ld\n", i, Range.cpMin, Range.cpMax,
           Case->ExpectedMin, Case->ExpectedMax);
        DestroyWindow(hWnd);
    }
}

static DWORD
EffectsAt(HWND hWnd, LONG Pos)
{
    CHARFORMAT2W Format = { 0 };

    SendMessageW(hWnd, EM_SETSEL, Pos, Pos + 1);
    Format.cbSize = sizeof(Format);
    SendMessageW(hWnd, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
    return Format.dwEffects & CFE_BOLD;
}

static void
TestWordFormat(void)
{
    CHARFORMAT2W Format = { 0 };
    CHARFORMAT2A FormatA;
    LRESULT Result;
    HWND hWnd;

    hWnd = CreateRichEdit(ES_MULTILINE);
    if (!hWnd)
        return;

    Format.cbSize = sizeof(Format);
    Result = SendMessageW(hWnd, EM_SETCHARFORMAT, SCF_WORD, (LPARAM)&Format);
    ok(Result == 1, "empty SCF_WORD returned %Id\n", (INT_PTR)Result);
    ok(SendMessageW(hWnd, EM_CANUNDO, 0, 0) == FALSE, "empty SCF_WORD left an undo action\n");
    SendMessageW(hWnd, EM_EMPTYUNDOBUFFER, 0, 0);

    Result = SendMessageW(hWnd, EM_SETCHARFORMAT, SCF_SELECTION | SCF_WORD, (LPARAM)&Format);
    ok(Result == 1, "empty SCF_SELECTION|SCF_WORD returned %Id\n", (INT_PTR)Result);
    ok(SendMessageW(hWnd, EM_CANUNDO, 0, 0) == FALSE, "empty SCF_SELECTION|SCF_WORD left an undo action\n");
    SendMessageW(hWnd, EM_EMPTYUNDOBUFFER, 0, 0);

    Result = SendMessageW(hWnd, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
    ok(Result == 1, "empty SCF_SELECTION returned %Id\n", (INT_PTR)Result);
    ok(SendMessageW(hWnd, EM_CANUNDO, 0, 0) == FALSE, "empty SCF_SELECTION left an undo action\n");
    SendMessageW(hWnd, EM_EMPTYUNDOBUFFER, 0, 0);

    SetWindowTextW(hWnd, L"abc def");
    SendMessageW(hWnd, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(hWnd, EM_SETSEL, 1, 1);
    Format.dwMask = CFM_BOLD;
    Format.dwEffects = CFE_BOLD;
    Result = SendMessageW(hWnd, EM_SETCHARFORMAT, SCF_WORD, (LPARAM)&Format);
    ok(Result == 1, "SCF_WORD returned %Id\n", (INT_PTR)Result);
    ok(SendMessageW(hWnd, EM_CANUNDO, 0, 0) == FALSE, "SCF_WORD left an undo action\n");
    ok(EffectsAt(hWnd, 0) == CFE_BOLD, "SCF_WORD did not format the caret word\n");
    ok(EffectsAt(hWnd, 4) == CFE_BOLD, "SCF_WORD did not format the next word\n");
    Format.cbSize = sizeof(Format);
    Format.dwMask = 0;
    SendMessageW(hWnd, EM_GETCHARFORMAT, SCF_DEFAULT, (LPARAM)&Format);
    ok(Format.dwEffects & CFE_BOLD, "SCF_WORD did not change the default format\n");
    DestroyWindow(hWnd);

    hWnd = CreateWindowExA(0, RICHEDIT_CLASS20A, NULL, WS_POPUP | WS_VISIBLE | ES_MULTILINE,
                           0, 0, 200, 60, NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExA failed: %lu\n", GetLastError());
    if (!hWnd)
        return;
    memset(&FormatA, 0, sizeof(FormatA));
    FormatA.cbSize = sizeof(FormatA);
    Result = SendMessageA(hWnd, EM_SETCHARFORMAT, SCF_WORD, (LPARAM)&FormatA);
    ok(Result == 1, "ANSI empty SCF_WORD returned %Id\n", (INT_PTR)Result);
    Result = SendMessageA(hWnd, EM_CANUNDO, 0, 0);
    ok(Result == FALSE, "ANSI empty SCF_WORD: EM_CANUNDO %Id\n", (INT_PTR)Result);
    SendMessageA(hWnd, EM_EMPTYUNDOBUFFER, 0, 0);
    DestroyWindow(hWnd);
}

START_TEST(SelectionLimit)
{
    LoadLibraryW(L"riched20.dll");
    TestSelectionLimits();
    TestWordFormat();
}
