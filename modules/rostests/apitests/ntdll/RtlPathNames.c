/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Full, relative and NT path names, the current directory and file searches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _NAME_TEST
{
    PCWSTR Name;
    ULONG Type;
    ULONG Device;
    PCWSTR FullPath;
    LONG FilePart;
    ULONG Needed;
    NTSTATUS NtStatus;
    PCWSTR NtPath;
    LONG NtFilePart;
    LONG Relative;
    NTSTATUS ElementStatus;
    ULONG WithoutElement;
    ULONG WithoutSeparators;
} NAME_TEST;

/* S: stands for the system drive. The current directory is S:\Windows\System32, there is no drive Q: */
static const NAME_TEST NameTests[] =
{
    { L"", 5, 0x0, NULL, -1, 0x0, 0xc0000033, NULL, -1, -1, 0x0, 0, 0 },
    { L"a\\", 5, 0x0, L"S:\\Windows\\System32\\a\\", -1, 0x2e, 0x0, L"\\?\?\\S:\\Windows\\System32\\a\\", -1, 24, 0xc000000d, 0, 1 },
    { L"a ", 5, 0x0, L"S:\\Windows\\System32\\a", 20, 0x2e, 0x0, L"\\?\?\\S:\\Windows\\System32\\a", 24, 24, 0xc000000d, 0, 2 },
    { L"COM9.x.y", 5, 0x0, L"S:\\Windows\\System32\\COM9.x.y", 20, 0x3a, 0x0, L"\\?\?\\S:\\Windows\\System32\\COM9.x.y", 24, 24, 0xc000000d, 0, 8 },
    { L"nul\\a", 5, 0x0, L"S:\\Windows\\System32\\nul\\a", 24, 0x34, 0x0, L"\\?\?\\S:\\Windows\\System32\\nul\\a", 28, 24, 0xc000000d, 0, 5 },
    { L"a\\..  \\b", 5, 0x0, L"S:\\Windows\\System32\\a\\..  \\b", 27, 0x3a, 0x0, L"\\?\?\\S:\\Windows\\System32\\a\\..  \\b", 31, 24, 0xc000000d, 0, 8 },
    { L"a\\b.", 5, 0x0, L"S:\\Windows\\System32\\a\\b", 22, 0x32, 0x0, L"\\?\?\\S:\\Windows\\System32\\a\\b", 26, 24, 0xc000000d, 0, 4 },
    { L"a\\/b//c", 5, 0x0, L"S:\\Windows\\System32\\a\\b\\c", 24, 0x38, 0x0, L"\\?\?\\S:\\Windows\\System32\\a\\b\\c", 28, 24, 0xc000000d, 0, 7 },
    { L"S:aus:x", 3, 0x0, L"S:\\Windows\\System32\\aus:x", 20, 0x34, 0x0, L"\\?\?\\S:\\Windows\\System32\\aus:x", 24, -1, 0xc000000d, 0, 7 },
    { L"S:\\.", 2, 0x0, L"S:\\", -1, 0xa, 0x0, L"\\?\?\\S:\\", -1, -1, 0x0, 3, 4 },
    { L"S:\\a\\...\\b", 2, 0x0, L"S:\\a\\...\\b", 9, 0x16, 0x0, L"\\?\?\\S:\\a\\...\\b", 13, -1, 0x0, 9, 10 },
    { L"s:/a ", 2, 0x0, L"s:\\a", 3, 0xc, 0x0, L"\\?\?\\s:\\a", 7, -1, 0x0, 3, 5 },
    { L"s:/a*?", 2, 0x0, L"s:\\a*?", 3, 0xe, 0x0, L"\\?\?\\s:\\a*?", 7, -1, 0x0, 3, 6 },
    { L"\\a\\b", 4, 0x0, L"S:\\a\\b", 5, 0xe, 0x0, L"\\?\?\\S:\\a\\b", 9, -1, 0x0, 3, 4 },
    { L"\\..", 4, 0x0, L"S:\\", -1, 0xc, 0x0, L"\\?\?\\S:\\", -1, -1, 0x0, 0, 3 },
    { L"\\a ", 4, 0x0, L"S:\\a", 3, 0xc, 0x0, L"\\?\?\\S:\\a", 7, -1, 0x0, 0, 3 },
    { L"\\. .", 4, 0x0, L"S:\\", -1, 0xe, 0x0, L"\\?\?\\S:\\", -1, -1, 0x0, 0, 4 },
    { L"\\com\xb2" L".t", 4, 0x0, L"S:\\com\xb2" L".t", 3, 0x14, 0x0, L"\\?\?\\S:\\com\xb2" L".t", 7, -1, 0x0, 0, 7 },
    { L"\\prn.", 4, 0x0, L"S:\\prn", 3, 0x10, 0x0, L"\\?\?\\S:\\prn", 7, -1, 0x0, 0, 5 },
    { L"\\nul/", 4, 0x0, L"S:\\nul\\", -1, 0x10, 0x0, L"\\?\?\\S:\\nul\\", -1, -1, 0x0, 0, 4 },
    { L"\\a\\...\\b", 4, 0x0, L"S:\\a\\...\\b", 9, 0x16, 0x0, L"\\?\?\\S:\\a\\...\\b", 13, -1, 0x0, 7, 8 },
    { L"\\a:nul", 4, 0x0, L"S:\\a:nul", 3, 0x12, 0x0, L"\\?\?\\S:\\a:nul", 7, -1, 0x0, 0, 6 },
    { L"\\a\\.\\", 4, 0x0, L"S:\\a\\", -1, 0x10, 0x0, L"\\?\?\\S:\\a\\", -1, -1, 0x0, 3, 4 },
    { L"/a\\b", 4, 0x0, L"S:\\a\\b", 5, 0xe, 0x0, L"\\?\?\\S:\\a\\b", 9, -1, 0x0, 3, 4 },
    { L"/..", 4, 0x0, L"S:\\", -1, 0xc, 0x0, L"\\?\?\\S:\\", -1, -1, 0x0, 0, 3 },
    { L"/a. .", 4, 0x0, L"S:\\a", 3, 0x10, 0x0, L"\\?\?\\S:\\a", 7, -1, 0x0, 0, 5 },
    { L"/NUL.txt", 4, 0x0, L"S:\\NUL.txt", 3, 0x16, 0x0, L"\\?\?\\S:\\NUL.txt", 7, -1, 0x0, 0, 8 },
    { L"/com\xb2" L".t", 4, 0x0, L"S:\\com\xb2" L".t", 3, 0x14, 0x0, L"\\?\?\\S:\\com\xb2" L".t", 7, -1, 0x0, 0, 7 },
    { L"/prn.", 4, 0x0, L"S:\\prn", 3, 0x10, 0x0, L"\\?\?\\S:\\prn", 7, -1, 0x0, 0, 5 },
    { L"/nul/", 4, 0x0, L"S:\\nul\\", -1, 0x10, 0x0, L"\\?\?\\S:\\nul\\", -1, -1, 0x0, 0, 4 },
    { L"/a\\...\\b", 4, 0x0, L"S:\\a\\...\\b", 9, 0x16, 0x0, L"\\?\?\\S:\\a\\...\\b", 13, -1, 0x0, 7, 8 },
    { L"/a:nul", 4, 0x0, L"S:\\a:nul", 3, 0x12, 0x0, L"\\?\?\\S:\\a:nul", 7, -1, 0x0, 0, 6 },
    { L"/a\\.\\", 4, 0x0, L"S:\\a\\", -1, 0x10, 0x0, L"\\?\?\\S:\\a\\", -1, -1, 0x0, 3, 4 },
    { L"\\\\a\\\\b", 1, 0x0, L"\\\\a\\b", 4, 0xe, 0x0, L"\\?\?\\UNC\\a\\b", 10, -1, 0x0, 4, 6 },
    { L"\\\\a..", 1, 0x0, L"\\\\a", -1, 0xc, 0x0, L"\\?\?\\UNC\\a", -1, -1, 0x0, 0, 5 },
    { L"\\\\nul", 1, 0x0, L"\\\\nul", -1, 0xc, 0x0, L"\\?\?\\UNC\\nul", -1, -1, 0x0, 0, 5 },
    { L"\\\\COM9.x.y", 1, 0x0, L"\\\\COM9.x.y", -1, 0x16, 0x0, L"\\?\?\\UNC\\COM9.x.y", -1, -1, 0x0, 0, 10 },
    { L"\\\\CONOUT$", 1, 0x0, L"\\\\CONOUT$", -1, 0x14, 0x0, L"\\?\?\\UNC\\CONOUT$", -1, -1, 0x0, 0, 9 },
    { L"\\\\lpt\xb3" L":", 1, 0x0, L"\\\\lpt\xb3" L":", -1, 0x10, 0x0, L"\\?\?\\UNC\\lpt\xb3" L":", -1, -1, 0x0, 0, 7 },
    { L"\\\\a*?", 1, 0x0, L"\\\\a*?", -1, 0xc, 0x0, L"\\?\?\\UNC\\a*?", -1, -1, 0x0, 0, 5 },
    { L"\\\\a\\b. ", 1, 0x0, L"\\\\a\\b", -1, 0x10, 0x0, L"\\?\?\\UNC\\a\\b", -1, -1, 0x0, 4, 7 },
    { L"\\\\..\\", 1, 0x0, L"\\\\..\\", -1, 0xc, 0x0, L"\\?\?\\UNC\\..\\", -1, -1, 0x0, 0, 4 },
    { L"//.", 7, 0x0, L"\\\\.\\", -1, 0xa, 0x0, L"\\?\?\\", -1, -1, 0x0, 0, 3 },
    { L"//a ", 1, 0x0, L"\\\\a", -1, 0xa, 0x0, L"\\?\?\\UNC\\a", -1, -1, 0x0, 0, 4 },
    { L"//nul", 1, 0x0, L"\\\\nul", -1, 0xc, 0x0, L"\\?\?\\UNC\\nul", -1, -1, 0x0, 0, 5 },
    { L"//COM9.x.y", 1, 0x0, L"\\\\COM9.x.y", -1, 0x16, 0x0, L"\\?\?\\UNC\\COM9.x.y", -1, -1, 0x0, 0, 10 },
    { L"//CONOUT$", 1, 0x0, L"\\\\CONOUT$", -1, 0x14, 0x0, L"\\?\?\\UNC\\CONOUT$", -1, -1, 0x0, 0, 9 },
    { L"//lpt\xb3" L":", 1, 0x0, L"\\\\lpt\xb3" L":", -1, 0x10, 0x0, L"\\?\?\\UNC\\lpt\xb3" L":", -1, -1, 0x0, 0, 7 },
    { L"//a\\b\\..\\", 1, 0x0, L"\\\\a\\b\\", -1, 0x14, 0x0, L"\\?\?\\UNC\\a\\b\\", -1, -1, 0x0, 6, 8 },
    { L"//a:nul", 1, 0x0, L"\\\\a:nul", -1, 0x10, 0x0, L"\\?\?\\UNC\\a:nul", -1, -1, 0x0, 0, 7 },
    { L"//.\\", 6, 0x0, L"\\\\.\\", -1, 0xa, 0x0, L"\\?\?\\", -1, -1, 0x0, 0, 3 },
    { L"\\\\.\\a\\\\b", 6, 0x0, L"\\\\.\\a\\b", 6, 0x12, 0x0, L"\\?\?\\a\\b", 6, -1, 0x0, 6, 8 },
    { L"\\\\.\\a.", 6, 0x0, L"\\\\.\\a", 4, 0xe, 0x0, L"\\?\?\\a", 4, -1, 0x0, 4, 6 },
    { L"\\\\.\\a \\b", 6, 0x0, L"\\\\.\\a \\b", 7, 0x12, 0x0, L"\\?\?\\a \\b", 7, -1, 0x0, 7, 8 },
    { L"\\\\.\\nul:", 6, 0x0, L"\\\\.\\nul:", 4, 0x12, 0x0, L"\\?\?\\nul:", 4, -1, 0x0, 4, 8 },
    { L"\\\\.\\com\xb9" L"", 6, 0x0, L"\\\\.\\com\xb9" L"", 4, 0x12, 0x0, L"\\?\?\\com\xb9" L"", 4, -1, 0x0, 4, 8 },
    { L"\\\\.\\con", 6, 0x0, L"\\\\.\\con", 4, 0x10, 0x0, L"\\?\?\\con", 4, -1, 0x0, 4, 7 },
    { L"\\\\.\\nul\\a", 6, 0x0, L"\\\\.\\nul\\a", 8, 0x14, 0x0, L"\\?\?\\nul\\a", 8, -1, 0x0, 8, 9 },
    { L"\\\\.\\a\\.\\b", 6, 0x0, L"\\\\.\\a\\b", 6, 0x14, 0x0, L"\\?\?\\a\\b", 6, -1, 0x0, 8, 9 },
    { L"\\\\.\\nul .txt", 6, 0x0, L"\\\\.\\nul .txt", 4, 0x1a, 0x0, L"\\?\?\\nul .txt", 4, -1, 0x0, 4, 12 },
    { L"\\\\.\\a\\b\\\\", 6, 0x0, L"\\\\.\\a\\b\\", -1, 0x14, 0x0, L"\\?\?\\a\\b\\", -1, -1, 0x0, 6, 7 },
    { L"\\\\.\\\\", 6, 0x0, L"\\\\.\\", -1, 0xc, 0x0, L"\\?\?\\", -1, -1, 0x0, 0, 3 },
    { L"\\\\?\\", 6, 0x0, L"\\\\?\\", -1, 0xa, 0x0, L"\\?\?\\", -1, -1, 0x0, 0, 3 },
    { L"\\\\?\\aus:x", 6, 0x0, L"\\\\?\\aus:x", 4, 0x14, 0x0, L"\\?\?\\aus:x", 4, -1, 0xc000000d, 0, 9 },
    { L"\\\\?\\a\\ ", 6, 0x0, L"\\\\?\\a\\", -1, 0x10, 0x0, L"\\?\?\\a\\ ", 6, -1, 0xc000000d, 0, 7 },
    { L"\\?\?\\a\\", 4, 0x0, L"S:\\?\?\\a\\", -1, 0x12, 0x0, L"\\?\?\\a\\", -1, -1, 0x0, 4, 5 },
    { L"\\?\?\\a\\..\\..\\b", 4, 0x0, L"S:\\b", 3, 0x20, 0x0, L"\\?\?\\a\\..\\..\\b", 12, -1, 0x0, 12, 13 },
    { L"\\?\?\\a \\b", 4, 0x0, L"S:\\?\?\\a \\b", 9, 0x16, 0x0, L"\\?\?\\a \\b", 7, -1, 0x0, 7, 8 },
    { L"\\?\?\\COM9.x.y", 4, 0x0, L"S:\\?\?\\COM9.x.y", 6, 0x1e, 0x0, L"\\?\?\\COM9.x.y", 4, -1, 0x0, 4, 12 },
    { L"\\?\?\\CONOUT$", 4, 0x0, L"S:\\?\?\\CONOUT$", 6, 0x1c, 0x0, L"\\?\?\\CONOUT$", 4, -1, 0x0, 4, 11 },
    { L"\\?\?\\lpt\xb3" L":", 4, 0x0, L"S:\\?\?\\lpt\xb3" L":", 6, 0x18, 0x0, L"\\?\?\\lpt\xb3" L":", 4, -1, 0x0, 4, 9 },
    { L"\\?\?\\..\\..\\..\\a", 4, 0x0, L"S:\\a", 3, 0x22, 0x0, L"\\?\?\\..\\..\\..\\a", 13, -1, 0x0, 13, 14 },
    { L"\\?\?\\a*?", 4, 0x0, L"S:\\?\?\\a*?", 6, 0x14, 0x0, L"\\?\?\\a*?", 4, -1, 0x0, 4, 7 },
    { L"\\?\?\\ a", 4, 0x0, L"S:\\?\?\\ a", 6, 0x12, 0x0, L"\\?\?\\ a", 4, -1, 0x0, 4, 6 },
    { L"\\?\?\\..\\", 4, 0x0, L"S:\\", -1, 0x14, 0x0, L"\\?\?\\..\\", -1, -1, 0x0, 4, 6 },
    { L"\\\\.a.", 1, 0x0, L"\\\\.a", -1, 0xc, 0x0, L"\\?\?\\UNC\\.a", -1, -1, 0x0, 0, 5 },
    { L"\\\\.. .", 1, 0x0, L"\\\\", -1, 0xe, 0x0, L"\\?\?\\UNC\\", -1, -1, 0x0, 0, 6 },
    { L"\\\\.com1", 1, 0x0, L"\\\\.com1", -1, 0x10, 0x0, L"\\?\?\\UNC\\.com1", -1, -1, 0x0, 0, 7 },
    { L"\\\\.conin$", 1, 0x0, L"\\\\.conin$", -1, 0x14, 0x0, L"\\?\?\\UNC\\.conin$", -1, -1, 0x0, 0, 9 },
    { L"\\\\.lpt9:", 1, 0x0, L"\\\\.lpt9:", -1, 0x12, 0x0, L"\\?\?\\UNC\\.lpt9:", -1, -1, 0x0, 0, 8 },
    { L"\\\\.a\\b\\..\\", 1, 0x0, L"\\\\.a\\b\\", -1, 0x16, 0x0, L"\\?\?\\UNC\\.a\\b\\", -1, -1, 0x0, 7, 9 },
    { L"\\\\.a:nul", 1, 0x0, L"\\\\.a:nul", -1, 0x12, 0x0, L"\\?\?\\UNC\\.a:nul", -1, -1, 0x0, 0, 8 },
    { L"\\\\...\\", 1, 0x0, L"\\\\...\\", -1, 0xe, 0x0, L"\\?\?\\UNC\\...\\", -1, -1, 0x0, 0, 5 },
    { L"\\\\?.", 1, 0x0, L"\\\\?", -1, 0xa, 0x0, L"\\?\?\\\\\\?", -1, -1, 0x0, 0, 4 },
    { L"\\\\?a..", 1, 0x0, L"\\\\?a", -1, 0xe, 0x0, L"\\?\?\\UNC\\?a", -1, -1, 0x0, 0, 6 },
    { L"\\\\?nul", 1, 0x0, L"\\\\?nul", -1, 0xe, 0x0, L"\\?\?\\UNC\\?nul", -1, -1, 0x0, 0, 6 },
    { L"\\\\?com1", 1, 0x0, L"\\\\?com1", -1, 0x10, 0x0, L"\\?\?\\UNC\\?com1", -1, -1, 0x0, 0, 7 },
    { L"\\\\?conin$", 1, 0x0, L"\\\\?conin$", -1, 0x14, 0x0, L"\\?\?\\UNC\\?conin$", -1, -1, 0x0, 0, 9 },
    { L"\\\\?lpt9:", 1, 0x0, L"\\\\?lpt9:", -1, 0x12, 0x0, L"\\?\?\\UNC\\?lpt9:", -1, -1, 0x0, 0, 8 },
    { L"\\\\?a*?", 1, 0x0, L"\\\\?a*?", -1, 0xe, 0x0, L"\\?\?\\UNC\\?a*?", -1, -1, 0x0, 0, 6 },
    { L"\\\\?a\\b\\\\", 1, 0x0, L"\\\\?a\\b\\", -1, 0x12, 0x0, L"\\?\?\\UNC\\?a\\b\\", -1, -1, 0x0, 5, 6 },
    { L"\\\\?.\\", 1, 0x0, L"\\\\?.\\", -1, 0xc, 0x0, L"\\?\?\\UNC\\?.\\", -1, -1, 0x0, 0, 4 },
    { L"//./a/b", 6, 0x0, L"\\\\.\\a\\b", 6, 0x10, 0x0, L"\\?\?\\a\\b", 6, -1, 0x0, 6, 7 },
    { L"//./a\\..", 6, 0x0, L"\\\\.\\", -1, 0x12, 0x0, L"\\?\?\\", -1, -1, 0x0, 6, 8 },
    { L"//./a. .", 6, 0x0, L"\\\\.\\a", 4, 0x12, 0x0, L"\\?\?\\a", 4, -1, 0x0, 4, 8 },
    { L"//./nul", 6, 0x0, L"\\\\.\\nul", 4, 0x10, 0x0, L"\\?\?\\nul", 4, -1, 0x0, 4, 7 },
    { L"//./com1", 6, 0x0, L"\\\\.\\com1", 4, 0x12, 0x0, L"\\?\?\\com1", 4, -1, 0x0, 4, 8 },
    { L"//./conin$", 6, 0x0, L"\\\\.\\conin$", 4, 0x16, 0x0, L"\\?\?\\conin$", 4, -1, 0x0, 4, 10 },
    { L"//./lpt9:", 6, 0x0, L"\\\\.\\lpt9:", 4, 0x14, 0x0, L"\\?\?\\lpt9:", 4, -1, 0x0, 4, 9 },
    { L"//./..\\a", 6, 0x0, L"\\\\.\\a", 4, 0x12, 0x0, L"\\?\?\\a", 4, -1, 0x0, 7, 8 },
    { L"//./a\\b\\..\\", 6, 0x0, L"\\\\.\\a\\", -1, 0x18, 0x0, L"\\?\?\\a\\", -1, -1, 0x0, 8, 10 },
    { L"//./a:b\\nul", 6, 0x0, L"\\\\.\\a:b\\nul", 8, 0x18, 0x0, L"\\?\?\\a:b\\nul", 8, -1, 0x0, 8, 11 },
    { L"//./a\\ ", 6, 0x0, L"\\\\.\\a\\", -1, 0x10, 0x0, L"\\?\?\\a\\", -1, -1, 0x0, 6, 7 },
    { L"//./.\\", 6, 0x0, L"\\\\.\\", -1, 0xe, 0x0, L"\\?\?\\", -1, -1, 0x0, 4, 5 },
    { L"//?/a/b", 6, 0x0, L"\\\\?\\a\\b", 6, 0x10, 0x0, L"\\?\?\\a\\b", 6, -1, 0x0, 6, 7 },
    { L"//?/a\\..", 6, 0x0, L"\\\\?\\", -1, 0x12, 0x0, L"\\?\?\\", -1, -1, 0x0, 6, 8 },
    { L"//?/a. .", 6, 0x0, L"\\\\?\\a", 4, 0x12, 0x0, L"\\?\?\\a", 4, -1, 0x0, 4, 8 },
    { L"//?/nul", 6, 0x0, L"\\\\?\\nul", 4, 0x10, 0x0, L"\\?\?\\nul", 4, -1, 0x0, 4, 7 },
    { L"//?/com1", 6, 0x0, L"\\\\?\\com1", 4, 0x12, 0x0, L"\\?\?\\com1", 4, -1, 0x0, 4, 8 },
    { L"//?/conin$", 6, 0x0, L"\\\\?\\conin$", 4, 0x16, 0x0, L"\\?\?\\conin$", 4, -1, 0x0, 4, 10 },
    { L"//?/lpt9:", 6, 0x0, L"\\\\?\\lpt9:", 4, 0x14, 0x0, L"\\?\?\\lpt9:", 4, -1, 0x0, 4, 9 },
    { L"//?/..\\a", 6, 0x0, L"\\\\?\\a", 4, 0x12, 0x0, L"\\?\?\\a", 4, -1, 0x0, 7, 8 },
    { L"//?/a\\b\\..\\", 6, 0x0, L"\\\\?\\a\\", -1, 0x18, 0x0, L"\\?\?\\a\\", -1, -1, 0x0, 8, 10 },
    { L"//?/a:b\\nul", 6, 0x0, L"\\\\?\\a:b\\nul", 8, 0x18, 0x0, L"\\?\?\\a:b\\nul", 8, -1, 0x0, 8, 11 },
    { L"//?/a\\ ", 6, 0x0, L"\\\\?\\a\\", -1, 0x10, 0x0, L"\\?\?\\a\\", -1, -1, 0x0, 6, 7 },
    { L"//?/.\\", 6, 0x0, L"\\\\?\\", -1, 0xe, 0x0, L"\\?\?\\", -1, -1, 0x0, 4, 5 },
    { L"\\/.\\a/b", 6, 0x0, L"\\\\.\\a\\b", 6, 0x10, 0x0, L"\\?\?\\a\\b", 6, -1, 0x0, 6, 7 },
    { L"\\/.\\a\\..", 6, 0x0, L"\\\\.\\", -1, 0x12, 0x0, L"\\?\?\\", -1, -1, 0x0, 6, 8 },
    { L"\\/.\\a. .", 6, 0x0, L"\\\\.\\a", 4, 0x12, 0x0, L"\\?\?\\a", 4, -1, 0x0, 4, 8 },
    { L"\\/.\\nul", 6, 0x0, L"\\\\.\\nul", 4, 0x10, 0x0, L"\\?\?\\nul", 4, -1, 0x0, 4, 7 },
    { L"\\/.\\com1", 6, 0x0, L"\\\\.\\com1", 4, 0x12, 0x0, L"\\?\?\\com1", 4, -1, 0x0, 4, 8 },
    { L"\\/.\\conin$", 6, 0x0, L"\\\\.\\conin$", 4, 0x16, 0x0, L"\\?\?\\conin$", 4, -1, 0x0, 4, 10 },
    { L"\\/.\\lpt9:", 6, 0x0, L"\\\\.\\lpt9:", 4, 0x14, 0x0, L"\\?\?\\lpt9:", 4, -1, 0x0, 4, 9 },
    { L"\\/.\\..\\a", 6, 0x0, L"\\\\.\\a", 4, 0x12, 0x0, L"\\?\?\\a", 4, -1, 0x0, 7, 8 },
    { L"\\/.\\a\\b\\..\\", 6, 0x0, L"\\\\.\\a\\", -1, 0x18, 0x0, L"\\?\?\\a\\", -1, -1, 0x0, 8, 10 },
    { L"\\/.\\a:b\\nul", 6, 0x0, L"\\\\.\\a:b\\nul", 8, 0x18, 0x0, L"\\?\?\\a:b\\nul", 8, -1, 0x0, 8, 11 },
    { L"\\/.\\a\\ ", 6, 0x0, L"\\\\.\\a\\", -1, 0x10, 0x0, L"\\?\?\\a\\", -1, -1, 0x0, 6, 7 },
    { L"\\/.\\.\\", 6, 0x0, L"\\\\.\\", -1, 0xe, 0x0, L"\\?\?\\", -1, -1, 0x0, 4, 5 },
    { L"\\\\server\\share\\nul:", 1, 0x0, L"\\\\server\\share\\nul:", 15, 0x28, 0x0, L"\\?\?\\UNC\\server\\share\\nul:", 21, -1, 0x0, 15, 19 },
    { L"\\\\server\\share\\..\\..\\..\\a", 1, 0x0, L"\\\\server\\share\\a", 15, 0x34, 0x0, L"\\?\?\\UNC\\server\\share\\a", 21, -1, 0x0, 24, 25 },
    { L"\\\\server\\share\\..\\", 1, 0x0, L"\\\\server\\share\\", -1, 0x26, 0x0, L"\\?\?\\UNC\\server\\share\\", -1, -1, 0x0, 15, 17 },
    { L"\\\\server\\sharenul ", 1, 0x0, L"\\\\server\\sharenul", -1, 0x26, 0x0, L"\\?\?\\UNC\\server\\sharenul", -1, -1, 0x0, 9, 18 },
    { L"\\\\server\\sharea*?", 1, 0x0, L"\\\\server\\sharea*?", -1, 0x24, 0x0, L"\\?\?\\UNC\\server\\sharea*?", -1, -1, 0x0, 9, 17 },
    { L"\\\\servera", 1, 0x0, L"\\\\servera", -1, 0x14, 0x0, L"\\?\?\\UNC\\servera", -1, -1, 0x0, 0, 9 },
    { L"\\\\servera\\..\\..\\b", 1, 0x0, L"\\\\servera\\..\\b", 13, 0x24, 0x0, L"\\?\?\\UNC\\servera\\..\\b", 19, -1, 0x0, 16, 17 },
    { L"\\\\server...", 1, 0x0, L"\\\\server", -1, 0x18, 0x0, L"\\?\?\\UNC\\server", -1, -1, 0x0, 0, 11 },
    { L"\\\\servernul ", 1, 0x0, L"\\\\servernul", -1, 0x1a, 0x0, L"\\?\?\\UNC\\servernul", -1, -1, 0x0, 0, 12 },
    { L"\\\\servercom0", 1, 0x0, L"\\\\servercom0", -1, 0x1a, 0x0, L"\\?\?\\UNC\\servercom0", -1, -1, 0x0, 0, 12 },
    { L"\\\\serveraus:x", 1, 0x0, L"\\\\serveraus:x", -1, 0x1c, 0x0, L"\\?\?\\UNC\\serveraus:x", -1, -1, 0x0, 0, 13 },
    { L"\\\\servera\\.\\b", 1, 0x0, L"\\\\servera\\.\\b", 12, 0x1c, 0x0, L"\\?\?\\UNC\\servera\\.\\b", 18, -1, 0x0, 12, 13 },
    { L"\\\\servernul::", 1, 0x0, L"\\\\servernul::", -1, 0x1c, 0x0, L"\\?\?\\UNC\\servernul::", -1, -1, 0x0, 0, 13 },
    { L"\\\\server\\", 1, 0x0, L"\\\\server\\", -1, 0x14, 0x0, L"\\?\?\\UNC\\server\\", -1, -1, 0x0, 0, 8 },
    { L"\\\\?\\UNC\\a", 6, 0x0, L"\\\\?\\UNC\\a", 8, 0x14, 0x0, L"\\?\?\\UNC\\a", 8, -1, 0x0, 8, 9 },
    { L"\\\\?\\UNC\\.", 6, 0x0, L"\\\\?\\UNC", 4, 0x14, 0x0, L"\\?\?\\UNC\\.", 8, -1, 0x0, 8, 9 },
    { L"\\\\?\\UNC\\a..", 6, 0x0, L"\\\\?\\UNC\\a", 8, 0x18, 0x0, L"\\?\?\\UNC\\a..", 8, -1, 0x0, 8, 11 },
    { L"\\\\?\\UNC\\...", 6, 0x0, L"\\\\?\\UNC\\", -1, 0x18, 0x0, L"\\?\?\\UNC\\...", 8, -1, 0x0, 8, 11 },
    { L"\\\\?\\UNC\\nul ", 6, 0x0, L"\\\\?\\UNC\\nul", 8, 0x1a, 0x0, L"\\?\?\\UNC\\nul ", 8, -1, 0x0, 8, 12 },
    { L"\\\\?\\UNC\\com\xb2" L".t", 6, 0x0, L"\\\\?\\UNC\\com\xb2" L".t", 8, 0x1e, 0x0, L"\\?\?\\UNC\\com\xb2" L".t", 8, -1, 0x0, 8, 14 },
    { L"\\\\?\\UNC\\prn.", 6, 0x0, L"\\\\?\\UNC\\prn", 8, 0x1a, 0x0, L"\\?\?\\UNC\\prn.", 8, -1, 0x0, 8, 12 },
    { L"\\\\?\\UNC\\nul/", 6, 0x0, L"\\\\?\\UNC\\nul\\", -1, 0x1a, 0x0, L"\\?\?\\UNC\\nul/", 8, -1, 0x0, 8, 11 },
    { L"\\\\?\\UNC\\a\\...\\b", 6, 0x0, L"\\\\?\\UNC\\a\\...\\b", 14, 0x20, 0x0, L"\\?\?\\UNC\\a\\...\\b", 14, -1, 0x0, 14, 15 },
    { L"\\\\?\\UNC\\nul. .", 6, 0x0, L"\\\\?\\UNC\\nul", 8, 0x1e, 0x0, L"\\?\?\\UNC\\nul. .", 8, -1, 0x0, 8, 14 },
    { L"\\\\?\\UNC\\a\\b.", 6, 0x0, L"\\\\?\\UNC\\a\\b", 10, 0x1a, 0x0, L"\\?\?\\UNC\\a\\b.", 10, -1, 0x0, 10, 12 },
    { L"\\\\?\\UNC\\a\\/b//c", 6, 0x0, L"\\\\?\\UNC\\a\\b\\c", 12, 0x20, 0x0, L"\\?\?\\UNC\\a\\/b//c", 10, -1, 0x0, 13, 15 },
    { L"\\\\.\\UNC\\srv\\a", 6, 0x0, L"\\\\.\\UNC\\srv\\a", 12, 0x1c, 0x0, L"\\?\?\\UNC\\srv\\a", 12, -1, 0x0, 12, 13 },
    { L"\\\\.\\UNC\\srv\\.", 6, 0x0, L"\\\\.\\UNC\\srv", 8, 0x1c, 0x0, L"\\?\?\\UNC\\srv", 8, -1, 0x0, 12, 13 },
    { L"\\\\.\\UNC\\srv\\a..", 6, 0x0, L"\\\\.\\UNC\\srv\\a", 12, 0x20, 0x0, L"\\?\?\\UNC\\srv\\a", 12, -1, 0x0, 12, 15 },
    { L"\\\\.\\UNC\\srv\\...", 6, 0x0, L"\\\\.\\UNC\\srv\\", -1, 0x20, 0x0, L"\\?\?\\UNC\\srv\\", -1, -1, 0x0, 12, 15 },
    { L"\\\\.\\UNC\\srv\\nul ", 6, 0x0, L"\\\\.\\UNC\\srv\\nul", 12, 0x22, 0x0, L"\\?\?\\UNC\\srv\\nul", 12, -1, 0x0, 12, 16 },
    { L"\\\\.\\UNC\\srv\\com\xb2" L".t", 6, 0x0, L"\\\\.\\UNC\\srv\\com\xb2" L".t", 12, 0x26, 0x0, L"\\?\?\\UNC\\srv\\com\xb2" L".t", 12, -1, 0x0, 12, 18 },
    { L"\\\\.\\UNC\\srv\\prn.", 6, 0x0, L"\\\\.\\UNC\\srv\\prn", 12, 0x22, 0x0, L"\\?\?\\UNC\\srv\\prn", 12, -1, 0x0, 12, 16 },
    { L"\\\\.\\UNC\\srv\\nul/", 6, 0x0, L"\\\\.\\UNC\\srv\\nul\\", -1, 0x22, 0x0, L"\\?\?\\UNC\\srv\\nul\\", -1, -1, 0x0, 12, 15 },
    { L"\\\\.\\UNC\\srv\\a\\...\\b", 6, 0x0, L"\\\\.\\UNC\\srv\\a\\...\\b", 18, 0x28, 0x0, L"\\?\?\\UNC\\srv\\a\\...\\b", 18, -1, 0x0, 18, 19 },
    { L"\\\\.\\UNC\\srv\\nul. .", 6, 0x0, L"\\\\.\\UNC\\srv\\nul", 12, 0x26, 0x0, L"\\?\?\\UNC\\srv\\nul", 12, -1, 0x0, 12, 18 },
    { L"\\\\.\\UNC\\srv\\a\\b.", 6, 0x0, L"\\\\.\\UNC\\srv\\a\\b", 14, 0x22, 0x0, L"\\?\?\\UNC\\srv\\a\\b", 14, -1, 0x0, 14, 16 },
    { L"\\\\.\\UNC\\srv\\a\\/b//c", 6, 0x0, L"\\\\.\\UNC\\srv\\a\\b\\c", 16, 0x28, 0x0, L"\\?\?\\UNC\\srv\\a\\b\\c", 16, -1, 0x0, 17, 19 },
    { L"\\\\?\\S:\\a ", 6, 0x0, L"\\\\?\\S:\\a", 7, 0x14, 0x0, L"\\?\?\\S:\\a ", 7, -1, 0x0, 7, 9 },
    { L"\\\\?\\S:\\a\\...\\b", 6, 0x0, L"\\\\?\\S:\\a\\...\\b", 13, 0x1e, 0x0, L"\\?\?\\S:\\a\\...\\b", 13, -1, 0x0, 13, 14 },
    { L"\\\\.\\S:\\a.", 6, 0x0, L"\\\\.\\S:\\a", 7, 0x14, 0x0, L"\\?\?\\S:\\a", 7, -1, 0x0, 7, 9 },
    { L"\\\\.\\S:\\..\\a", 6, 0x0, L"\\\\.\\a", 4, 0x18, 0x0, L"\\?\?\\a", 4, -1, 0x0, 10, 11 },
    { L"Q:a", 3, 0x0, L"Q:\\a", 3, 0xc, 0x0, L"\\?\?\\Q:\\a", 7, -1, 0xc000000d, 0, 3 },
    { L"Q:.", 3, 0x0, L"Q:\\", -1, 0xc, 0x0, L"\\?\?\\Q:\\", -1, -1, 0xc000000d, 0, 3 },
    { L"Q:a..", 3, 0x0, L"Q:\\a", 3, 0x10, 0x0, L"\\?\?\\Q:\\a", 7, -1, 0xc000000d, 0, 5 },
    { L"Q:...", 3, 0x0, L"Q:\\", -1, 0x10, 0x0, L"\\?\?\\Q:\\", -1, -1, 0xc000000d, 0, 5 },
    { L"Q:COM9.x.y", 3, 0x0, L"Q:\\COM9.x.y", 3, 0x1a, 0x0, L"\\?\?\\Q:\\COM9.x.y", 7, -1, 0xc000000d, 0, 10 },
    { L"Q:CONOUT$", 3, 0x0, L"Q:\\CONOUT$", 3, 0x18, 0x0, L"\\?\?\\Q:\\CONOUT$", 7, -1, 0xc000000d, 0, 9 },
    { L"Q:lpt\xb3" L":", 3, 0x0, L"Q:\\lpt\xb3" L":", 3, 0x14, 0x0, L"\\?\?\\Q:\\lpt\xb3" L":", 7, -1, 0xc000000d, 0, 7 },
    { L"Q:..\\..\\..\\a", 3, 0x0, L"Q:\\a", 3, 0x1e, 0x0, L"\\?\?\\Q:\\a", 7, -1, 0xc000000d, 0, 12 },
    { L"Q:a*?", 3, 0x0, L"Q:\\a*?", 3, 0x10, 0x0, L"\\?\?\\Q:\\a*?", 7, -1, 0xc000000d, 0, 5 },
    { L"Q:a\\b.", 3, 0x0, L"Q:\\a\\b", 5, 0x12, 0x0, L"\\?\?\\Q:\\a\\b", 9, -1, 0xc000000d, 0, 6 },
    { L"Q:a\\.\\", 3, 0x0, L"Q:\\a\\", -1, 0x12, 0x0, L"\\?\?\\Q:\\a\\", -1, -1, 0xc000000d, 0, 5 },
    { L"R:a\\b", 3, 0x0, L"R:\\a\\b", 5, 0x10, 0x0, L"\\?\?\\R:\\a\\b", 9, -1, 0xc000000d, 0, 5 },
    { L"R:..", 3, 0x0, L"R:\\", -1, 0xe, 0x0, L"\\?\?\\R:\\", -1, -1, 0xc000000d, 0, 4 },
    { L"R:a ", 3, 0x0, L"R:\\a", 3, 0xe, 0x0, L"\\?\?\\R:\\a", 7, -1, 0xc000000d, 0, 4 },
    { L"R:. .", 3, 0x0, L"R:\\", -1, 0x10, 0x0, L"\\?\?\\R:\\", -1, -1, 0xc000000d, 0, 5 },
    { L"R:com\xb2" L".t", 3, 0x0, L"R:\\com\xb2" L".t", 3, 0x16, 0x0, L"\\?\?\\R:\\com\xb2" L".t", 7, -1, 0xc000000d, 0, 8 },
    { L"R:prn.", 3, 0x0, L"R:\\prn", 3, 0x12, 0x0, L"\\?\?\\R:\\prn", 7, -1, 0xc000000d, 0, 6 },
    { L"R:nul/", 3, 0x0, L"R:\\nul\\", -1, 0x12, 0x0, L"\\?\?\\R:\\nul\\", -1, -1, 0xc000000d, 0, 5 },
    { L"R:a\\...\\b", 3, 0x0, L"R:\\a\\...\\b", 9, 0x18, 0x0, L"\\?\?\\R:\\a\\...\\b", 13, -1, 0xc000000d, 0, 9 },
    { L"R:a:nul", 3, 0x0, L"R:\\a:nul", 3, 0x14, 0x0, L"\\?\?\\R:\\a:nul", 7, -1, 0xc000000d, 0, 7 },
    { L"R: a", 3, 0x0, L"R:\\ a", 3, 0xe, 0x0, L"\\?\?\\R:\\ a", 7, -1, 0xc000000d, 0, 4 },
    { L"1:", 3, 0x0, L"1:\\", -1, 0xa, 0x0, L"\\?\?\\1:\\", -1, -1, 0xc000000d, 0, 2 },
    { L"1:a\\\\b", 3, 0x0, L"1:\\a\\b", 5, 0x12, 0x0, L"\\?\?\\1:\\a\\b", 9, -1, 0xc000000d, 0, 6 },
    { L"1:a.", 3, 0x0, L"1:\\a", 3, 0xe, 0x0, L"\\?\?\\1:\\a", 7, -1, 0xc000000d, 0, 4 },
    { L"1:a \\b", 3, 0x0, L"1:\\a \\b", 6, 0x12, 0x0, L"\\?\?\\1:\\a \\b", 10, -1, 0xc000000d, 0, 6 },
    { L"1:COM9.x.y", 3, 0x0, L"1:\\COM9.x.y", 3, 0x1a, 0x0, L"\\?\?\\1:\\COM9.x.y", 7, -1, 0xc000000d, 0, 10 },
    { L"1:CONOUT$", 3, 0x0, L"1:\\CONOUT$", 3, 0x18, 0x0, L"\\?\?\\1:\\CONOUT$", 7, -1, 0xc000000d, 0, 9 },
    { L"1:lpt\xb3" L":", 3, 0x0, L"1:\\lpt\xb3" L":", 3, 0x14, 0x0, L"\\?\?\\1:\\lpt\xb3" L":", 7, -1, 0xc000000d, 0, 7 },
    { L"1:..\\..\\..\\a", 3, 0x0, L"1:\\a", 3, 0x1e, 0x0, L"\\?\?\\1:\\a", 7, -1, 0xc000000d, 0, 12 },
    { L"1:a*?", 3, 0x0, L"1:\\a*?", 3, 0x10, 0x0, L"\\?\?\\1:\\a*?", 7, -1, 0xc000000d, 0, 5 },
    { L"1:a\\b. ", 3, 0x0, L"1:\\a\\b", 5, 0x14, 0x0, L"\\?\?\\1:\\a\\b", 9, -1, 0xc000000d, 0, 7 },
    { L"1:.\\", 3, 0x0, L"1:\\", -1, 0xe, 0x0, L"\\?\?\\1:\\", -1, -1, 0xc000000d, 0, 3 },
    { L"\\\\\\..", 1, 0x0, L"\\\\\\", -1, 0xc, 0x0, L"\\?\?\\UNC\\\\", -1, -1, 0x0, 0, 5 },
    { L"\\\\\\a ", 1, 0x0, L"\\\\\\a", -1, 0xc, 0x0, L"\\?\?\\UNC\\\\a", -1, -1, 0x0, 0, 5 },
    { L"\\\\\\NUL.txt", 1, 0x0, L"\\\\\\NUL.txt", -1, 0x16, 0x0, L"\\?\?\\UNC\\\\NUL.txt", -1, -1, 0x0, 0, 10 },
    { L"\\\\\\COM9.x.y", 1, 0x0, L"\\\\\\COM9.x.y", -1, 0x18, 0x0, L"\\?\?\\UNC\\\\COM9.x.y", -1, -1, 0x0, 0, 11 },
    { L"\\\\\\CONOUT$", 1, 0x0, L"\\\\\\CONOUT$", -1, 0x16, 0x0, L"\\?\?\\UNC\\\\CONOUT$", -1, -1, 0x0, 0, 10 },
    { L"\\\\\\lpt\xb3" L":", 1, 0x0, L"\\\\\\lpt\xb3" L":", -1, 0x12, 0x0, L"\\?\?\\UNC\\\\lpt\xb3" L":", -1, -1, 0x0, 0, 8 },
    { L"\\\\\\nul .txt", 1, 0x0, L"\\\\\\nul .txt", -1, 0x18, 0x0, L"\\?\?\\UNC\\\\nul .txt", -1, -1, 0x0, 0, 11 },
    { L"\\\\\\a\\b. ", 1, 0x0, L"\\\\\\a\\b", 5, 0x12, 0x0, L"\\?\?\\UNC\\\\a\\b", 11, -1, 0x0, 5, 8 },
    { L"\\\\\\..\\", 1, 0x0, L"\\\\\\..\\", -1, 0xe, 0x0, L"\\?\?\\UNC\\\\..\\", -1, -1, 0x0, 0, 5 },
    { L"Q:\\a\\...\\b", 2, 0x0, L"Q:\\a\\...\\b", 9, 0x16, 0x0, L"\\?\?\\Q:\\a\\...\\b", 13, -1, 0x0, 9, 10 },
};

static ULONG (NTAPI *pRtlIsDosDeviceName_U)(PCWSTR);
static NTSTATUS (NTAPI *pRtlGetFullPathName_UEx)(PCWSTR, ULONG, PWSTR, PWSTR *, PULONG);
static NTSTATUS (NTAPI *pRtlGetFullPathName_UstrEx)(PUNICODE_STRING, PUNICODE_STRING, PUNICODE_STRING, PUNICODE_STRING *, PSIZE_T, PBOOLEAN, RTL_PATH_TYPE *, PSIZE_T);
static NTSTATUS (NTAPI *pRtlGetLengthWithoutLastFullDosOrNtPathElement)(ULONG, PCUNICODE_STRING, PULONG);
static NTSTATUS (NTAPI *pRtlGetLengthWithoutTrailingPathSeperators)(ULONG, PCUNICODE_STRING, PULONG);
static NTSTATUS (NTAPI *pRtlDosPathNameToNtPathName_U_WithStatus)(PCWSTR, PUNICODE_STRING, PCWSTR *, PRTL_RELATIVE_NAME_U);
static NTSTATUS (NTAPI *pRtlDosPathNameToRelativeNtPathName_U_WithStatus)(PCWSTR, PUNICODE_STRING, PCWSTR *, PRTL_RELATIVE_NAME_U);
static NTSTATUS (NTAPI *pRtlNtPathNameToDosPathName)(ULONG, PRTL_UNICODE_STRING_BUFFER, PULONG, PWSTR *);
static NTSTATUS (NTAPI *pRtlComputePrivatizedDllName_U)(PUNICODE_STRING, PUNICODE_STRING, PUNICODE_STRING);
static NTSTATUS (NTAPI *pRtlDosSearchPath_Ustr)(ULONG, PUNICODE_STRING, PUNICODE_STRING, PUNICODE_STRING, PUNICODE_STRING, PUNICODE_STRING, PUNICODE_STRING *, PSIZE_T, PSIZE_T);
static BOOLEAN (NTAPI *pRtlAreLongPathsEnabled)(VOID);

static WCHAR SystemDrive;

static
PCWSTR
Path(
    _In_opt_ PCWSTR Template)
{
    static WCHAR Buffers[8][MAX_PATH];
    static ULONG Next;
    PWSTR Buffer = Buffers[Next++ % RTL_NUMBER_OF(Buffers)];
    ULONG i;

    if (!Template)
        return NULL;
    wcscpy(Buffer, Template);
    for (i = 0; Buffer[i]; i++)
    {
        if (Buffer[i] == L'S' && Buffer[i + 1] == L':')
            Buffer[i] = SystemDrive;
    }
    return Buffer;
}

static
VOID
CheckNtName(
    _In_ BOOLEAN Reference,
    _In_ PCWSTR Name,
    _In_ NTSTATUS ExpectedStatus,
    _In_opt_ PCWSTR ExpectedPath,
    _In_ LONG ExpectedPart,
    _In_ LONG ExpectedRelative)
{
    HANDLE Directory = NtCurrentPeb()->ProcessParameters->CurrentDirectory.Handle;
    RTL_RELATIVE_NAME_U Relative;
    UNICODE_STRING NtName;
    PCWSTR Part = InvalidPointer;
    NTSTATUS Status;

    RtlFillMemory(&Relative, sizeof(Relative), 0x55);
    if (Reference)
        Status = pRtlDosPathNameToRelativeNtPathName_U_WithStatus(Name, &NtName, &Part, &Relative);
    else
        Status = pRtlDosPathNameToNtPathName_U_WithStatus(Name, &NtName, &Part, &Relative);
    ok(Status == ExpectedStatus, "%d '%ls': status 0x%lx, expected 0x%lx\n", Reference, Name, Status, ExpectedStatus);
    if (!NT_SUCCESS(Status))
        return;
    if (ExpectedPath)
    {
        ok(NtName.Length == wcslen(ExpectedPath) * sizeof(WCHAR) && !wcscmp(NtName.Buffer, ExpectedPath),
           "%d '%ls': '%ls', expected '%ls'\n", Reference, Name, NtName.Buffer, ExpectedPath);
        ok(NtName.MaximumLength == NtName.Length + sizeof(UNICODE_NULL), "%d '%ls': maximum length %u for %u\n",
           Reference, Name, NtName.MaximumLength, NtName.Length);
        ok((Part ? Part - NtName.Buffer : -1) == ExpectedPart, "%d '%ls': file part at %ld, expected %ld\n",
           Reference, Name, Part ? (LONG)(Part - NtName.Buffer) : -1, ExpectedPart);
        ok((Relative.RelativeName.Buffer ? Relative.RelativeName.Buffer - NtName.Buffer : -1) == ExpectedRelative,
           "%d '%ls': relative name at %ld, expected %ld\n", Reference, Name,
           Relative.RelativeName.Buffer ? (LONG)(Relative.RelativeName.Buffer - NtName.Buffer) : -1, ExpectedRelative);
        if (ExpectedRelative != -1)
            ok(Relative.RelativeName.Length == NtName.Length - ExpectedRelative * sizeof(WCHAR), "%d '%ls': relative length %u\n",
               Reference, Name, Relative.RelativeName.Length);
        ok(Relative.ContainingDirectory == (Reference && ExpectedRelative != -1 ? Directory : NULL),
           "%d '%ls': directory %p, current %p\n", Reference, Name, Relative.ContainingDirectory, Directory);
        ok((Relative.CurDirRef != NULL) == (Reference && ExpectedRelative != -1), "%d '%ls': reference %p\n", Reference, Name, Relative.CurDirRef);
    }
    if (Reference)
        RtlReleaseRelativeName(&Relative);
    RtlFreeUnicodeString(&NtName);
}

static
VOID
CheckNames(VOID)
{
    WCHAR Buffer[MAX_PATH];
    UNICODE_STRING NameString;
    const NAME_TEST *Test;
    PCWSTR Name, Expected;
    PWSTR Part;
    ULONG i, Length;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(NameTests); i++)
    {
        Test = &NameTests[i];
        Name = Path(Test->Name);
        Expected = Path(Test->FullPath);
        ok(RtlDetermineDosPathNameType_U(Name) == Test->Type, "'%ls': type %d, expected %lu\n", Name, RtlDetermineDosPathNameType_U(Name), Test->Type);
        ok(pRtlIsDosDeviceName_U(Name) == Test->Device, "'%ls': device 0x%lx, expected 0x%lx\n", Name, pRtlIsDosDeviceName_U(Name), Test->Device);

        Part = InvalidPointer;
        Length = 0x55555555;
        Status = pRtlGetFullPathName_UEx(Name, sizeof(Buffer), Buffer, &Part, &Length);
        ok(Status == (Expected ? STATUS_SUCCESS : STATUS_OBJECT_NAME_INVALID), "'%ls': status 0x%lx\n", Name, Status);
        ok(Length == (Expected ? wcslen(Expected) * sizeof(WCHAR) : 0), "'%ls': length %lu\n", Name, Length);
        if (NT_SUCCESS(Status) && Expected)
        {
            ok(!wcscmp(Buffer, Expected), "'%ls': '%ls', expected '%ls'\n", Name, Buffer, Expected);
            ok((Part ? Part - Buffer : -1) == Test->FilePart, "'%ls': file part at %ld, expected %ld\n", Name, Part ? (LONG)(Part - Buffer) : -1, Test->FilePart);
        }
        Length = 0x55555555;
        pRtlGetFullPathName_UEx(Name, 3 * sizeof(WCHAR), Buffer, NULL, &Length);
        ok(Length == Test->Needed, "'%ls': needs %lu, expected %lu\n", Name, Length, Test->Needed);

        Expected = Path(Test->NtPath);
        CheckNtName(FALSE, Name, Test->NtStatus, Expected, Test->NtFilePart, Test->Relative);
        CheckNtName(TRUE, Name, Test->NtStatus, Expected, Test->NtFilePart, Test->Relative);

        RtlInitUnicodeString(&NameString, Name);
        Length = 0x55555555;
        Status = pRtlGetLengthWithoutLastFullDosOrNtPathElement(0, &NameString, &Length);
        ok(Status == Test->ElementStatus, "'%ls': status 0x%lx, expected 0x%lx\n", Name, Status, Test->ElementStatus);
        ok(Length == Test->WithoutElement, "'%ls': %lu without the last element, expected %lu\n", Name, Length, Test->WithoutElement);
        Status = pRtlGetLengthWithoutTrailingPathSeperators(0, &NameString, &Length);
        ok(Status == STATUS_SUCCESS, "'%ls': status 0x%lx\n", Name, Status);
        ok(Length == Test->WithoutSeparators, "'%ls': %lu without separators, expected %lu\n", Name, Length, Test->WithoutSeparators);
    }
}

static
VOID
CheckDriveDirectory(VOID)
{
    static const struct { PCWSTR Value; PCWSTR Name; PCWSTR Expected; } Tests[] =
    {
        { NULL, L"Q:a", L"Q:\\a" },
        { L"", L"q:a", L"Q:\\a" },
        { L"Q:\\env\\dir", L"Q:a", L"Q:\\a" },
        { L"S:\\Windows", L"Q:a", L"S:\\Windows\\a" },
        { L"S:\\Windows", L"q:", L"S:\\Windows" },
        { L"S:\\Windows\\", L"Q:a", L"S:\\Windows\\\\a" },
        { L"S:\\Windows\\", L"Q:a\\..\\b", L"S:\\Windows\\b" },
        { L"S:\\Windows\\", L"Q:a\\..", L"S:\\Windows" },
        { L"S:Windows", L"Q:a", L"Q:\\a" },
    };
    WCHAR Buffer[MAX_PATH];
    ULONG i, Length;
    PCWSTR Expected;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        SetEnvironmentVariableW(L"=Q:", Path(Tests[i].Value));
        Expected = Path(Tests[i].Expected);
        Length = RtlGetFullPathName_U(Tests[i].Name, sizeof(Buffer), Buffer, NULL);
        ok(Length == wcslen(Expected) * sizeof(WCHAR) && !wcscmp(Buffer, Expected), "%lu: %lu '%ls', expected '%ls'\n", i, Length, Buffer, Expected);
    }
    SetEnvironmentVariableW(L"=Q:", NULL);
}

static
VOID
CheckCurrentDirectories(VOID)
{
    static const struct { PCWSTR Directory; NTSTATUS Status; PCWSTR Current; PCWSTR Name; PCWSTR Full; PCWSTR Nt; } Tests[] =
    {
        { L"S:\\", STATUS_SUCCESS, L"S:\\", L"a", L"S:\\a", L"\\?\?\\S:\\a" },
        { L"S:\\Windows\\\\\\", STATUS_SUCCESS, L"S:\\Windows", L"..\\a", L"S:\\a", L"\\?\?\\S:\\a" },
        { L"S:\\Windows .", STATUS_SUCCESS, L"S:\\Windows", L".", L"S:\\Windows", L"\\?\?\\S:\\Windows" },
        { L"System32", STATUS_SUCCESS, L"S:\\Windows\\System32", L"\\a", L"S:\\a", L"\\?\?\\S:\\a" },
        { L"nosuchdir", STATUS_OBJECT_NAME_NOT_FOUND, L"S:\\Windows\\System32", L"S:a", L"S:\\Windows\\System32\\a", L"\\?\?\\S:\\Windows\\System32\\a" },
        { L"S:\\nosuch\\dir", STATUS_OBJECT_PATH_NOT_FOUND, L"S:\\Windows\\System32", L"..", L"S:\\Windows", L"\\?\?\\S:\\Windows" },
        { L"nul", STATUS_NOT_A_DIRECTORY, L"S:\\Windows\\System32", L"...\\a", L"S:\\Windows\\System32\\...\\a", L"\\?\?\\S:\\Windows\\System32\\...\\a" },
        { L"", STATUS_OBJECT_NAME_INVALID, L"S:\\Windows\\System32", L"a", L"S:\\Windows\\System32\\a", L"\\?\?\\S:\\Windows\\System32\\a" },
        { L"\\\\?\\S:\\Windows", STATUS_SUCCESS, L"\\\\?\\S:\\Windows", L"a", L"\\\\?\\S:\\Windows\\a", L"\\?\?\\S:\\Windows\\a" },
        { L"\\\\?\\S:\\Windows", STATUS_SUCCESS, L"\\\\?\\S:\\Windows", L"\\a", L"\\\\a", L"\\?\?\\UNC\\a" },
        { L"\\\\.\\nul", STATUS_SUCCESS, L"\\\\.\\nul", L"a", L"\\\\.\\nul\\a", L"\\?\?\\nul\\a" },
    };
    OBJECT_BASIC_INFORMATION Information;
    RTL_RELATIVE_NAME_U Relative;
    UNICODE_STRING Directory, NtName;
    WCHAR Buffer[MAX_PATH];
    PCWSTR Expected;
    ULONG i, Length;
    HANDLE Handle;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        RtlInitUnicodeString(&Directory, Path(Tests[i].Directory));
        Status = RtlSetCurrentDirectory_U(&Directory);
        ok(Status == Tests[i].Status, "%lu: status 0x%lx, expected 0x%lx\n", i, Status, Tests[i].Status);
        Expected = Path(Tests[i].Current);
        Length = RtlGetCurrentDirectory_U(sizeof(Buffer), Buffer);
        ok(Length == wcslen(Expected) * sizeof(WCHAR) && !wcscmp(Buffer, Expected), "%lu: in '%ls', expected '%ls'\n", i, Buffer, Expected);
        Expected = Path(Tests[i].Full);
        Length = RtlGetFullPathName_U(Path(Tests[i].Name), sizeof(Buffer), Buffer, NULL);
        ok(Length == wcslen(Expected) * sizeof(WCHAR) && !wcscmp(Buffer, Expected), "%lu: '%ls', expected '%ls'\n", i, Buffer, Expected);
        Status = pRtlDosPathNameToNtPathName_U_WithStatus(Path(Tests[i].Name), &NtName, NULL, NULL);
        ok(Status == STATUS_SUCCESS, "%lu: status 0x%lx\n", i, Status);
        if (NT_SUCCESS(Status))
        {
            Expected = Path(Tests[i].Nt);
            ok(!wcscmp(NtName.Buffer, Expected), "%lu: '%ls', expected '%ls'\n", i, NtName.Buffer, Expected);
            RtlFreeUnicodeString(&NtName);
        }
    }

    RtlInitUnicodeString(&Directory, Path(L"S:\\Windows"));
    Status = RtlSetCurrentDirectory_U(&Directory);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    Handle = NtCurrentPeb()->ProcessParameters->CurrentDirectory.Handle;
    RtlZeroMemory(&Information, sizeof(Information));
    Status = NtQueryObject(Handle, ObjectBasicInformation, &Information, sizeof(Information), NULL);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Information.GrantedAccess == (SYNCHRONIZE | FILE_TRAVERSE), "Access 0x%lx\n", Information.GrantedAccess);
    ok(Information.Attributes == 0, "Attributes 0x%lx\n", Information.Attributes);

    Status = pRtlDosPathNameToRelativeNtPathName_U_WithStatus(L"file", &NtName, NULL, &Relative);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Relative.CurDirRef != NULL && Relative.ContainingDirectory == Handle, "Reference %p, directory %p\n", Relative.CurDirRef, Relative.ContainingDirectory);
    RtlFreeUnicodeString(&NtName);
    RtlInitUnicodeString(&Directory, Path(L"S:\\Windows\\System32"));
    Status = RtlSetCurrentDirectory_U(&Directory);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    Status = NtQueryObject(Handle, ObjectBasicInformation, &Information, sizeof(Information), NULL);
    ok(Status == STATUS_SUCCESS, "The referenced directory is closed: 0x%lx\n", Status);
    RtlReleaseRelativeName(&Relative);
    ok(Relative.CurDirRef == NULL, "Reference %p\n", Relative.CurDirRef);
    Status = NtQueryObject(Handle, ObjectBasicInformation, &Information, sizeof(Information), NULL);
    ok(Status == STATUS_INVALID_HANDLE, "The released directory is open: 0x%lx\n", Status);
}

static
VOID
CheckLongNames(VOID)
{
    static const struct { PCWSTR Prefix; ULONG Chars; NTSTATUS Status; NTSTATUS LongStatus; } Tests[] =
    {
        { L"S:\\", 259, STATUS_SUCCESS, STATUS_SUCCESS },
        { L"S:\\", 260, STATUS_NAME_TOO_LONG, STATUS_SUCCESS },
        { L"S:\\", 32000, STATUS_NAME_TOO_LONG, STATUS_SUCCESS },
        { L"S:\\", 32767, STATUS_NAME_TOO_LONG, STATUS_NAME_TOO_LONG },
        { L"\\", 257, STATUS_SUCCESS, STATUS_SUCCESS },
        { L"\\", 258, STATUS_NAME_TOO_LONG, STATUS_SUCCESS },
        { L"", 239, STATUS_SUCCESS, STATUS_SUCCESS },
        { L"", 240, STATUS_NAME_TOO_LONG, STATUS_SUCCESS },
        { L"\\\\s\\s\\", 260, STATUS_NAME_TOO_LONG, STATUS_SUCCESS },
        { L"\\\\?\\", 260, STATUS_SUCCESS, STATUS_SUCCESS },
        { L"\\\\?\\", 32000, STATUS_SUCCESS, STATUS_SUCCESS },
        { L"\\\\?\\", 32767, STATUS_NAME_TOO_LONG, STATUS_NAME_TOO_LONG },
    };
    static const struct { PCWSTR Prefix; ULONG Chars; NTSTATUS Status; NTSTATUS LongStatus; } Directories[] =
    {
        { L"S:\\", 258, STATUS_OBJECT_PATH_NOT_FOUND, STATUS_OBJECT_PATH_NOT_FOUND },
        { L"S:\\", 259, STATUS_OBJECT_PATH_NOT_FOUND, STATUS_OBJECT_PATH_NOT_FOUND },
        { L"S:\\", 260, STATUS_NAME_TOO_LONG, STATUS_OBJECT_PATH_NOT_FOUND },
        { L"S:\\", 32000, STATUS_NAME_TOO_LONG, STATUS_OBJECT_PATH_NOT_FOUND },
        { L"S:\\", 32764, STATUS_NAME_TOO_LONG, STATUS_NAME_TOO_LONG },
        { L"S:\\", 32765, STATUS_NAME_TOO_LONG, STATUS_INTEGER_OVERFLOW },
        { L"\\\\?\\", 32765, STATUS_NAME_TOO_LONG, STATUS_INTEGER_OVERFLOW },
        { L"S:\\", 32766, STATUS_NAME_TOO_LONG, STATUS_INTEGER_OVERFLOW },
    };
    const BOOLEAN OldAware = NtCurrentPeb()->IsLongPathAwareProcess;
    UNICODE_STRING Directory;
    PWSTR Name;
    ULONG i, k, Aware;
    NTSTATUS Status;

    Name = RtlAllocateHeap(RtlGetProcessHeap(), 0, 32768 * sizeof(WCHAR));
    ok(Name != NULL, "Out of memory\n");
    if (!Name)
        return;

    for (Aware = 0; Aware < 2; Aware++)
    {
        NtCurrentPeb()->IsLongPathAwareProcess = Aware;
        if (pRtlAreLongPathsEnabled)
            ok(pRtlAreLongPathsEnabled() == Aware, "Long paths %d, expected %lu\n", pRtlAreLongPathsEnabled(), Aware);
        else
            ok(FALSE, "No RtlAreLongPathsEnabled\n");
        for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        {
            wcscpy(Name, Path(Tests[i].Prefix));
            for (k = (ULONG)wcslen(Name); k < Tests[i].Chars; k++)
                Name[k] = k % 100 == 99 ? L'\\' : L'a';
            Name[k] = UNICODE_NULL;
            Status = Aware ? Tests[i].LongStatus : Tests[i].Status;
            CheckNtName(FALSE, Name, Status, NULL, 0, 0);
            CheckNtName(TRUE, Name, Status, NULL, 0, 0);
        }
    }
    NtCurrentPeb()->IsLongPathAwareProcess = OldAware;

    for (Aware = 0; Aware < 2; Aware++)
    {
        NtCurrentPeb()->IsLongPathAwareProcess = Aware;
        for (i = 0; i < RTL_NUMBER_OF(Directories); i++)
        {
            wcscpy(Name, Path(Directories[i].Prefix));
            for (k = (ULONG)wcslen(Name); k < Directories[i].Chars; k++)
                Name[k] = k % 100 == 99 ? L'\\' : L'a';
            Name[k] = UNICODE_NULL;
            RtlInitUnicodeString(&Directory, Name);
            Status = RtlSetCurrentDirectory_U(&Directory);
            ok(Status == (Aware ? Directories[i].LongStatus : Directories[i].Status), "%S, %lu, aware %lu: 0x%lx\n",
               Directories[i].Prefix, Directories[i].Chars, Aware, Status);
        }
    }
    NtCurrentPeb()->IsLongPathAwareProcess = OldAware;
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
}

static
VOID
CheckStringForms(VOID)
{
    static const struct { ULONG Static; BOOLEAN Dynamic; NTSTATUS Status; ULONG Needed; ULONG Used; ULONG Maximum; } Tests[] =
    {
        { 600, TRUE, STATUS_SUCCESS, 0, 1, 600 },
        { 20, TRUE, STATUS_SUCCESS, 0, 2, 46 },
        { 0, TRUE, STATUS_SUCCESS, 0, 2, 520 },
        { 20, FALSE, STATUS_BUFFER_TOO_SMALL, 44, 0, 0 },
        { 44, FALSE, STATUS_SUCCESS, 0, 1, 44 },
        { 0, FALSE, STATUS_BUFFER_TOO_SMALL, 42, 0, 0 },
    };
    WCHAR Buffer[300];
    UNICODE_STRING Name, Fixed, Dynamic;
    PUNICODE_STRING Used, Expected;
    SIZE_T PartSize, Needed;
    RTL_PATH_TYPE Type;
    BOOLEAN Invalid;
    NTSTATUS Status;
    ULONG i;

    RtlInitUnicodeString(&Name, L"a");
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        RtlInitEmptyUnicodeString(&Fixed, Buffer, (USHORT)Tests[i].Static);
        RtlZeroMemory(&Dynamic, sizeof(Dynamic));
        Used = InvalidPointer;
        Status = pRtlGetFullPathName_UstrEx(&Name, Tests[i].Static ? &Fixed : NULL, Tests[i].Dynamic ? &Dynamic : NULL,
                                            &Used, &PartSize, &Invalid, &Type, &Needed);
        ok(Status == Tests[i].Status, "%lu: status 0x%lx\n", i, Status);
        ok(Needed == Tests[i].Needed, "%lu: needs %Iu, expected %lu\n", i, (size_t)Needed, Tests[i].Needed);
        Expected = Tests[i].Used == 1 ? &Fixed : Tests[i].Used == 2 ? &Dynamic : NULL;
        ok(Tests[i].Static || Tests[i].Dynamic ? Used == Expected : Used == NULL, "%lu: string %p, expected %p\n", i, Used, Expected);
        ok(PartSize == (NT_SUCCESS(Tests[i].Status) ? 20 : 0), "%lu: file part at %Iu\n", i, (size_t)PartSize);
        ok(Type == RtlPathTypeRelative && !Invalid, "%lu: type %d, invalid %d\n", i, Type, Invalid);
        if (NT_SUCCESS(Status) && Expected)
        {
            ok(Expected->Length == 42 && Expected->MaximumLength == Tests[i].Maximum, "%lu: length %u of %u\n", i, Expected->Length, Expected->MaximumLength);
            ok(!wcscmp(Expected->Buffer, Path(L"S:\\Windows\\System32\\a")), "%lu: '%ls'\n", i, Expected->Buffer);
        }
        RtlFreeUnicodeString(&Dynamic);
    }
}

static
VOID
CheckNtToDos(VOID)
{
    static const struct { PCWSTR Name; LONG Part; NTSTATUS Status; ULONG Type; PCWSTR Expected; LONG ExpectedPart; } Tests[] =
    {
        { L"\\?\?\\S:\\a\\b", 9, STATUS_SUCCESS, RTL_CONVERTED_NT_PATH, L"S:\\a\\b", 5 },
        { L"\\?\?\\S:\\a\\b", 0, STATUS_SUCCESS, RTL_CONVERTED_NT_PATH, L"S:\\a\\b", 0 },
        { L"\\?\?\\S:\\a\\b", 10, STATUS_INVALID_PARAMETER, 0, L"\\?\?\\S:\\a\\b", 10 },
        { L"\\?\?\\UNC\\s\\t\\u", 12, STATUS_SUCCESS, RTL_CONVERTED_UNC_PATH, L"\\\\s\\t\\u", 6 },
        { L"S:\\a", 3, STATUS_SUCCESS, RTL_UNCHANGED_DOS_PATH, L"S:\\a", 3 },
        { L"\\Device\\x", 8, STATUS_SUCCESS, RTL_UNCHANGED_UNK_PATH, L"\\Device\\x", 8 },
    };
    RTL_UNICODE_STRING_BUFFER String;
    WCHAR Buffer[40];
    PWSTR Part;
    ULONG i, Type;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        RtlZeroMemory(&String, sizeof(String));
        wcscpy(Buffer, Path(Tests[i].Name));
        RtlInitUnicodeString(&String.String, Buffer);
        RtlInitBuffer(&String.ByteBuffer, (PUCHAR)Buffer, sizeof(Buffer));
        Part = Buffer + Tests[i].Part;
        Type = 0x55;
        Status = pRtlNtPathNameToDosPathName(0, &String, &Type, &Part);
        ok(Status == Tests[i].Status, "%lu: status 0x%lx, expected 0x%lx\n", i, Status, Tests[i].Status);
        ok(Type == Tests[i].Type, "%lu: type %lu, expected %lu\n", i, Type, Tests[i].Type);
        ok(!wcscmp(String.String.Buffer, Path(Tests[i].Expected)), "%lu: '%ls'\n", i, String.String.Buffer);
        ok(Part - Buffer == Tests[i].ExpectedPart, "%lu: file part at %ld, expected %ld\n", i, (LONG)(Part - Buffer), Tests[i].ExpectedPart);
    }

    RtlZeroMemory(&String, sizeof(String));
    wcscpy(Buffer, Path(L"\\?\?\\S:\\abcdef"));
    RtlInitUnicodeString(&String.String, Buffer);
    RtlInitBuffer(&String.ByteBuffer, (PUCHAR)Buffer, 8);
    Status = pRtlNtPathNameToDosPathName(0, &String, &Type, NULL);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(String.ByteBuffer.Buffer != (PUCHAR)Buffer, "The small buffer stays\n");
    ok(String.ByteBuffer.Size == 20, "Size %Iu\n", (size_t)String.ByteBuffer.Size);
    ok(String.String.Length == 18 && String.String.MaximumLength == 20, "Length %u of %u\n", String.String.Length, String.String.MaximumLength);
    RtlFreeBuffer(&String.ByteBuffer);
}

static
VOID
CheckSearch(VOID)
{
    static const struct { PCWSTR Path; PCWSTR Name; PCWSTR Extension; ULONG Flags; PCWSTR Plain; PCWSTR String; } Tests[] =
    {
        { L"S:\\Windows\\System32", L"kernel32.dll", NULL, 0, L"S:\\Windows\\System32\\kernel32.dll", L"S:\\Windows\\System32\\kernel32.dll" },
        { L"S:\\nosuch;S:/Windows/System32/", L"kernel32", L".dll", 0, L"S:\\Windows\\System32\\kernel32.dll", L"S:\\Windows\\System32\\kernel32.dll" },
        { L"S:\\Windows\\System32", L"..\\System32\\kernel32", L".dll", 0, NULL, L"S:\\Windows\\System32\\kernel32.dll" },
        { L"S:\\Windows\\System32", L"S:\\Windows\\System32\\kernel32", L".dll", 0, NULL, L"S:\\Windows\\System32\\kernel32.dll" },
        { L"", L"System32", NULL, 0, L"S:\\Windows\\System32", NULL },
        { L";", L"System32", NULL, 0, L"S:\\Windows\\System32", L"S:\\Windows\\System32" },
        { L"S:\\Windows\\System32", L".\\drivers", NULL, 2, L"S:\\Windows\\System32\\drivers", NULL },
        { L"S:\\", L"\\Windows", NULL, 0, L"S:\\Windows", L"S:\\Windows" },
        { L"S:\\Windows", L"nosuchfile", L".dll", 0, NULL, NULL },
    };
    UNICODE_STRING PathString, Name, Extension, Fixed, Dynamic, *Full;
    WCHAR Buffer[MAX_PATH], SearchPath[MAX_PATH];
    PCWSTR Expected;
    PWSTR Part;
    SIZE_T PartSize, Needed;
    ULONG i, Length;
    NTSTATUS Status;

    SetCurrentDirectoryW(Path(L"S:\\Windows"));
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        wcscpy(SearchPath, Path(Tests[i].Path));
        Expected = Path(Tests[i].Plain);
        Buffer[0] = UNICODE_NULL;
        Length = RtlDosSearchPath_U(SearchPath, Path(Tests[i].Name), Tests[i].Extension, sizeof(Buffer), Buffer, &Part);
        ok(Length == (Expected ? wcslen(Expected) * sizeof(WCHAR) : 0) && (!Expected || !_wcsicmp(Buffer, Expected)),
           "%lu: %lu '%ls', expected '%ls'\n", i, Length, Buffer, Expected ? Expected : L"nothing");

        RtlInitUnicodeString(&PathString, SearchPath);
        RtlInitUnicodeString(&Name, Path(Tests[i].Name));
        RtlInitUnicodeString(&Extension, Tests[i].Extension);
        RtlInitEmptyUnicodeString(&Fixed, Buffer, sizeof(Buffer));
        Dynamic.Length = Dynamic.MaximumLength = 6;
        Dynamic.Buffer = InvalidPointer;
        Expected = Path(Tests[i].String);
        Status = pRtlDosSearchPath_Ustr(Tests[i].Flags, &PathString, &Name, Tests[i].Extension ? &Extension : NULL, &Fixed, &Dynamic, &Full, &PartSize, &Needed);
        ok(Status == (Expected ? STATUS_SUCCESS : STATUS_NO_SUCH_FILE), "%lu: status 0x%lx\n", i, Status);
        ok(Full == (Expected ? &Fixed : NULL), "%lu: string %p\n", i, Full);
        if (NT_SUCCESS(Status) && Expected)
            ok(!_wcsicmp(Fixed.Buffer, Expected), "%lu: '%ls', expected '%ls'\n", i, Fixed.Buffer, Expected);
        ok(Dynamic.Buffer == NULL && Dynamic.MaximumLength == 0, "%lu: dynamic string %p, %u\n", i, Dynamic.Buffer, Dynamic.MaximumLength);
    }
    SetCurrentDirectoryW(Path(L"S:\\Windows\\System32"));
}

static
VOID
CheckPrivatizedNames(VOID)
{
    static const struct { PCWSTR Name; PCWSTR Tail; } Tests[] =
    {
        { L"foo.dll", L"foo.dll" },
        { L"S:\\Windows\\foo", L"foo.DLL" },
        { L"a/b.c/d", L"d.DLL" },
        { L"", L".DLL" },
        { L"\\foo", L"\\foo.DLL" },
        { L".x", L".x.DLL" },
        { L"a.", L"a." },
    };
    PUNICODE_STRING Image = &NtCurrentPeb()->ProcessParameters->ImagePathName;
    WCHAR Directory[MAX_PATH], Expected[2 * MAX_PATH];
    UNICODE_STRING Name, Real, Local;
    NTSTATUS Status;
    ULONG i;

    if (Image->Length >= sizeof(Directory))
    {
        skip("Long image path\n");
        return;
    }
    RtlCopyMemory(Directory, Image->Buffer, Image->Length);
    Directory[Image->Length / sizeof(WCHAR)] = UNICODE_NULL;
    wcsrchr(Directory, L'\\')[1] = UNICODE_NULL;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        RtlInitUnicodeString(&Name, Path(Tests[i].Name));
        RtlZeroMemory(&Real, sizeof(Real));
        RtlZeroMemory(&Local, sizeof(Local));
        Status = pRtlComputePrivatizedDllName_U(&Name, &Real, &Local);
        ok(Status == STATUS_SUCCESS, "%lu: status 0x%lx\n", i, Status);
        if (!NT_SUCCESS(Status))
            continue;
        wcscpy(Expected, Directory);
        wcscat(Expected, Tests[i].Tail);
        ok(!wcscmp(Real.Buffer, Expected), "%lu: '%ls', expected '%ls'\n", i, Real.Buffer, Expected);
        ok(Real.MaximumLength == Real.Length + sizeof(UNICODE_NULL), "%lu: maximum length %u for %u\n", i, Real.MaximumLength, Real.Length);
        RtlCopyMemory(Expected, Image->Buffer, Image->Length);
        Expected[Image->Length / sizeof(WCHAR)] = UNICODE_NULL;
        wcscat(Expected, L".Local\\");
        wcscat(Expected, Tests[i].Tail);
        ok(!wcscmp(Local.Buffer, Expected), "%lu: '%ls', expected '%ls'\n", i, Local.Buffer, Expected);
        RtlFreeUnicodeString(&Real);
        RtlFreeUnicodeString(&Local);
    }
}

START_TEST(RtlPathNames)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    WCHAR OldDirectory[MAX_PATH], Windows[MAX_PATH], DriveDirectory[MAX_PATH];
    BOOL HasDriveDirectory;

#define GET(Name) p##Name = (PVOID)GetProcAddress(Ntdll, #Name)
    GET(RtlIsDosDeviceName_U);
    GET(RtlGetFullPathName_UEx);
    GET(RtlGetFullPathName_UstrEx);
    GET(RtlGetLengthWithoutLastFullDosOrNtPathElement);
    GET(RtlGetLengthWithoutTrailingPathSeperators);
    GET(RtlDosPathNameToNtPathName_U_WithStatus);
    GET(RtlDosPathNameToRelativeNtPathName_U_WithStatus);
    GET(RtlNtPathNameToDosPathName);
    GET(RtlComputePrivatizedDllName_U);
    GET(RtlDosSearchPath_Ustr);
    GET(RtlAreLongPathsEnabled);
#undef GET

    GetCurrentDirectoryW(RTL_NUMBER_OF(OldDirectory), OldDirectory);
    GetWindowsDirectoryW(Windows, RTL_NUMBER_OF(Windows));
    SystemDrive = Windows[0];
    if (_wcsicmp(Windows + 1, L":\\Windows") || GetDriveTypeW(L"Q:\\") != DRIVE_NO_ROOT_DIR)
    {
        skip("Needs X:\\Windows and no drive Q:\n");
        return;
    }
    HasDriveDirectory = GetEnvironmentVariableW(L"=Q:", DriveDirectory, RTL_NUMBER_OF(DriveDirectory)) != 0;
    ok(SetCurrentDirectoryW(Path(L"S:\\Windows\\System32")), "Error %lu\n", GetLastError());

    CheckDriveDirectory();
    CheckNames();
    CheckStringForms();
    CheckLongNames();
    CheckCurrentDirectories();
    CheckNtToDos();
    CheckSearch();
    CheckPrivatizedNames();

    SetEnvironmentVariableW(L"=Q:", HasDriveDirectory ? DriveDirectory : NULL);
    ok(SetCurrentDirectoryW(OldDirectory), "Error %lu\n", GetLastError());
}
