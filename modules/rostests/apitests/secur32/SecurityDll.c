/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that 64-bit and 32-bit programs can load security.dll
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <stdio.h>
#define SECURITY_WIN32
#include <security.h>

static void
TestLoad(void)
{
    ENUMERATE_SECURITY_PACKAGES_FN_W pEnumerateSecurityPackagesW;
    FREE_CONTEXT_BUFFER_FN pFreeContextBuffer;
    PSecPkgInfoW Packages = NULL;
    SECURITY_STATUS Status;
    ULONG Count = 0;
    HMODULE Module;

    Module = LoadLibraryExW(L"security.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ok(Module != NULL, "security.dll does not load, error %lu\n", GetLastError());
    if (!Module)
        return;

    pEnumerateSecurityPackagesW = (ENUMERATE_SECURITY_PACKAGES_FN_W)GetProcAddress(Module, "EnumerateSecurityPackagesW");
    pFreeContextBuffer = (FREE_CONTEXT_BUFFER_FN)GetProcAddress(Module, "FreeContextBuffer");
    ok(pEnumerateSecurityPackagesW != NULL, "EnumerateSecurityPackagesW is missing\n");
    ok(pFreeContextBuffer != NULL, "FreeContextBuffer is missing\n");
    if (pEnumerateSecurityPackagesW && pFreeContextBuffer)
    {
        Status = pEnumerateSecurityPackagesW(&Count, &Packages);
        ok(Status == SEC_E_OK, "EnumerateSecurityPackagesW returned %#lx\n", Status);
        ok(Count != 0, "no security package\n");
        ok(Packages != NULL, "no package information\n");
        if (Packages)
        {
            Status = pFreeContextBuffer(Packages);
            ok(Status == SEC_E_OK, "FreeContextBuffer returned %#lx\n", Status);
        }
    }
    FreeLibrary(Module);
}

static void
TestWow64File(void)
{
    WCHAR Path[MAX_PATH];
    UINT Length;

    Length = GetSystemWow64DirectoryW(Path, ARRAYSIZE(Path));
    if (!Length)
    {
        skip("no directory for 32-bit libraries, error %lu\n", GetLastError());
        return;
    }
    _snwprintf(Path + Length, ARRAYSIZE(Path) - Length, L"\\security.dll");
    Path[ARRAYSIZE(Path) - 1] = UNICODE_NULL;
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%ls is missing, error %lu\n", Path, GetLastError());
}

START_TEST(SecurityDll)
{
    TestLoad();
    TestWow64File();
}
