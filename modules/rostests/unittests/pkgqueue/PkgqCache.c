/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the download cache the installers share
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winioctl.h>
#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>
#include <ndk/umtypes.h>
#include <ndk/iotypes.h>
#include <libernt/pkgqueue.h>

#define FOREIGN_SECURITY L"O:%sD:P(A;OICI;FA;;;WD)"
#define PLANTED_KEY L"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"

static WCHAR TestUrl[2][128];

static BOOL
WriteTestFile(PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;
    BOOL Result;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, "package", 7, &Written, NULL) && Written == 7;
    CloseHandle(File);
    return Result;
}

static BOOL
EntryOf(PCWSTR Path, PWSTR Entry, SIZE_T cchEntry)
{
    PCWSTR Last = wcsrchr(Path, L'\\');

    return Last && SUCCEEDED(StringCchCopyNW(Entry, cchEntry, Path, (SIZE_T)(Last - Path)));
}

static BOOL
Exists(PCWSTR Path)
{
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL
CreateJunction(PCWSTR Directory, PCWSTR DosTarget)
{
    UCHAR Buffer[FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) + 2 * MAX_PATH * sizeof(WCHAR)];
    PREPARSE_DATA_BUFFER Reparse = (PREPARSE_DATA_BUFFER)Buffer;
    WCHAR NtTarget[MAX_PATH];
    USHORT TargetLength;
    DWORD Returned;
    HANDLE Handle;
    BOOL Set;

    if (FAILED(StringCchPrintfW(NtTarget, ARRAYSIZE(NtTarget), L"\\??\\%s", DosTarget)) ||
        !CreateDirectoryW(Directory, NULL))
    {
        return FALSE;
    }
    TargetLength = (USHORT)(wcslen(NtTarget) * sizeof(WCHAR));
    Handle = CreateFileW(Directory, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    ZeroMemory(Buffer, sizeof(Buffer));
    Reparse->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    Reparse->MountPointReparseBuffer.SubstituteNameLength = TargetLength;
    Reparse->MountPointReparseBuffer.PrintNameOffset = TargetLength + sizeof(WCHAR);
    CopyMemory(Reparse->MountPointReparseBuffer.PathBuffer, NtTarget, TargetLength);
    Reparse->ReparseDataLength = (USHORT)(FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) -
                                          FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) +
                                          TargetLength + 2 * sizeof(WCHAR));
    Set = DeviceIoControl(Handle, FSCTL_SET_REPARSE_POINT, Reparse,
                          FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) + Reparse->ReparseDataLength,
                          NULL, 0, &Returned, NULL);
    CloseHandle(Handle);
    return Set;
}

static VOID
RemoveTree(PCWSTR Folder)
{
    WCHAR Pattern[MAX_PATH], Child[MAX_PATH];
    WIN32_FIND_DATAW Data;
    DWORD Attributes = GetFileAttributesW(Folder);
    HANDLE Find;

    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return;
    if (!(Attributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
        SUCCEEDED(StringCchPrintfW(Pattern, ARRAYSIZE(Pattern), L"%s\\*", Folder)) &&
        (Find = FindFirstFileW(Pattern, &Data)) != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L"..") ||
                FAILED(StringCchPrintfW(Child, ARRAYSIZE(Child), L"%s\\%s", Folder, Data.cFileName)))
            {
                continue;
            }
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTree(Child);
            else
                DeleteFileW(Child);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryW(Folder);
}

static BOOL
CreateForeignDirectory(PCWSTR Path)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };
    DECLSPEC_ALIGN(8) BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    WCHAR Sddl[256];
    PWSTR Sid = NULL;
    HANDLE Token;
    DWORD Length;
    BOOL Created = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    if (GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Length) &&
        ConvertSidToStringSidW(((PTOKEN_USER)Buffer)->User.Sid, &Sid) &&
        SUCCEEDED(StringCchPrintfW(Sddl, ARRAYSIZE(Sddl), FOREIGN_SECURITY, Sid)) &&
        ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Attributes.lpSecurityDescriptor,
                                                             NULL))
    {
        Created = CreateDirectoryW(Path, &Attributes);
        LocalFree(Attributes.lpSecurityDescriptor);
    }
    LocalFree(Sid);
    CloseHandle(Token);
    return Created;
}

static HANDLE
StandardUserToken(VOID)
{
    SID_IDENTIFIER_AUTHORITY Nt = { SECURITY_NT_AUTHORITY };
    SID_AND_ATTRIBUTES Deny;
    HANDLE Process, Restricted = NULL, Impersonation = NULL;
    PSID Admins;

    if (!AllocateAndInitializeSid(&Nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &Admins))
        return NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &Process))
    {
        Deny.Sid = Admins;
        Deny.Attributes = 0;
        if (CreateRestrictedToken(Process, DISABLE_MAX_PRIVILEGE, 1, &Deny, 0, NULL, 0, NULL, &Restricted))
        {
            DuplicateTokenEx(Restricted, TOKEN_IMPERSONATE | TOKEN_QUERY, NULL, SecurityImpersonation,
                             TokenImpersonation, &Impersonation);
            CloseHandle(Restricted);
        }
        CloseHandle(Process);
    }
    FreeSid(Admins);
    return Impersonation;
}

static BOOL
IsTrustedSid(PSID Sid)
{
    return IsWellKnownSid(Sid, WinLocalSystemSid) || IsWellKnownSid(Sid, WinBuiltinAdministratorsSid);
}

static BOOL
IsAdministratorUser(VOID)
{
    DECLSPEC_ALIGN(8) BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE], Sid[SECURITY_MAX_SID_SIZE];
    DWORD Length, Size = sizeof(Sid);
    BOOL Member = FALSE, System;
    HANDLE Token;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    System = !GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Length) ||
             IsWellKnownSid(((PTOKEN_USER)Buffer)->User.Sid, WinLocalSystemSid);
    CloseHandle(Token);
    return !System && CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Sid, &Size) &&
           CheckTokenMembership(NULL, Sid, &Member) && Member;
}

static BOOL
DaclProtected(PCWSTR Path)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    DWORD Revision;
    PACL Dacl;

    if (GetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &Dacl, NULL,
                              &Descriptor) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    GetSecurityDescriptorControl(Descriptor, &Control, &Revision);
    LocalFree(Descriptor);
    return (Control & SE_DACL_PROTECTED) != 0;
}

static VOID
CheckTrustedRoot(PCWSTR Root, HANDLE UserToken, PCSTR What)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    ACL_SIZE_INFORMATION Size = { 0 };
    PACCESS_ALLOWED_ACE Ace;
    WCHAR Probe[MAX_PATH];
    DWORD Attributes, Revision, Index, Error;
    PSID Owner = NULL;
    PACL Dacl = NULL;
    HANDLE Handle;
    BOOL Created;

    Attributes = GetFileAttributesW(Root);
    ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY) &&
           !(Attributes & FILE_ATTRIBUTE_REPARSE_POINT),
       "%s: the cache root has attributes 0x%lx\n", What, Attributes);
    Error = GetNamedSecurityInfoW((PWSTR)Root, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &Owner,
                                  NULL, &Dacl, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "%s: security not read: %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(Owner && IsTrustedSid(Owner), "%s: the cache root is owned by neither SYSTEM nor Administrators\n", What);
        ok(GetSecurityDescriptorControl(Descriptor, &Control, &Revision) && (Control & SE_DACL_PROTECTED),
           "%s: DACL not protected, control 0x%x\n", What, Control);
        ok(Dacl && GetAclInformation(Dacl, &Size, sizeof(Size), AclSizeInformation) && Size.AceCount == 2,
           "%s: the cache root has %lu access entries\n", What, Size.AceCount);
        for (Index = 0; Dacl && Index < Size.AceCount; Index++)
        {
            if (!GetAce(Dacl, Index, (PVOID *)&Ace))
                continue;
            ok(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && IsTrustedSid(&Ace->SidStart),
               "%s: entry %lu grants type %u to another SID\n", What, Index, Ace->Header.AceType);
        }
        LocalFree(Descriptor);
    }

    if (!UserToken || FAILED(StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s\\probe", Root)))
        return;
    ok(SetThreadToken(NULL, UserToken), "%s: SetThreadToken failed: %lu\n", What, GetLastError());
    Handle = CreateFileW(Root, WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    Error = GetLastError();
    if (Handle != INVALID_HANDLE_VALUE)
        CloseHandle(Handle);
    Created = CreateDirectoryW(Probe, NULL);
    SetThreadToken(NULL, NULL);
    ok(Handle == INVALID_HANDLE_VALUE && Error == ERROR_ACCESS_DENIED,
       "%s: a standard user may change the access list of the cache root: %lu\n", What, Error);
    ok(!Created, "%s: a standard user created a folder in the cache root\n", What);
    if (Created)
        RemoveDirectoryW(Probe);
}

static VOID
TestOneEntryPerUrl(VOID)
{
    WCHAR First[MAX_PATH], Again[MAX_PATH], Other[MAX_PATH], Root[MAX_PATH], Entry[MAX_PATH];
    PCWSTR Key;

    ok(PkgqCachePath(TestUrl[0], L"setup.msi", First, ARRAYSIZE(First)) == ERROR_SUCCESS, "first path failed\n");
    ok(PkgqCachePath(TestUrl[0], L"setup.msi", Again, ARRAYSIZE(Again)) == ERROR_SUCCESS, "second path failed\n");
    ok(!wcscmp(First, Again), "one URL gave two paths: %S and %S\n", First, Again);
    ok(PkgqCachePath(TestUrl[1], L"setup.msi", Other, ARRAYSIZE(Other)) == ERROR_SUCCESS, "other path failed\n");
    ok(wcscmp(First, Other) != 0, "two URLs share the entry %S\n", First);

    GetSystemWindowsDirectoryW(Root, ARRAYSIZE(Root));
    StringCchCatW(Root, ARRAYSIZE(Root), L"\\Temp\\" PKGQ_CACHE_FOLDER L"\\");
    ok(!_wcsnicmp(First, Root, wcslen(Root)), "%S is not under %S\n", First, Root);
    Key = First + wcslen(Root);
    ok(wcslen(Key) == 64 + wcslen(L"\\setup.msi") && !wcscmp(Key + 64, L"\\setup.msi"), "entry name %S\n", Key);
    ok(EntryOf(First, Entry, ARRAYSIZE(Entry)) && Exists(Entry), "entry folder of %S is missing\n", First);
}

static VOID
TestRejectsFileNames(VOID)
{
    static const PCWSTR Bad[] = { L"", L"a\\b", L"a/b", L"..", L".", L"c:x", L"ready", L"READY", L"x?y" };
    WCHAR Path[MAX_PATH];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Bad); Index++)
    {
        Path[0] = L'?';
        ok(PkgqCachePath(TestUrl[0], Bad[Index], Path, ARRAYSIZE(Path)) == ERROR_INVALID_PARAMETER,
           "file name '%S' was accepted\n", Bad[Index]);
        ok(Path[0] == UNICODE_NULL, "file name '%S' left a path\n", Bad[Index]);
    }
    ok(PkgqCachePath(L"", L"setup.msi", Path, ARRAYSIZE(Path)) == ERROR_INVALID_PARAMETER, "empty URL accepted\n");
}

static VOID
TestCommitReadyDiscard(VOID)
{
    WCHAR Path[MAX_PATH], Entry[MAX_PATH];

    ok(PkgqCachePath(TestUrl[0], L"setup.msi", Path, ARRAYSIZE(Path)) == ERROR_SUCCESS, "path failed\n");
    ok(!PkgqCacheReady(Path), "an empty entry is ready\n");
    ok(PkgqCacheCommit(Path) == ERROR_FILE_NOT_FOUND, "a missing file was committed\n");
    ok(!PkgqCacheReady(Path), "a failed commit made the entry ready\n");
    ok(WriteTestFile(Path), "cannot write %S: %lu\n", Path, GetLastError());
    ok(!PkgqCacheReady(Path), "a downloaded file is ready before its commit\n");
    ok(PkgqCacheCommit(Path) == ERROR_SUCCESS, "commit failed\n");
    ok(PkgqCacheReady(Path), "a committed file is not ready\n");
    ok(DeleteFileW(Path), "cannot delete the file\n");
    ok(!PkgqCacheReady(Path), "an entry without its file is ready\n");
    ok(WriteTestFile(Path), "cannot write the file again\n");
    ok(PkgqCacheReady(Path), "the rewritten file is not ready\n");

    PkgqCacheDiscard(Path);
    ok(EntryOf(Path, Entry, ARRAYSIZE(Entry)) && !Exists(Entry), "discard left %S\n", Entry);
    ok(!PkgqCacheReady(Path), "a discarded entry is ready\n");
}

static VOID
TestDiscardStaysInTheCache(VOID)
{
    WCHAR Folder[MAX_PATH], File[MAX_PATH];

    GetTempPathW(ARRAYSIZE(Folder), Folder);
    StringCchCatW(Folder, ARRAYSIZE(Folder), L"pkgqcache-outside");
    CreateDirectoryW(Folder, NULL);
    StringCchPrintfW(File, ARRAYSIZE(File), L"%s\\setup.msi", Folder);
    ok(WriteTestFile(File), "cannot write %S\n", File);
    PkgqCacheDiscard(File);
    ok(Exists(File), "discard removed a file outside the cache\n");
    DeleteFileW(File);
    RemoveDirectoryW(Folder);
}

static VOID
TestDiscardFolder(VOID)
{
    WCHAR Path[MAX_PATH], Folder[MAX_PATH], Nested[MAX_PATH], Outside[MAX_PATH];
    PWSTR Last;

    ok(PkgqCachePath(TestUrl[0], L"setup.exe", Path, ARRAYSIZE(Path)) == ERROR_SUCCESS, "path failed\n");
    ok(WriteTestFile(Path), "cannot write %S\n", Path);
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s.d", Path);
    StringCchPrintfW(Nested, ARRAYSIZE(Nested), L"%s\\sub", Folder);
    ok(CreateDirectoryW(Folder, NULL) && CreateDirectoryW(Nested, NULL), "cannot create %S\n", Nested);
    StringCchCatW(Nested, ARRAYSIZE(Nested), L"\\inner.msi");
    ok(WriteTestFile(Nested), "cannot write %S\n", Nested);
    ok(SetFileAttributesW(Nested, FILE_ATTRIBUTE_READONLY), "cannot protect %S\n", Nested);

    PkgqCacheDiscardFolder(Folder);
    ok(!Exists(Folder), "the extracted folder %S is left\n", Folder);
    ok(Exists(Path), "the package was removed with its extracted folder\n");

    Last = wcsrchr(Path, L'\\');
    *Last = UNICODE_NULL;
    PkgqCacheDiscardFolder(Path);
    ok(Exists(Path), "an entry was removed as an extracted folder\n");
    *Last = L'\\';
    PkgqCacheDiscard(Path);

    GetTempPathW(ARRAYSIZE(Outside), Outside);
    StringCchCatW(Outside, ARRAYSIZE(Outside), L"pkgqcache-outside");
    ok(CreateDirectoryW(Outside, NULL), "cannot create %S\n", Outside);
    PkgqCacheDiscardFolder(Outside);
    ok(Exists(Outside), "a folder outside the cache was removed\n");
    RemoveDirectoryW(Outside);
}

static VOID
TestRootAccess(VOID)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    PSID System = NULL, Admins = NULL;
    SID_IDENTIFIER_AUTHORITY Nt = { SECURITY_NT_AUTHORITY };
    PACL Dacl = NULL;
    DWORD Revision, Index;
    BOOL SawSystem = FALSE, SawAdmins = FALSE;

    ok(PkgqCachePath(TestUrl[0], L"setup.msi", Path, ARRAYSIZE(Path)) == ERROR_SUCCESS, "path failed\n");
    GetSystemWindowsDirectoryW(Root, ARRAYSIZE(Root));
    StringCchCatW(Root, ARRAYSIZE(Root), L"\\Temp\\" PKGQ_CACHE_FOLDER);
    ok(GetNamedSecurityInfoW(Root, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &Dacl, NULL, &Descriptor) ==
       ERROR_SUCCESS, "cannot read the access list of %S\n", Root);
    if (!Descriptor)
        return;
    ok(GetSecurityDescriptorControl(Descriptor, &Control, &Revision), "no descriptor control\n");
    ok(Control & SE_DACL_PROTECTED, "the cache inherits its access list, control 0x%x\n", Control);
    AllocateAndInitializeSid(&Nt, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &System);
    AllocateAndInitializeSid(&Nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &Admins);
    ok(Dacl && Dacl->AceCount == 2, "the cache has %u access entries\n", Dacl ? Dacl->AceCount : 0);
    for (Index = 0; Dacl && Index < Dacl->AceCount; Index++)
    {
        ACCESS_ALLOWED_ACE *Ace;

        if (!GetAce(Dacl, Index, (PVOID *)&Ace))
            continue;
        ok(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE, "entry %lu has type %u\n", Index, Ace->Header.AceType);
        ok(Ace->Mask == FILE_ALL_ACCESS, "entry %lu grants 0x%lx\n", Index, Ace->Mask);
        SawSystem |= EqualSid((PSID)&Ace->SidStart, System);
        SawAdmins |= EqualSid((PSID)&Ace->SidStart, Admins);
    }
    ok(SawSystem && SawAdmins, "system %d administrators %d\n", SawSystem, SawAdmins);
    FreeSid(System);
    FreeSid(Admins);
    LocalFree(Descriptor);
}

static BOOL
AgeFolder(PCWSTR Folder, ULONG Days)
{
    HANDLE Handle = CreateFileW(Folder, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ULARGE_INTEGER Time;
    FILETIME Old;
    BOOL Result;

    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    GetSystemTimeAsFileTime(&Old);
    Time.LowPart = Old.dwLowDateTime;
    Time.HighPart = Old.dwHighDateTime;
    Time.QuadPart -= (ULONGLONG)Days * 24 * 60 * 60 * 10000000ULL;
    Old.dwLowDateTime = Time.LowPart;
    Old.dwHighDateTime = Time.HighPart;
    Result = SetFileTime(Handle, NULL, NULL, &Old);
    CloseHandle(Handle);
    return Result;
}

static VOID
TestCleanupKeepsRecentEntries(VOID)
{
    WCHAR OldPath[MAX_PATH], NewPath[MAX_PATH], OldEntry[MAX_PATH], NewEntry[MAX_PATH];

    ok(PkgqCachePath(TestUrl[0], L"old.cab", OldPath, ARRAYSIZE(OldPath)) == ERROR_SUCCESS, "old path failed\n");
    ok(PkgqCachePath(TestUrl[1], L"new.cab", NewPath, ARRAYSIZE(NewPath)) == ERROR_SUCCESS, "new path failed\n");
    ok(WriteTestFile(OldPath) && WriteTestFile(NewPath), "cannot write the files\n");
    ok(PkgqCacheCommit(OldPath) == ERROR_SUCCESS && PkgqCacheCommit(NewPath) == ERROR_SUCCESS, "commit failed\n");
    ok(EntryOf(OldPath, OldEntry, ARRAYSIZE(OldEntry)) && EntryOf(NewPath, NewEntry, ARRAYSIZE(NewEntry)),
       "no entries\n");
    ok(AgeFolder(OldEntry, PKGQ_CACHE_KEEP_DAYS + 1), "cannot age %S: %lu\n", OldEntry, GetLastError());
    ok(AgeFolder(NewEntry, PKGQ_CACHE_KEEP_DAYS - 1), "cannot age %S: %lu\n", NewEntry, GetLastError());

    PkgqCacheCleanup(PKGQ_CACHE_KEEP_DAYS);
    ok(!Exists(OldEntry), "an entry older than %u days was kept\n", PKGQ_CACHE_KEEP_DAYS);
    ok(PkgqCacheReady(NewPath), "a recent entry was removed\n");
    PkgqCacheDiscard(NewPath);
}

static VOID
TestCleanupDropsLeftDownloads(VOID)
{
    WCHAR LeftPath[MAX_PATH], FreshPath[MAX_PATH], LeftEntry[MAX_PATH], FreshEntry[MAX_PATH];

    ok(PkgqCachePath(TestUrl[0], L"left.msi", LeftPath, ARRAYSIZE(LeftPath)) == ERROR_SUCCESS, "left path failed\n");
    ok(PkgqCachePath(TestUrl[1], L"fresh.msi", FreshPath, ARRAYSIZE(FreshPath)) == ERROR_SUCCESS,
       "fresh path failed\n");
    ok(WriteTestFile(LeftPath) && WriteTestFile(FreshPath), "cannot write the files\n");
    ok(EntryOf(LeftPath, LeftEntry, ARRAYSIZE(LeftEntry)) && EntryOf(FreshPath, FreshEntry, ARRAYSIZE(FreshEntry)),
       "no entries\n");
    ok(AgeFolder(LeftEntry, 2), "cannot age %S: %lu\n", LeftEntry, GetLastError());

    PkgqCacheCleanup(PKGQ_CACHE_KEEP_DAYS);
    ok(!Exists(LeftEntry), "a download left without its commit for two days was kept\n");
    ok(Exists(FreshPath), "a download still in progress was removed\n");
    PkgqCacheDiscard(FreshPath);
}

static VOID
TestDiscardKeepsLinkTargets(VOID)
{
    WCHAR Path[MAX_PATH], Folder[MAX_PATH], Link[MAX_PATH], Target[MAX_PATH], Kept[MAX_PATH], Entry[MAX_PATH];

    GetTempPathW(ARRAYSIZE(Target), Target);
    StringCchCatW(Target, ARRAYSIZE(Target), L"pkgqcache-target");
    RemoveTree(Target);
    ok(CreateDirectoryW(Target, NULL), "cannot create %S: %lu\n", Target, GetLastError());
    StringCchPrintfW(Kept, ARRAYSIZE(Kept), L"%s\\keep.msi", Target);
    ok(WriteTestFile(Kept), "cannot write %S\n", Kept);

    ok(PkgqCachePath(TestUrl[0], L"setup.exe", Path, ARRAYSIZE(Path)) == ERROR_SUCCESS, "path failed\n");
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s.d", Path);
    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%s\\link", Folder);
    ok(CreateDirectoryW(Folder, NULL), "cannot create %S: %lu\n", Folder, GetLastError());
    ok(CreateJunction(Link, Target), "cannot link %S: %lu\n", Link, GetLastError());
    PkgqCacheDiscardFolder(Folder);
    ok(!Exists(Folder), "discard folder left %S\n", Folder);
    ok(Exists(Kept), "discard folder removed a file through a junction\n");

    ok(WriteTestFile(Kept), "cannot write %S\n", Kept);
    ok(CreateJunction(Folder, Target), "cannot link %S: %lu\n", Folder, GetLastError());
    PkgqCacheDiscardFolder(Folder);
    ok(!Exists(Folder), "discard folder left the junction %S\n", Folder);
    ok(Exists(Kept), "discard folder removed a file through the junction it was given\n");

    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%s.link", Path);
    ok(WriteTestFile(Kept), "cannot write %S\n", Kept);
    ok(CreateJunction(Link, Target), "cannot link %S: %lu\n", Link, GetLastError());
    PkgqCacheDiscard(Path);
    ok(EntryOf(Path, Entry, ARRAYSIZE(Entry)) && !Exists(Entry), "discard left %S\n", Entry);
    ok(Exists(Kept), "discard removed a file through a junction\n");

    RemoveTree(Entry);
    RemoveTree(Target);
}

static VOID
TestUntrustedRoot(VOID)
{
    WCHAR Root[MAX_PATH], Aside[MAX_PATH], Path[MAX_PATH], Planted[MAX_PATH], Target[MAX_PATH], Old[MAX_PATH];
    WCHAR OldFile[MAX_PATH];
    HANDLE UserToken;
    BOOL Moved = FALSE;
    DWORD Error;

    GetSystemWindowsDirectoryW(Root, ARRAYSIZE(Root));
    StringCchCatW(Root, ARRAYSIZE(Root), L"\\Temp\\" PKGQ_CACHE_FOLDER);
    StringCchPrintfW(Aside, ARRAYSIZE(Aside), L"%s.pkgqtest", Root);
    StringCchPrintfW(Planted, ARRAYSIZE(Planted), L"%s\\planted", Root);
    GetTempPathW(ARRAYSIZE(Target), Target);
    StringCchCatW(Target, ARRAYSIZE(Target), L"pkgqcache-target");
    StringCchPrintfW(Old, ARRAYSIZE(Old), L"%s\\" PLANTED_KEY, Target);
    StringCchPrintfW(OldFile, ARRAYSIZE(OldFile), L"%s\\setup.msi", Old);
    if (!IsAdministratorUser())
    {
        skip("The cache root is written by administrators; run the test as an administrator, not as SYSTEM\n");
        return;
    }
    UserToken = StandardUserToken();
    ok(UserToken != NULL, "no standard user token: %lu\n", GetLastError());
    if (Exists(Root))
    {
        Moved = MoveFileExW(Root, Aside, 0);
        ok(Moved, "cannot move %S aside: %lu\n", Root, GetLastError());
        if (!Moved)
            goto Done;
    }

    ok(CreateForeignDirectory(Root), "foreign: cannot create %S: %lu\n", Root, GetLastError());
    Error = PkgqCachePath(TestUrl[0], L"setup.msi", Path, ARRAYSIZE(Path));
    ok(Error == ERROR_SUCCESS, "foreign: path returned %lu\n", Error);
    CheckTrustedRoot(Root, UserToken, "foreign");
    RemoveTree(Root);

    ok(CreateForeignDirectory(Root), "planted: cannot create %S: %lu\n", Root, GetLastError());
    ok(WriteTestFile(Planted), "planted: cannot write %S\n", Planted);
    Path[0] = L'?';
    Error = PkgqCachePath(TestUrl[0], L"setup.msi", Path, ARRAYSIZE(Path));
    ok(Error == ERROR_DIR_NOT_EMPTY, "planted: path returned %lu\n", Error);
    ok(Path[0] == UNICODE_NULL, "planted: a path into the foreign folder was returned: %S\n", Path);
    ok(Exists(Planted), "planted: the foreign file was removed\n");
    RemoveTree(Root);

    RemoveTree(Target);
    ok(CreateDirectoryW(Target, NULL) && CreateDirectoryW(Old, NULL), "junction: cannot create %S\n", Old);
    ok(WriteTestFile(OldFile), "junction: cannot write %S\n", OldFile);
    ok(AgeFolder(Old, 2), "junction: cannot age %S: %lu\n", Old, GetLastError());
    ok(CreateJunction(Root, Target), "junction: cannot link %S: %lu\n", Root, GetLastError());
    PkgqCacheCleanup(PKGQ_CACHE_KEEP_DAYS);
    ok(Exists(OldFile), "junction: cleanup removed a file through the junction\n");
    CreateDirectoryW(Old, NULL);
    ok(WriteTestFile(OldFile), "junction: cannot write %S\n", OldFile);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\" PLANTED_KEY L"\\setup.msi", Root);
    PkgqCacheDiscard(Path);
    ok(Exists(OldFile), "junction: discard removed a file through the junction\n");
    Error = PkgqCachePath(TestUrl[0], L"setup.msi", Path, ARRAYSIZE(Path));
    ok(Error == ERROR_SUCCESS, "junction: path returned %lu\n", Error);
    CheckTrustedRoot(Root, UserToken, "junction");
    ok(Exists(OldFile), "junction: the target content was removed\n");
    ok(!DaclProtected(Target), "junction: the access list of the target was replaced\n");
    RemoveTree(Root);
    RemoveTree(Target);

Done:
    if (Moved)
        ok(MoveFileExW(Aside, Root, 0), "cannot restore %S: %lu\n", Root, GetLastError());
    if (UserToken)
        CloseHandle(UserToken);
}

START_TEST(PkgqCache)
{
    StringCchPrintfW(TestUrl[0], ARRAYSIZE(TestUrl[0]), L"https://example.invalid/pkgq/%lu/%lu/a", GetCurrentProcessId(),
                     GetTickCount());
    StringCchPrintfW(TestUrl[1], ARRAYSIZE(TestUrl[1]), L"https://example.invalid/pkgq/%lu/%lu/b", GetCurrentProcessId(),
                     GetTickCount());
    TestOneEntryPerUrl();
    TestRejectsFileNames();
    TestCommitReadyDiscard();
    TestDiscardStaysInTheCache();
    TestDiscardFolder();
    TestRootAccess();
    TestCleanupKeepsRecentEntries();
    TestCleanupDropsLeftDownloads();
    TestDiscardKeepsLinkTargets();
    TestUntrustedRoot();
}
