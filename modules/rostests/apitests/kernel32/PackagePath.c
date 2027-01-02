/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test GetPackagePath for a package that is not installed and for bad arguments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <appmodel.h>

typedef LONG (WINAPI *FN_GETPACKAGEPATH)(const PACKAGE_ID *, UINT32, UINT32 *, PWSTR);

START_TEST(PackagePath)
{
    static const struct { UINT32 Architecture; LONG Error; } Architectures[] =
        { { 13, ERROR_INVALID_PARAMETER }, { 14, ERROR_NOT_FOUND }, { 15, ERROR_INVALID_PARAMETER },
          { 65534, ERROR_INVALID_PARAMETER }, { 65535, ERROR_NOT_FOUND } };
    UINT32 i;
    FN_GETPACKAGEPATH pGetPackagePath;
    PACKAGE_ID Id = {0};
    WCHAR Path[MAX_PATH];
    UINT32 Length;
    LONG Error;

    pGetPackagePath = (FN_GETPACKAGEPATH)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetPackagePath");
    ok(pGetPackagePath != NULL, "GetPackagePath is missing\n");
    if (!pGetPackagePath)
        return;

    Id.processorArchitecture = PROCESSOR_ARCHITECTURE_AMD64;
    Id.version.Major = 1;
    Id.name = (PWSTR)L"LiberNT.NoSuchPackage";
    Id.publisherId = (PWSTR)L"8wekyb3d8bbwe";

    Length = 0;
    Error = pGetPackagePath(&Id, 0, &Length, NULL);
    ok(Error == ERROR_NOT_FOUND, "got %ld\n", Error);
    ok(Length == 0, "length %u\n", Length);
    Length = ARRAYSIZE(Path);
    Error = pGetPackagePath(&Id, 0, &Length, Path);
    ok(Error == ERROR_NOT_FOUND, "got %ld\n", Error);
    Error = pGetPackagePath(NULL, 0, &Length, Path);
    ok(Error == ERROR_INVALID_PARAMETER, "got %ld\n", Error);
    Error = pGetPackagePath(&Id, 0, NULL, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "got %ld\n", Error);
    Length = 5;
    Error = pGetPackagePath(&Id, 0, &Length, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "got %ld\n", Error);
    ok(Length == 5, "length %u\n", Length);

    for (i = 0; i < _countof(Architectures); i++)
    {
        Id.processorArchitecture = Architectures[i].Architecture;
        Length = 0;
        Error = pGetPackagePath(&Id, 0, &Length, NULL);
        ok(Error == Architectures[i].Error, "architecture %u: got %ld\n", Id.processorArchitecture, Error);
    }
    Id.processorArchitecture = PROCESSOR_ARCHITECTURE_AMD64;

    Id.publisherId = NULL;
    Id.publisher = (PWSTR)L"CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US";
    Length = 0;
    Error = pGetPackagePath(&Id, 0, &Length, NULL);
    ok(Error == ERROR_NOT_FOUND, "publisher only: got %ld\n", Error);
    Id.publisher = (PWSTR)L"";
    Length = 0;
    Error = pGetPackagePath(&Id, 0, &Length, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "empty publisher: got %ld\n", Error);
    ok(Length == 0, "length %u\n", Length);
    Path[0] = 0xcccc;
    Length = ARRAYSIZE(Path);
    Error = pGetPackagePath(&Id, 0, &Length, Path);
    ok(Error == ERROR_INVALID_PARAMETER, "empty publisher with a buffer: got %ld\n", Error);
    ok(Length == ARRAYSIZE(Path), "length %u\n", Length);
    ok(Path[0] == 0xcccc, "the buffer was written\n");
    Id.publisher = NULL;
    Length = 0;
    Error = pGetPackagePath(&Id, 0, &Length, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "no publisher at all: got %ld\n", Error);
}
