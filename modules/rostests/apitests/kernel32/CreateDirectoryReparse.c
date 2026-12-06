/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test CreateDirectoryW on a directory symbolic link
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static void
CleanUp(PCWSTR Base)
{
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, MAX_PATH, L"%s\\broken", Base);
    RemoveDirectoryW(Path);
    StringCchPrintfW(Path, MAX_PATH, L"%s\\broken2", Base);
    RemoveDirectoryW(Path);
    StringCchPrintfW(Path, MAX_PATH, L"%s\\missing2", Base);
    RemoveDirectoryW(Path);
    StringCchPrintfW(Path, MAX_PATH, L"%s\\valid", Base);
    RemoveDirectoryW(Path);
    StringCchPrintfW(Path, MAX_PATH, L"%s\\missing", Base);
    RemoveDirectoryW(Path);
    StringCchPrintfW(Path, MAX_PATH, L"%s\\target", Base);
    RemoveDirectoryW(Path);
    RemoveDirectoryW(Base);
}

START_TEST(CreateDirectoryReparse)
{
    WCHAR Base[MAX_PATH], Link[MAX_PATH], Target[MAX_PATH];
    DWORD Attributes;
    BOOL Ret;

    GetTempPathW(MAX_PATH, Base);
    StringCchCatW(Base, MAX_PATH, L"CreateDirectoryReparse");
    CleanUp(Base);
    ok(CreateDirectoryW(Base, NULL), "CreateDirectoryW(base) failed: %lu\n", GetLastError());

    StringCchPrintfW(Link, MAX_PATH, L"%s\\broken", Base);
    StringCchPrintfW(Target, MAX_PATH, L"%s\\missing", Base);
    if (!CreateSymbolicLinkW(Link, Target, SYMBOLIC_LINK_FLAG_DIRECTORY))
    {
        skip("CreateSymbolicLinkW failed: %lu\n", GetLastError());
        CleanUp(Base);
        return;
    }

    SetLastError(0xdeadbeef);
    Ret = CreateDirectoryW(Link, NULL);
    ok(!Ret, "CreateDirectoryW on a broken directory link succeeded\n");
    ok(GetLastError() == ERROR_ALREADY_EXISTS, "error %lu\n", GetLastError());
    ok(GetFileAttributesW(Target) == INVALID_FILE_ATTRIBUTES, "the link target was created\n");
    Attributes = GetFileAttributesW(Link);
    ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_REPARSE_POINT),
       "link attributes %lx\n", Attributes);

    StringCchPrintfW(Link, MAX_PATH, L"%s\\broken2", Base);
    StringCchPrintfW(Target, MAX_PATH, L"%s\\missing2", Base);
    ok(CreateSymbolicLinkW(Link, Target, SYMBOLIC_LINK_FLAG_DIRECTORY), "CreateSymbolicLinkW(broken2) failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = CreateDirectoryExW(Base, Link, NULL);
    ok(!Ret, "CreateDirectoryExW on a broken directory link succeeded\n");
    ok(GetLastError() == ERROR_ALREADY_EXISTS, "CreateDirectoryExW error %lu\n", GetLastError());
    ok(GetFileAttributesW(Target) == INVALID_FILE_ATTRIBUTES, "CreateDirectoryExW created the link target\n");

    StringCchPrintfW(Link, MAX_PATH, L"%s\\valid", Base);
    StringCchPrintfW(Target, MAX_PATH, L"%s\\target", Base);
    ok(CreateDirectoryW(Target, NULL), "CreateDirectoryW(target) failed: %lu\n", GetLastError());
    ok(CreateSymbolicLinkW(Link, Target, SYMBOLIC_LINK_FLAG_DIRECTORY), "CreateSymbolicLinkW failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = CreateDirectoryW(Link, NULL);
    ok(!Ret, "CreateDirectoryW on a valid directory link succeeded\n");
    ok(GetLastError() == ERROR_ALREADY_EXISTS, "valid link error %lu\n", GetLastError());

    CleanUp(Base);
}
