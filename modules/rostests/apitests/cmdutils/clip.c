/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the clip utility
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

static BOOL
CheckClip(PCSTR Name, UINT InputCP, UINT OutputCP, const VOID *Input, DWORD Size, DWORD Flags, PCWSTR Expected)
{
    DWORD Result;
    HGLOBAL Data;
    PCWSTR Text;
    size_t Count = wcslen(Expected) + 1, Index;

    if (!SetConsoleCP(InputCP) || !SetConsoleOutputCP(OutputCP))
    {
        skip("%s: cannot set console code pages %u/%u: %lu\n", Name, InputCP, OutputCP, GetLastError());
        return TRUE;
    }

    Result = RunToolBytesWithFlags(L"clip", Input, Size, Flags);
    ok(Result == 0, "%s: exit code %lu, expected zero\n", Name, Result);
    ok(!OutputLength && !Errors[0], "%s: got stdout '%s' and stderr '%s'\n", Name, Output, Errors);
    if (!OpenClipboard(GetConsoleWindow()))
    {
        ok(FALSE, "%s: OpenClipboard failed: %lu\n", Name, GetLastError());
        return FALSE;
    }

    Data = GetClipboardData(CF_UNICODETEXT);
    ok(Data != NULL, "%s: GetClipboardData failed: %lu\n", Name, GetLastError());
    if (Data)
    {
        size_t Available = GlobalSize(Data) / sizeof(WCHAR);

        Text = GlobalLock(Data);
        ok(Text != NULL, "%s: GlobalLock failed: %lu\n", Name, GetLastError());
        if (Text)
        {
            Index = 0;
            while (Index < min(Available, Count) && Text[Index] == Expected[Index])
                ++Index;
            if (Index == Available && Index < Count)
                ok(FALSE, "%s: clipboard text ended at %Iu, expected %Iu code units\n", Name, Index, Count);
            else
                ok(Index == Count, "%s: clipboard text differs at %Iu: got %#x, expected %#x\n",
                   Name, Index, Index < Count ? Text[Index] : 0, Index < Count ? Expected[Index] : 0);
            GlobalUnlock(Data);
        }
    }
    ok(EmptyClipboard(), "%s: EmptyClipboard failed: %lu\n", Name, GetLastError());
    ok(CloseClipboard(), "%s: CloseClipboard failed: %lu\n", Name, GetLastError());
    return TRUE;
}

START_TEST(clip)
{
    static const CHAR Plain[] = "row\r\n";
    static const CHAR Oem[] = "\x82 row\r\n";
    static const CHAR Utf8[] = "\xc3\xa9 row\r\n";
    static const CHAR Utf8BOM[] = "\xef\xbb\xbf\xc3\xa9 row\r\n";
    static const WCHAR Utf16[] = { 0x00e9, ' ', 'r', 'o', 'w', '\r', '\n' };
    static const WCHAR Utf16BOM[] = { 0xfeff, 0x00e9, ' ', 'r', 'o', 'w', '\r', '\n' };
    static const CHAR Embedded[] = "a\0b\r\n";
    static const struct
    {
        PCSTR Name;
        UINT InputCP, OutputCP;
        const VOID *Input;
        DWORD Size;
        PCWSTR Expected;
    } Tests[] =
    {
        { "ASCII", 437, 437, Plain, sizeof(Plain) - 1, L"row\r\n" },
        { "OEM 437", 437, 437, Oem, sizeof(Oem) - 1, L"\x00e9 row\r\n" },
        { "1252 output page", 437, 1252, Oem, sizeof(Oem) - 1, L"\x201a row\r\n" },
        { "1252 input page", 1252, 437, Oem, sizeof(Oem) - 1, L"\x00e9 row\r\n" },
        { "UTF-8 output page", 437, CP_UTF8, Utf8, sizeof(Utf8) - 1, L"\x00e9 row\r\n" },
        { "UTF-8 input page", CP_UTF8, 437, Utf8, sizeof(Utf8) - 1, L"\x251c\x2310 row\r\n" },
        { "UTF-8 marker under OEM 437", 437, 437, Utf8BOM, sizeof(Utf8BOM) - 1,
          L"\x2229\x2557\x2510\x251c\x2310 row\r\n" },
        { "UTF-16 input", 437, CP_UTF8, Utf16, sizeof(Utf16), L"\x00e9 row\r\n" },
        { "UTF-16 input with BOM", 437, CP_UTF8, Utf16BOM, sizeof(Utf16BOM), L"\xfeff\x00e9 row\r\n" },
        { "Embedded NUL", 437, 437, Embedded, sizeof(Embedded) - 1, L"a" },
        { "Empty input", 437, 437, NULL, 0, L"" },
    };
    UINT InputCP = GetConsoleCP(), OutputCP = GetConsoleOutputCP(), Index;
    CHAR Chunked[4099];
    WCHAR Expected[4099], Detached[ARRAYSIZE(Oem)];
    DWORD Result;

    if (!InputCP || !OutputCP)
    {
        skip("An attached console is required\n");
        return;
    }
    if (!OpenClipboard(GetConsoleWindow()))
    {
        skip("Clipboard is unavailable: %lu\n", GetLastError());
        return;
    }
    if (CountClipboardFormats())
    {
        skip("Clipboard contains data\n");
        CloseClipboard();
        return;
    }
    CloseClipboard();

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        if (!CheckClip(Tests[Index].Name, Tests[Index].InputCP, Tests[Index].OutputCP,
                       Tests[Index].Input, Tests[Index].Size, 0, Tests[Index].Expected))
            break;
    }

    if (Index == ARRAYSIZE(Tests))
    {
        memset(Chunked, 'a', 4095);
        memcpy(Chunked + 4095, "\xc3\xa9\r\n", 4);
        for (Index = 0; Index < 4095; ++Index)
            Expected[Index] = L'a';
        wcscpy(Expected + 4095, L"\x00e9\r\n");
        if (CheckClip("UTF-8 across input chunks", 437, CP_UTF8, Chunked, sizeof(Chunked), 0, Expected))
        {
            int Length = MultiByteToWideChar(CP_ACP, 0, Oem, -1, Detached, ARRAYSIZE(Detached));

            ok(Length > 0, "Could not prepare detached input text: %lu\n", GetLastError());
            if (Length > 0)
                CheckClip("Detached ANSI code page", 437, CP_UTF8, Oem, sizeof(Oem) - 1, DETACHED_PROCESS, Detached);
        }
    }

    ok(SetConsoleCP(InputCP), "Cannot restore input code page: %lu\n", GetLastError());
    ok(SetConsoleOutputCP(OutputCP), "Cannot restore output code page: %lu\n", GetLastError());

    Result = RunTool(L"clip", L"/?", NULL);
    ok(!Result && OutputLength && !Errors[0], "clip /? returned %lu: %s\n", Result, Errors);
    Result = RunTool(L"clip", L"/x", NULL);
    ok(Result == 1 && !OutputLength && strstr(Errors, "/x"), "clip /x returned %lu: %s\n", Result, Errors);
    ok(!CountClipboardFormats(), "A switch changed the contents of the clipboard\n");
}
