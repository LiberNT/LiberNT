/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream RTF with spaces between font definitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <richedit.h>

static DWORD CALLBACK
ReadRtf(DWORD_PTR Cookie, LPBYTE Buffer, LONG Size, LONG *Read)
{
    const char **Next = (const char **)Cookie;
    LONG Left = (LONG)strlen(*Next);

    *Read = min(Left, Size);
    memcpy(Buffer, *Next, *Read);
    *Next += *Read;
    return 0;
}

static void
CheckFontTable(HWND Edit, const char *Name, const char *Rtf)
{
    EDITSTREAM Stream = { (DWORD_PTR)&Rtf, 0, ReadRtf };
    CHARFORMAT2W Format = { sizeof(Format) };
    WCHAR Text[32] = {0};
    LRESULT Count;

    Count = SendMessageW(Edit, EM_STREAMIN, SF_RTF, (LPARAM)&Stream);
    ok(!Stream.dwError, "%s: stream error %lu\n", Name, Stream.dwError);
    ok(Count == 7, "%s: streamed %Id characters\n", Name, (INT_PTR)Count);
    GetWindowTextW(Edit, Text, ARRAYSIZE(Text));
    ok(!lstrcmpW(Text, L"License"), "%s: text %s\n", Name, wine_dbgstr_w(Text));

    SendMessageW(Edit, EM_SETSEL, 0, -1);
    SendMessageW(Edit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
    ok(Format.dwMask & CFM_FACE, "%s: mask %#lx\n", Name, Format.dwMask);
    ok(!lstrcmpiW(Format.szFaceName, L"Courier New"), "%s: face %s\n", Name, wine_dbgstr_w(Format.szFaceName));
}

START_TEST(FontTable)
{
    HMODULE RichEdit = LoadLibraryW(L"riched20.dll");
    HWND Edit;

    ok(RichEdit != NULL, "LoadLibrary failed with %lu\n", GetLastError());
    if (!RichEdit)
        return;

    Edit = CreateWindowExW(0, RICHEDIT_CLASS20W, L"", WS_POPUP | ES_MULTILINE | ES_READONLY, 0, 0, 200, 60, NULL, NULL, NULL, NULL);
    ok(Edit != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (Edit)
    {
        CheckFontTable(Edit, "adjacent", "{\\rtf1\\ansi{\\fonttbl{\\f0 Arial;}{\\f1 Courier New;}}\\f1 License}");
        CheckFontTable(Edit, "separated", "{\\rtf1\\ansi{\\fonttbl{\\f0 Arial;} {\\f1 Courier New;}}\\f1 License}");
        CheckFontTable(Edit, "padded", "{\\rtf1\\ansi{\\fonttbl   {\\f0 Arial;}  {\\f1 Courier New;}  }\\f1 License}");
        CheckFontTable(Edit, "unbraced", "{\\rtf1\\ansi{\\fonttbl\\f0 Arial;\\f1 Courier New;}\\f1 License}");
        DestroyWindow(Edit);
    }
    FreeLibrary(RichEdit);
}
