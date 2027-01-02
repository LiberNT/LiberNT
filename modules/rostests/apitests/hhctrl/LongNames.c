/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Help file names and topic numbers of any length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <htmlhelp.h>

typedef HWND (WINAPI *HTML_HELP_A)(HWND, LPCSTR, UINT, DWORD_PTR);
typedef HWND (WINAPI *HTML_HELP_W)(HWND, LPCWSTR, UINT, DWORD_PTR);
typedef int (WINAPI *DO_WIN_MAIN)(HINSTANCE, LPSTR);

static HTML_HELP_A pHtmlHelpA;
static HTML_HELP_W pHtmlHelpW;
static DO_WIN_MAIN pdoWinMain;

static
VOID
TestFileName(SIZE_T Length)
{
    CHAR NameA[1024];
    WCHAR NameW[1024];
    SIZE_T i;

    for (i = 0; i < Length; i++)
    {
        NameA[i] = 'a';
        NameW[i] = L'a';
    }
    lstrcpyA(NameA + Length - 4, ".chm");
    lstrcpyW(NameW + Length - 4, L".chm");

    ok(!pHtmlHelpA(NULL, NameA, HH_DISPLAY_TOPIC, 0), "%lu characters: a window came back\n", (ULONG)Length);
    ok(!pHtmlHelpW(NULL, NameW, HH_DISPLAY_TOPIC, 0), "%lu characters: a window came back\n", (ULONG)Length);
}

static
VOID
TestTopicNumber(SIZE_T Digits)
{
    CHAR CommandLine[512];
    SIZE_T i;
    int Result;

    lstrcpyA(CommandLine, "-mapid ");
    for (i = 0; i < Digits; i++)
        CommandLine[7 + i] = '1';
    lstrcpyA(CommandLine + 7 + Digits, " -decompile");

    Result = pdoWinMain(GetModuleHandleW(NULL), CommandLine);
    ok(Result == 0, "%lu digits: %d\n", (ULONG)Digits, Result);
}

START_TEST(LongNames)
{
    HMODULE Module = LoadLibraryW(L"hhctrl.ocx");

    if (!Module)
    {
        skip("hhctrl.ocx could not be loaded, error %lu\n", GetLastError());
        return;
    }
    pdoWinMain = (DO_WIN_MAIN)GetProcAddress(Module, (LPCSTR)13);
    pHtmlHelpA = (HTML_HELP_A)GetProcAddress(Module, (LPCSTR)14);
    pHtmlHelpW = (HTML_HELP_W)GetProcAddress(Module, (LPCSTR)15);
    if (!pdoWinMain || !pHtmlHelpA || !pHtmlHelpW)
    {
        skip("hhctrl.ocx has no help functions\n");
        return;
    }

    TestFileName(20);
    TestFileName(MAX_PATH - 1);
    TestFileName(MAX_PATH);
    TestFileName(700);

    TestTopicNumber(1);
    TestTopicNumber(9);
    TestTopicNumber(10);
    TestTopicNumber(400);
}
