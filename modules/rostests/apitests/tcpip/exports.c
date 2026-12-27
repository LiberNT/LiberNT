/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the public export surface of the installed TCP/IP driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <ndk/rtlfuncs.h>

START_TEST(exports)
{
    static const char * const Names[] = {"IPAddInterface", "IPDelInterface", "LookupRoute"};
    static const WCHAR Suffix[] = L"\\drivers\\tcpip.sys";
    WCHAR Path[MAX_PATH];
    HANDLE File, Section;
    BYTE *Base;
    PIMAGE_EXPORT_DIRECTORY Exports;
    ULONG Size = 0, i, j;
    UINT Length;

    Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    ok(Length && Length <= ARRAYSIZE(Path) - ARRAYSIZE(Suffix), "system path length %u\n", Length);
    if (!Length || Length > ARRAYSIZE(Path) - ARRAYSIZE(Suffix))
        return;
    memcpy(Path + Length, Suffix, sizeof(Suffix));
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "cannot open tcpip.sys, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Section = CreateFileMappingW(File, NULL, PAGE_READONLY | SEC_IMAGE, 0, 0, NULL);
    ok(Section != NULL, "cannot map driver image, error %lu\n", GetLastError());
    CloseHandle(File);
    if (!Section)
        return;
    Base = MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 0);
    ok(Base != NULL, "cannot read driver image, error %lu\n", GetLastError());
    CloseHandle(Section);
    if (!Base)
        return;
    Exports = RtlImageDirectoryEntryToData(Base, TRUE, IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
    ok(!Exports || Size >= sizeof(*Exports), "short export directory, size %lu\n", Size);
    if (!Exports || Size >= sizeof(*Exports))
    {
        for (i = 0; i < ARRAYSIZE(Names); ++i)
        {
            BOOL Found = FALSE;
            if (Exports && Exports->NumberOfNames)
            {
                const DWORD *Table = (const DWORD *)(Base + Exports->AddressOfNames);
                for (j = 0; j < Exports->NumberOfNames; ++j)
                {
                    if (!strcmp((const char *)Base + Table[j], Names[i]))
                    {
                        Found = TRUE;
                        break;
                    }
                }
            }
            ok(!Found, "unexpected export %s\n", Names[i]);
        }
    }
    UnmapViewOfFile(Base);
}
