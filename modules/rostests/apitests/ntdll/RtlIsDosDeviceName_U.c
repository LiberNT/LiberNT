/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for RtlIsDosDeviceName_U and the NT paths of DOS device names
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

/* A leading '*' means a drive path under the current directory that ends with the rest */
static const struct
{
    PCWSTR Path;
    ULONG Device;
    PCWSTR NtPath;
} Tests[] =
{
    { L"con", 0x00000006, L"\\??\\con" },
    { L"CON", 0x00000006, L"\\??\\CON" },
    { L"nul", 0x00000006, L"\\??\\nul" },
    { L"aux", 0x00000006, L"\\??\\aux" },
    { L"prn", 0x00000006, L"\\??\\prn" },
    { L"com1", 0x00000008, L"\\??\\com1" },
    { L"lpt1", 0x00000008, L"\\??\\lpt1" },
    { L"com0", 0x00000000, L"*\\com0" },
    { L"com9", 0x00000008, L"\\??\\com9" },
    { L"conin$", 0x0000000c, L"\\??\\conin$" },
    { L"conout$", 0x0000000e, L"\\??\\conout$" },
    { L"con.txt", 0x00000000, L"*\\con.txt" },
    { L"nul.txt", 0x00000000, L"*\\nul.txt" },
    { L"aux.c", 0x00000000, L"*\\aux.c" },
    { L"prn.log", 0x00000000, L"*\\prn.log" },
    { L"com1.txt", 0x00000000, L"*\\com1.txt" },
    { L"lpt1.txt", 0x00000000, L"*\\lpt1.txt" },
    { L"conin$.txt", 0x00000000, L"*\\conin$.txt" },
    { L"CON.TXT", 0x00000000, L"*\\CON.TXT" },
    { L"con.", 0x00000006, L"\\??\\con" },
    { L"con ", 0x00000006, L"\\??\\con" },
    { L"con  .", 0x00000006, L"\\??\\con" },
    { L"con:", 0x00000006, L"\\??\\con" },
    { L"nul:", 0x00000006, L"\\??\\nul" },
    { L"con:.txt", 0x00000000, L"*\\con:.txt" },
    { L"con .txt", 0x00000000, L"*\\con .txt" },
    { L"nul . txt", 0x00000000, L"*\\nul . txt" },
    { L"conx", 0x00000000, L"*\\conx" },
    { L"con1", 0x00000000, L"*\\con1" },
    { L"aux.c.d", 0x00000000, L"*\\aux.c.d" },
    { L"con.tar.gz", 0x00000000, L"*\\con.tar.gz" },
    { L"c:\\dir\\con", 0x00000000, L"\\??\\c:\\dir\\con" },
    { L"c:\\dir\\con.txt", 0x00000000, L"\\??\\c:\\dir\\con.txt" },
    { L"c:\\dir\\nul", 0x000e0006, NULL },
    { L"c:\\dir\\nul.txt", 0x00000000, L"\\??\\c:\\dir\\nul.txt" },
    { L"c:\\dir\\aux.c", 0x00000000, L"\\??\\c:\\dir\\aux.c" },
    { L"c:\\dir\\com1.txt", 0x00000000, L"\\??\\c:\\dir\\com1.txt" },
    { L"c:\\dir\\CON.TXT", 0x00000000, L"\\??\\c:\\dir\\CON.TXT" },
    { L"c:/dir/nul.txt", 0x00000000, L"\\??\\c:\\dir\\nul.txt" },
    { L"c:\\dir\\nul. ", 0x000e0006, NULL },
    { L"c:\\dir\\nul .txt", 0x00000000, L"\\??\\c:\\dir\\nul .txt" },
    { L"c:\\dir\\nul:", 0x000e0006, NULL },
    { L"c:\\dir\\con\\", 0x00000000, L"\\??\\c:\\dir\\con\\" },
    { L"dir\\con", 0x00000000, L"*\\dir\\con" },
    { L"dir\\con.txt", 0x00000000, L"*\\dir\\con.txt" },
    { L".\\nul", 0x00040006, L"\\??\\nul" },
    { L"..\\con.txt", 0x00000000, L"*\\con.txt" },
    { L"c:con", 0x00000000, L"*\\con" },
    { L"c:con.txt", 0x00000000, L"*\\con.txt" },
    { L"c:nul:", 0x00040006, L"\\??\\nul" },
    { L"\\\\.\\con", 0x00000000, L"\\??\\con" },
    { L"\\\\?\\c:\\con", 0x00000000, L"\\??\\c:\\con" },
    { L"\\??\\con", 0x00000000, L"\\??\\con" },
    { L"c:\\nul:", 0x00060006, L"\\??\\nul" },
    { L"c:\\nul::", 0x00060006, L"\\??\\nul" },
    { L"c:NUL  ....  ", 0x00040006, L"\\??\\NUL" },
    { L"c:nul. . . :", 0x00040006, L"\\??\\nul" },
    { L"c:nul . . :", 0x00040006, L"\\??\\nul" },
    { L"c:prn     ", 0x00000000, L"*\\prn" },
    { L"c:prn.......", 0x00000000, L"*\\prn" },
    { L"c:com5:", 0x00000000, L"*\\com5:" },
    { L"CoM4:", 0x00000008, L"\\??\\CoM4" },
    { L"lpt9:", 0x00000008, L"\\??\\lpt9" },
    { L"c:\\lpt0.txt", 0x00000000, L"\\??\\c:\\lpt0.txt" },
    { L"\\\\foo\\nul", 0x00000000, L"\\??\\UNC\\foo\\nul" },
    { L"c:\\nul\\foo", 0x00000000, L"\\??\\c:\\nul\\foo" },
    { L"\\??\\CONIN$", 0x00000000, L"\\??\\CONIN$" },
    { L"\\??\\CONOUT$", 0x00000000, L"\\??\\CONOUT$" },
    { L"\\??\\CONERR$", 0x00000000, L"\\??\\CONERR$" },
    { L"\\??\\nul", 0x00080006, L"\\??\\nul" },
    { L"\\??\\nul.txt", 0x00000000, L"\\??\\nul.txt" },
    { L"c:\\dir\\conin$", 0x00000000, L"\\??\\c:\\dir\\conin$" },
    { L"c:\\conout$", 0x00000000, L"\\??\\c:\\conout$" },
    { L".\\conin$", 0x00000000, L"*\\conin$" },
    { L"c:conin$", 0x00000000, L"*\\conin$" },
    { L"dir\\conout$", 0x00000000, L"*\\dir\\conout$" },
    { L"conin$:", 0x0000000c, L"\\??\\conin$" },
    { L"c:\\conin$.txt", 0x00000000, L"\\??\\c:\\conin$.txt" },
    { L"\\??\\c:\\nul", 0x000e0006, L"\\??\\c:\\nul" },
    { L"c:\\nul", 0x00060006, L"\\??\\nul" },
};

static BOOLEAN
MatchNtPath(
    _In_ PCUNICODE_STRING NtPath,
    _In_ PCWSTR Expected)
{
    SIZE_T Length = NtPath->Length / sizeof(WCHAR), Tail;

    if (Expected[0] != L'*')
        return Length == wcslen(Expected) && !wcsncmp(NtPath->Buffer, Expected, Length);

    Tail = wcslen(Expected + 1);
    return Length >= Tail + 6 && !wcsncmp(NtPath->Buffer, L"\\??\\", 4) && NtPath->Buffer[5] == L':' &&
           NtPath->Buffer[6] == L'\\' && !wcsncmp(NtPath->Buffer + Length - Tail, Expected + 1, Tail);
}

START_TEST(RtlIsDosDeviceName_U)
{
    UNICODE_STRING NtPath;
    BOOLEAN Converted;
    ULONG Index, Device;

    ok(GetFileAttributesW(L"c:\\dir") == INVALID_FILE_ATTRIBUTES, "c:\\dir exists\n");

    for (Index = 0; Index < _countof(Tests); Index++)
    {
        Device = RtlIsDosDeviceName_U(Tests[Index].Path);
        ok(Device == Tests[Index].Device, "[%ls] RtlIsDosDeviceName_U returned 0x%08lx, expected 0x%08lx\n",
           Tests[Index].Path, Device, Tests[Index].Device);

        RtlInitUnicodeString(&NtPath, NULL);
        Converted = RtlDosPathNameToNtPathName_U(Tests[Index].Path, &NtPath, NULL, NULL);
        if (!Tests[Index].NtPath)
        {
            ok(!Converted, "[%ls] converted to %.*ls\n", Tests[Index].Path,
               (int)(NtPath.Length / sizeof(WCHAR)), NtPath.Buffer);
        }
        else
        {
            ok(Converted, "[%ls] RtlDosPathNameToNtPathName_U failed\n", Tests[Index].Path);
            if (Converted)
                ok(MatchNtPath(&NtPath, Tests[Index].NtPath), "[%ls] NT path %.*ls, expected %ls\n",
                   Tests[Index].Path, (int)(NtPath.Length / sizeof(WCHAR)), NtPath.Buffer, Tests[Index].NtPath);
        }
        if (Converted)
            RtlFreeUnicodeString(&NtPath);
    }
}
