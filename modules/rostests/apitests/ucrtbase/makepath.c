/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Validate plain path composition
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "path_testlib.h"

START_TEST(makepath)
{
    static const unsigned char DbcsDir[] = { 'd', 'i', 'r', 0x82, 0x5c, 0 };
    static const struct { const char *Drive, *Dir, *Name, *Ext; int Errno; unsigned Handler; const char *Expected; } Cases[] =
    {
        { NULL, NULL, NULL, NULL, 7, 0, "" },
        { "", "", "", "", 7, 0, "" },
        { "C", "\\dir\\sub\\", "file", ".txt", 7, 0, "C:\\dir\\sub\\file.txt" },
        { "C:", "dir", "file", "txt", 7, 0, "C:dir\\file.txt" },
        { "ab", "dir", "file", "txt", 7, 0, "a:dir\\file.txt" },
        { NULL, "dir", "file", "txt", 7, 0, "dir\\file.txt" },
        { NULL, "dir/", "file", "txt", 7, 0, "dir/file.txt" },
        { NULL, "dir\\", "file", "txt", 7, 0, "dir\\file.txt" },
        { NULL, "/", "file", "txt", 7, 0, "/file.txt" },
        { NULL, "\\", "file", "txt", 7, 0, "\\file.txt" },
        { NULL, NULL, "file", NULL, 7, 0, "file" },
        { NULL, NULL, "file", "", 7, 0, "file" },
        { "C", "dir", NULL, "txt", 7, 0, "C:dir\\.txt" },
        { NULL, NULL, NULL, "txt", 7, 0, ".txt" },
        { NULL, NULL, "file", ".", 7, 0, "file." },
        { "C:", "", "file", ".txt", 7, 0, "C:file.txt" },
        { NULL, (const char *)DbcsDir, "file", "txt", 7, 0, "\x64\x69\x72\x82\x5c\x66\x69\x6c\x65\x2e\x74\x78\x74" },
    };
    static const struct { const wchar_t *Drive, *Dir, *Name, *Ext; int Errno; unsigned Handler; const wchar_t *Expected; } WCases[] =
    {
        { NULL, NULL, NULL, NULL, 7, 0, L"" },
        { L"", L"", L"", L"", 7, 0, L"" },
        { L"C", L"\\dir\\sub\\", L"file", L".txt", 7, 0, L"C:\\dir\\sub\\file.txt" },
        { L"C:", L"dir", L"file", L"txt", 7, 0, L"C:dir\\file.txt" },
        { L"ab", L"dir", L"file", L"txt", 7, 0, L"a:dir\\file.txt" },
        { NULL, L"dir", L"file", L"txt", 7, 0, L"dir\\file.txt" },
        { NULL, L"dir/", L"file", L"txt", 7, 0, L"dir/file.txt" },
        { NULL, L"dir\\", L"file", L"txt", 7, 0, L"dir\\file.txt" },
        { NULL, L"/", L"file", L"txt", 7, 0, L"/file.txt" },
        { NULL, L"\\", L"file", L"txt", 7, 0, L"\\file.txt" },
        { NULL, NULL, L"file", NULL, 7, 0, L"file" },
        { NULL, NULL, L"file", L"", 7, 0, L"file" },
        { L"C", L"dir", NULL, L"txt", 7, 0, L"C:dir\\.txt" },
        { NULL, NULL, NULL, L"txt", 7, 0, L".txt" },
        { NULL, NULL, L"file", L".", 7, 0, L"file." },
        { L"C:", L"", L"file", L".txt", 7, 0, L"C:file.txt" },
        { NULL, L"dir\u3042", L"file", L"txt", 7, 0, L"dir\u3042\\file.txt" },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        char Result[1024];
        memset(Result, 'X', sizeof(Result));
        ResetPathState();
        _makepath(Result, Cases[Index].Drive, Cases[Index].Dir, Cases[Index].Name, Cases[Index].Ext);
        ok_int(errno, Cases[Index].Errno);
        ok_int(PathHandlerCalls, Cases[Index].Handler);
        ok_str(Result, Cases[Index].Expected);
    }

    for (Index = 0; Index < ARRAYSIZE(WCases); ++Index)
    {
        wchar_t Result[1024];
        memset(Result, 'X', sizeof(Result));
        ResetPathState();
        _wmakepath(Result, WCases[Index].Drive, WCases[Index].Dir, WCases[Index].Name, WCases[Index].Ext);
        ok_int(errno, WCases[Index].Errno);
        ok_int(PathHandlerCalls, WCases[Index].Handler);
        ok_wstr(Result, WCases[Index].Expected);
    }
}

START_TEST(makepath_invalid)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(PathInvalidHandler);

    ResetPathState();
    _makepath(NULL, "C", "dir", "file", "txt");
    ok_int(errno, EINVAL);
    ok_int(PathHandlerCalls, 1);

    ResetPathState();
    _wmakepath(NULL, L"C", L"dir", L"file", L"txt");
    ok_int(errno, EINVAL);
    ok_int(PathHandlerCalls, 1);
    _set_invalid_parameter_handler(OldHandler);
}

START_TEST(makepath_dbcs)
{
    static const unsigned char Dir[] = { 'd', 'i', 'r', 0x82, 0x5c, 0 };
    char Result[1024];

    ok_int(_setmbcp(932), 0);
    memset(Result, 'X', sizeof(Result));
    ResetPathState();
    _makepath(Result, NULL, (const char *)Dir, "file", "txt");
    ok_int(errno, 7);
    ok_int(PathHandlerCalls, 0);
    ok_str(Result, "\x64\x69\x72\x82\x5c\x5c\x66\x69\x6c\x65\x2e\x74\x78\x74");
    ok_int(_setmbcp(0), 0);
}
