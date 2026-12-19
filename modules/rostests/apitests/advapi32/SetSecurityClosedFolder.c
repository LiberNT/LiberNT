/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an owner can set the permissions of a folder that nobody may list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <aclapi.h>
#include <sddl.h>

static WCHAR Parent[MAX_PATH], Child[MAX_PATH], File[MAX_PATH];
static PWSTR User;

static void
SetRaw(PCWSTR Path, PCWSTR Dacl)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    WCHAR Text[256];

    swprintf(Text, ARRAYSIZE(Text), L"O:%ls%ls", User, Dacl);
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(Text, SDDL_REVISION_1, &Descriptor, NULL), "got %lu\n", GetLastError());
    ok(SetFileSecurityW(Path, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, Descriptor), "%ls: got %lu\n", Path, GetLastError());
    LocalFree(Descriptor);
}

static DWORD
SetNamed(PCWSTR Path, PCWSTR Ace)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    BOOL Present, Defaulted;
    WCHAR Text[256];
    DWORD Error;
    PACL Dacl;

    swprintf(Text, ARRAYSIZE(Text), Ace, User);
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(Text, SDDL_REVISION_1, &Descriptor, NULL), "got %lu\n", GetLastError());
    ok(GetSecurityDescriptorDacl(Descriptor, &Present, &Dacl, &Defaulted) && Present, "got %lu\n", GetLastError());
    Error = SetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                  NULL, NULL, Dacl, NULL);
    LocalFree(Descriptor);
    return Error;
}

static LONG
CountInherited(PCWSTR Path)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    LONG Count = 0;
    DWORD Error;
    PVOID Ace;
    PACL Dacl;
    ULONG Index;

    Error = GetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &Dacl, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "%ls: got %lu\n", Path, Error);
    if (Error != ERROR_SUCCESS)
        return -1;
    for (Index = 0; Dacl && GetAce(Dacl, Index, &Ace); ++Index)
        Count += (((PACE_HEADER)Ace)->AceFlags & INHERITED_ACE) != 0;
    LocalFree(Descriptor);
    return Count;
}

static BOOL
CanList(PCWSTR Path)
{
    WCHAR Pattern[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    swprintf(Pattern, ARRAYSIZE(Pattern), L"%ls\\*", Path);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(Find);
    return TRUE;
}

static void
CloseTree(void)
{
    SetRaw(File, L"D:");
    SetRaw(Child, L"D:");
    ok(!CanList(Child), "the folder can be listed\n");
}

START_TEST(SetSecurityClosedFolder)
{
    BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    WCHAR Temp[MAX_PATH];
    HANDLE Token, Handle;
    DWORD Size, Error;

    OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token);
    GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Size);
    CloseHandle(Token);
    ConvertSidToStringSidW(((PTOKEN_USER)Buffer)->User.Sid, &User);

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    swprintf(Parent, ARRAYSIZE(Parent), L"%lsclosed%lu", Temp, GetCurrentProcessId());
    swprintf(Child, ARRAYSIZE(Child), L"%ls\\c", Parent);
    swprintf(File, ARRAYSIZE(File), L"%ls\\x.txt", Child);
    ok(CreateDirectoryW(Parent, NULL), "got %lu\n", GetLastError());
    ok(CreateDirectoryW(Child, NULL), "got %lu\n", GetLastError());
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    CloseHandle(Handle);

    CloseTree();
    Error = SetNamed(Child, L"D:P");
    ok(Error == ERROR_SUCCESS, "closing a closed folder returned %lu\n", Error);
    ok(!CanList(Child), "the folder can be listed\n");
    ok(CountInherited(File) == 0, "the file inherited from a closed folder\n");

    Error = SetNamed(Child, L"D:P(A;OICI;FA;;;%ls)");
    ok(Error == ERROR_SUCCESS, "opening a closed folder returned %lu\n", Error);
    ok(CanList(Child), "the folder cannot be listed\n");
    ok(CountInherited(File) == 1, "the file did not inherit\n");

    CloseTree();
    Error = SetNamed(Parent, L"D:P(A;OICI;FA;;;%ls)");
    ok(Error == ERROR_SUCCESS, "opening the parent of a closed folder returned %lu\n", Error);
    ok(CountInherited(Child) == 0, "the closed folder inherited\n");
    ok(!CanList(Child), "the closed folder can be listed\n");
    ok(CountInherited(File) == 0, "the file in the closed folder inherited\n");

    SetNamed(Child, L"D:P(A;OICI;FA;;;%ls)");
    DeleteFileW(File);
    RemoveDirectoryW(Child);
    ok(RemoveDirectoryW(Parent), "got %lu\n", GetLastError());
    LocalFree(User);
}
