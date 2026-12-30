/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Validate plain path decomposition
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "path_testlib.h"

START_TEST(splitpath)
{
    static const unsigned char DbcsTrailSlash[] = { 'd', 'i', 'r', 0x82, 0x5c, 'f', 'i', 'l', 'e', '.', 't', 'x', 't', 0 };
    static const struct
    {
        const char *Path;
        const char *Drive;
        const char *Dir;
        const char *Name;
        const char *Ext;
        int Errno;
        unsigned Handler;
    } Cases[] =
    {
        { "", "", "", "", "", 7, 0 },
        { "file", "", "", "file", "", 7, 0 },
        { "file.txt", "", "", "file", ".txt", 7, 0 },
        { ".gitignore", "", "", "", ".gitignore", 7, 0 },
        { "file.", "", "", "file", ".", 7, 0 },
        { "file..txt", "", "", "file.", ".txt", 7, 0 },
        { "C:\\dir\\file.ext", "C:", "\\dir\\", "file", ".ext", 7, 0 },
        { "C:dir/file.ext", "C:", "dir/", "file", ".ext", 7, 0 },
        { "ab:\\dir\\file", "", "ab:\\dir\\", "file", "", 7, 0 },
        { "\\dir\\file.ext", "", "\\dir\\", "file", ".ext", 7, 0 },
        { "/dir/file.ext", "", "/dir/", "file", ".ext", 7, 0 },
        { "dir/sub/file", "", "dir/sub/", "file", "", 7, 0 },
        { "dir\\sub\\", "", "dir\\sub\\", "", "", 7, 0 },
        { "\\", "", "\\", "", "", 7, 0 },
        { "C:", "C:", "", "", "", 7, 0 },
        { "C:\\", "C:", "\\", "", "", 7, 0 },
        { "\\\\server\\share\\dir\\file.ext", "", "\\\\server\\share\\dir\\", "file", ".ext", 7, 0 },
        { "\\\\?\\C:\\dir\\file.ext", "", "\\\\?\\C:\\dir\\", "file", ".ext", 7, 0 },
        { (const char *)DbcsTrailSlash, "", "\x64\x69\x72\x82\x5c", "file", ".txt", 7, 0 },
    };
    static const struct
    {
        const wchar_t *Path;
        const wchar_t *Drive;
        const wchar_t *Dir;
        const wchar_t *Name;
        const wchar_t *Ext;
        int Errno;
        unsigned Handler;
    } WCases[] =
    {
        { L"", L"", L"", L"", L"", 7, 0 },
        { L"file", L"", L"", L"file", L"", 7, 0 },
        { L"file.txt", L"", L"", L"file", L".txt", 7, 0 },
        { L".gitignore", L"", L"", L"", L".gitignore", 7, 0 },
        { L"file.", L"", L"", L"file", L".", 7, 0 },
        { L"file..txt", L"", L"", L"file.", L".txt", 7, 0 },
        { L"C:\\dir\\file.ext", L"C:", L"\\dir\\", L"file", L".ext", 7, 0 },
        { L"C:dir/file.ext", L"C:", L"dir/", L"file", L".ext", 7, 0 },
        { L"ab:\\dir\\file", L"", L"ab:\\dir\\", L"file", L"", 7, 0 },
        { L"\\dir\\file.ext", L"", L"\\dir\\", L"file", L".ext", 7, 0 },
        { L"/dir/file.ext", L"", L"/dir/", L"file", L".ext", 7, 0 },
        { L"dir/sub/file", L"", L"dir/sub/", L"file", L"", 7, 0 },
        { L"dir\\sub\\", L"", L"dir\\sub\\", L"", L"", 7, 0 },
        { L"\\", L"", L"\\", L"", L"", 7, 0 },
        { L"C:", L"C:", L"", L"", L"", 7, 0 },
        { L"C:\\", L"C:", L"\\", L"", L"", 7, 0 },
        { L"\\\\server\\share\\dir\\file.ext", L"", L"\\\\server\\share\\dir\\", L"file", L".ext", 7, 0 },
        { L"\\\\?\\C:\\dir\\file.ext", L"", L"\\\\?\\C:\\dir\\", L"file", L".ext", 7, 0 },
        { L"dir\u3042" L"\\file.txt", L"", L"dir\u3042\\", L"file", L".txt", 7, 0 },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        char Drive[8], Dir[512], Name[512], Ext[64];
        memset(Drive, 'X', sizeof(Drive)); memset(Dir, 'X', sizeof(Dir));
        memset(Name, 'X', sizeof(Name)); memset(Ext, 'X', sizeof(Ext));
        ResetPathState();
        _splitpath(Cases[Index].Path, Drive, Dir, Name, Ext);
        ok_int(errno, Cases[Index].Errno);
        ok_int(PathHandlerCalls, Cases[Index].Handler);
        ok_str(Drive, Cases[Index].Drive);
        ok_str(Dir, Cases[Index].Dir);
        ok_str(Name, Cases[Index].Name);
        ok_str(Ext, Cases[Index].Ext);
    }

    for (Index = 0; Index < ARRAYSIZE(WCases); ++Index)
    {
        wchar_t Drive[8], Dir[512], Name[512], Ext[64];
        memset(Drive, 'X', sizeof(Drive)); memset(Dir, 'X', sizeof(Dir));
        memset(Name, 'X', sizeof(Name)); memset(Ext, 'X', sizeof(Ext));
        ResetPathState();
        _wsplitpath(WCases[Index].Path, Drive, Dir, Name, Ext);
        ok_int(errno, WCases[Index].Errno);
        ok_int(PathHandlerCalls, WCases[Index].Handler);
        ok_wstr(Drive, WCases[Index].Drive);
        ok_wstr(Dir, WCases[Index].Dir);
        ok_wstr(Name, WCases[Index].Name);
        ok_wstr(Ext, WCases[Index].Ext);
    }
}

START_TEST(splitpath_invalid)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(PathInvalidHandler);
    char Drive[8], Dir[512], Name[512], Ext[64];
    wchar_t WDrive[8], WDir[512], WName[512], WExt[64];
    char LongPath[340];
    wchar_t WLongPath[340];
    unsigned int Index;

    memset(Drive, 'X', sizeof(Drive)); memset(Dir, 'X', sizeof(Dir)); memset(Name, 'X', sizeof(Name)); memset(Ext, 'X', sizeof(Ext));
    ResetPathState();
    _splitpath("C:\\dir\\file.ext", NULL, NULL, NULL, NULL);
    ok_int(errno, 7); ok_int(PathHandlerCalls, 0);

    memset(Drive, 'X', sizeof(Drive)); memset(Dir, 'X', sizeof(Dir)); memset(Name, 'X', sizeof(Name)); memset(Ext, 'X', sizeof(Ext));
    ResetPathState();
    _splitpath(NULL, Drive, Dir, Name, Ext);
    ok_int(errno, EINVAL); ok_int(PathHandlerCalls, 1);
    ok_str(Drive, ""); ok_str(Dir, ""); ok_str(Name, ""); ok_str(Ext, "");

    memset(LongPath, 0, sizeof(LongPath)); strcpy(LongPath, "C:\\"); memset(LongPath + 3, 'x', 300); strcat(LongPath, ".ext");
    ResetPathState();
    _splitpath(LongPath, Drive, Dir, Name, Ext);
    ok_int(errno, ERANGE); ok_int(PathHandlerCalls, 0);
    ok_str(Drive, ""); ok_str(Dir, ""); ok_str(Name, ""); ok_str(Ext, "");

    memset(WDrive, 'X', sizeof(WDrive)); memset(WDir, 'X', sizeof(WDir)); memset(WName, 'X', sizeof(WName)); memset(WExt, 'X', sizeof(WExt));
    ResetPathState();
    _wsplitpath(L"C:\\dir\\file.ext", NULL, NULL, NULL, NULL);
    ok_int(errno, 7); ok_int(PathHandlerCalls, 0);

    memset(WDrive, 'X', sizeof(WDrive)); memset(WDir, 'X', sizeof(WDir)); memset(WName, 'X', sizeof(WName)); memset(WExt, 'X', sizeof(WExt));
    ResetPathState();
    _wsplitpath(NULL, WDrive, WDir, WName, WExt);
    ok_int(errno, EINVAL); ok_int(PathHandlerCalls, 1);
    ok_wstr(WDrive, L""); ok_wstr(WDir, L""); ok_wstr(WName, L""); ok_wstr(WExt, L"");

    memset(WLongPath, 0, sizeof(WLongPath)); wcscpy(WLongPath, L"C:\\");
    for (Index = 3; Index < 303; ++Index) WLongPath[Index] = L'x';
    wcscat(WLongPath, L".ext");
    ResetPathState();
    _wsplitpath(WLongPath, WDrive, WDir, WName, WExt);
    ok_int(errno, ERANGE); ok_int(PathHandlerCalls, 0);
    ok_wstr(WDrive, L""); ok_wstr(WDir, L""); ok_wstr(WName, L""); ok_wstr(WExt, L"");
    _set_invalid_parameter_handler(OldHandler);
}

START_TEST(splitpath_dbcs)
{
    static const unsigned char Input[] = { 'd', 'i', 'r', 0x82, 0x5c, 'f', 'i', 'l', 'e', '.', 't', 'x', 't', 0 };
    char Drive[8], Dir[512], Name[512], Ext[64];

    ok_int(_setmbcp(932), 0);
    ok_int(_getmbcp(), 932);
    memset(Drive, 'X', sizeof(Drive)); memset(Dir, 'X', sizeof(Dir)); memset(Name, 'X', sizeof(Name)); memset(Ext, 'X', sizeof(Ext));
    ResetPathState();
    _splitpath((const char *)Input, Drive, Dir, Name, Ext);
    ok_int(errno, 7); ok_int(PathHandlerCalls, 0);
    ok_str(Drive, ""); ok_str(Dir, ""); ok_str(Name, "\x64\x69\x72\x82\x5c\x66\x69\x6c\x65"); ok_str(Ext, ".txt");
    ok_int(_setmbcp(0), 0);
    ok_int(_getmbcp(), 0);
}
