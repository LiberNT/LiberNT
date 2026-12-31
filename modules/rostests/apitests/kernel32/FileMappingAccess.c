/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desired access of file mapping handles and views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void
TestImageAttributes(void)
{
    static const struct
    {
        DWORD Attributes;
        DWORD Error;
    } Tests[] =
    {
        { SEC_IMAGE, ERROR_SUCCESS },
        { SEC_IMAGE | SEC_NOCACHE, ERROR_SUCCESS },
        { SEC_IMAGE | SEC_WRITECOMBINE, ERROR_INVALID_PARAMETER },
        { SEC_IMAGE | SEC_COMMIT, ERROR_INVALID_PARAMETER },
        { SEC_IMAGE | SEC_RESERVE, ERROR_INVALID_PARAMETER },
        { SEC_IMAGE | 0x400000, ERROR_INVALID_PARAMETER },
        { SEC_IMAGE | 0x80000, ERROR_INVALID_PARAMETER },
        { SEC_IMAGE | 0x20000, ERROR_INVALID_PARAMETER }
    };
    WCHAR Path[MAX_PATH];
    HANDLE File, Mapping;
    ULONG Index;

    GetSystemDirectoryW(Path, RTL_NUMBER_OF(Path));
    StringCchCatW(Path, RTL_NUMBER_OF(Path), L"\\kernel32.dll");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        SetLastError(0xdeadbeef);
        Mapping = CreateFileMappingW(File, NULL, PAGE_READONLY | Tests[Index].Attributes, 0, 0, NULL);
        ok((Mapping != NULL) == !Tests[Index].Error, "attributes %lx: mapping %p\n", Tests[Index].Attributes, Mapping);
        ok(GetLastError() == Tests[Index].Error, "attributes %lx: error %lu\n", Tests[Index].Attributes, GetLastError());
        if (Mapping)
            CloseHandle(Mapping);
    }
    CloseHandle(File);
}

START_TEST(FileMappingAccess)
{
    static const struct
    {
        DWORD Access;
        DWORD Protect;
        DWORD Error;
    } Tests[] =
    {
        { 0, PAGE_NOACCESS, 0 },
        { FILE_MAP_COPY, PAGE_WRITECOPY, 0 },
        { FILE_MAP_WRITE, PAGE_READWRITE, 0 },
        { FILE_MAP_COPY | FILE_MAP_WRITE, PAGE_READWRITE, 0 },
        { FILE_MAP_READ, PAGE_READONLY, 0 },
        { FILE_MAP_READ | FILE_MAP_COPY, PAGE_READONLY, 0 },
        { FILE_MAP_ALL_ACCESS, PAGE_READWRITE, 0 },
        { FILE_MAP_READ | FILE_MAP_EXECUTE, PAGE_EXECUTE_READ, 0 },
        { FILE_MAP_WRITE | FILE_MAP_EXECUTE, PAGE_EXECUTE_READWRITE, 0 },
        { FILE_MAP_COPY | FILE_MAP_EXECUTE, PAGE_EXECUTE_WRITECOPY, 0 },
        { FILE_MAP_READ | 0x20000000, 0, ERROR_INVALID_PARAMETER },
        { FILE_MAP_READ | 0x40000000, 0, ERROR_INVALID_PARAMETER },
        { FILE_MAP_READ | 0x80000000, 0, ERROR_INVALID_PARAMETER }
    };
    MEMORY_BASIC_INFORMATION Info;
    HANDLE Mapping, Opened;
    ULONG Index;
    PVOID View;

    Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_EXECUTE_READWRITE, 0, 0x10000, L"FileMappingAccess");
    ok(Mapping != NULL, "error %lu\n", GetLastError());
    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        SetLastError(0xdeadbeef);
        View = MapViewOfFile(Mapping, Tests[Index].Access, 0, 0, 0);
        ok((View != NULL) == !Tests[Index].Error, "access %lx: view %p, error %lu\n", Tests[Index].Access, View, GetLastError());
        ok(GetLastError() == (Tests[Index].Error ? Tests[Index].Error : 0xdeadbeef), "access %lx: error %lu\n", Tests[Index].Access, GetLastError());
        if (!View)
            continue;
        if (!Tests[Index].Error)
        {
            ok(VirtualQuery(View, &Info, sizeof(Info)) != 0, "error %lu\n", GetLastError());
            ok(Info.Protect == Tests[Index].Protect, "access %lx: protection %lx\n", Tests[Index].Access, Info.Protect);
        }
        ok(UnmapViewOfFile(View), "error %lu\n", GetLastError());
    }

    Opened = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_EXECUTE, FALSE, L"FileMappingAccess");
    ok(Opened != NULL, "error %lu\n", GetLastError());
    View = MapViewOfFile(Opened, FILE_MAP_READ | FILE_MAP_EXECUTE, 0, 0, 0);
    ok(View != NULL, "error %lu\n", GetLastError());
    if (View)
        UnmapViewOfFile(View);
    SetLastError(0xdeadbeef);
    View = MapViewOfFile(Opened, FILE_MAP_WRITE, 0, 0, 0);
    ok(View == NULL && GetLastError() == ERROR_ACCESS_DENIED, "view %p, error %lu\n", View, GetLastError());
    CloseHandle(Opened);
    CloseHandle(Mapping);

    TestImageAttributes();
}
