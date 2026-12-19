/*
 * PROJECT:     LiberNT Driver Installer - Unit-tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the driver download folder is written by SYSTEM and Administrators only
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>

#include "devices.hpp"

#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>

using namespace lntdrv;

extern "C" BOOL LntdrvTestCreateJunction(PCWSTR Directory, PCWSTR DosTarget);

static const WCHAR ForeignSecurity[] = L"O:%sD:P(A;OICI;FA;;;WD)";
static const WCHAR AdministratorsOwner[] = L"O:BA";

static bool Exists(const std::wstring &path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

static bool WriteTestFile(const std::wstring &path)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if (file == INVALID_HANDLE_VALUE)
        return false;
    CloseHandle(file);
    return true;
}

static void RemoveTree(const std::wstring &path)
{
    DWORD attributes = GetFileAttributesW(path.c_str());
    WIN32_FIND_DATAW data;
    HANDLE find;

    if (attributes == INVALID_FILE_ATTRIBUTES)
        return;
    if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
        (find = FindFirstFileW((path + L"\\*").c_str(), &data)) != INVALID_HANDLE_VALUE)
    {
        do
        {
            std::wstring name = data.cFileName, child = path + L"\\" + name;

            if (name == L"." || name == L"..")
                continue;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTree(child);
            else
                DeleteFileW(child.c_str());
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    RemoveDirectoryW(path.c_str());
}

static bool CreateOwnedDirectory(const std::wstring &path, PCWSTR owner)
{
    SECURITY_ATTRIBUTES attributes = { sizeof(attributes), NULL, FALSE };
    bool created;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(owner, SDDL_REVISION_1, &attributes.lpSecurityDescriptor,
                                                              NULL))
    {
        return false;
    }
    created = CreateDirectoryW(path.c_str(), &attributes) != FALSE;
    LocalFree(attributes.lpSecurityDescriptor);
    return created;
}

static bool CreateForeignDirectory(const std::wstring &path)
{
    SECURITY_ATTRIBUTES attributes = { sizeof(attributes), NULL, FALSE };
    DECLSPEC_ALIGN(8) BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    WCHAR sddl[256];
    PWSTR sid = NULL;
    HANDLE token;
    DWORD length;
    bool created = false;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &length) &&
        ConvertSidToStringSidW(((PTOKEN_USER)buffer)->User.Sid, &sid) &&
        SUCCEEDED(StringCchPrintfW(sddl, ARRAYSIZE(sddl), ForeignSecurity, sid)) &&
        ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &attributes.lpSecurityDescriptor,
                                                             NULL))
    {
        created = CreateDirectoryW(path.c_str(), &attributes) != FALSE;
        LocalFree(attributes.lpSecurityDescriptor);
    }
    LocalFree(sid);
    CloseHandle(token);
    return created;
}

static HANDLE StandardUserToken()
{
    SID_IDENTIFIER_AUTHORITY nt = { SECURITY_NT_AUTHORITY };
    SID_AND_ATTRIBUTES deny;
    HANDLE process, restricted = NULL, impersonation = NULL;
    PSID admins;

    if (!AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                  &admins))
    {
        return NULL;
    }
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &process))
    {
        deny.Sid = admins;
        deny.Attributes = 0;
        if (CreateRestrictedToken(process, DISABLE_MAX_PRIVILEGE, 1, &deny, 0, NULL, 0, NULL, &restricted))
        {
            DuplicateTokenEx(restricted, TOKEN_IMPERSONATE | TOKEN_QUERY, NULL, SecurityImpersonation,
                             TokenImpersonation, &impersonation);
            CloseHandle(restricted);
        }
        CloseHandle(process);
    }
    FreeSid(admins);
    return impersonation;
}

static bool IsTrustedSid(PSID sid)
{
    return IsWellKnownSid(sid, WinLocalSystemSid) || IsWellKnownSid(sid, WinBuiltinAdministratorsSid);
}

static bool IsAdministratorUser()
{
    DECLSPEC_ALIGN(8) BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE], sid[SECURITY_MAX_SID_SIZE];
    DWORD length, size = sizeof(sid);
    BOOL member = FALSE;
    HANDLE token;
    bool system;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    system = !GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &length) ||
             IsWellKnownSid(((PTOKEN_USER)buffer)->User.Sid, WinLocalSystemSid);
    CloseHandle(token);
    return !system && CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, sid, &size) &&
           CheckTokenMembership(NULL, sid, &member) && member;
}

static bool DaclProtected(const std::wstring &path)
{
    PSECURITY_DESCRIPTOR descriptor = NULL;
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision;
    PACL dacl;

    if (GetNamedSecurityInfoW(const_cast<PWSTR>(path.c_str()), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL,
                              &dacl, NULL, &descriptor) != ERROR_SUCCESS)
    {
        return false;
    }
    GetSecurityDescriptorControl(descriptor, &control, &revision);
    LocalFree(descriptor);
    return (control & SE_DACL_PROTECTED) != 0;
}

static void CheckTrusted(const std::wstring &path, HANDLE userToken, const char *what)
{
    PSECURITY_DESCRIPTOR descriptor = NULL;
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    ACL_SIZE_INFORMATION size = { 0 };
    PACCESS_ALLOWED_ACE ace;
    DWORD attributes, revision, error;
    PSID owner = NULL;
    PACL dacl = NULL;
    HANDLE handle;
    BOOL created;

    attributes = GetFileAttributesW(path.c_str());
    ok(attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attributes & FILE_ATTRIBUTE_REPARSE_POINT),
       "%s: %ls has attributes 0x%lx\n", what, path.c_str(), attributes);
    error = GetNamedSecurityInfoW(const_cast<PWSTR>(path.c_str()), SE_FILE_OBJECT,
                                  OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, NULL, &dacl, NULL,
                                  &descriptor);
    ok(error == ERROR_SUCCESS, "%s: security of %ls not read: %lu\n", what, path.c_str(), error);
    if (error == ERROR_SUCCESS)
    {
        ok(owner && IsTrustedSid(owner), "%s: %ls is owned by neither SYSTEM nor Administrators\n", what,
           path.c_str());
        ok(GetSecurityDescriptorControl(descriptor, &control, &revision) && (control & SE_DACL_PROTECTED),
           "%s: DACL of %ls not protected, control 0x%x\n", what, path.c_str(), control);
        ok(dacl && GetAclInformation(dacl, &size, sizeof(size), AclSizeInformation) && size.AceCount == 2,
           "%s: %ls has %lu access entries\n", what, path.c_str(), size.AceCount);
        for (DWORD index = 0; dacl && index < size.AceCount; index++)
        {
            if (!GetAce(dacl, index, (PVOID *)&ace))
                continue;
            ok(ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && IsTrustedSid(&ace->SidStart),
               "%s: entry %lu of %ls grants type %u to another SID\n", what, index, path.c_str(),
               ace->Header.AceType);
        }
        LocalFree(descriptor);
    }

    if (!userToken)
        return;
    ok(SetThreadToken(NULL, userToken), "%s: SetThreadToken failed: %lu\n", what, GetLastError());
    handle = CreateFileW(path.c_str(), WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    error = GetLastError();
    if (handle != INVALID_HANDLE_VALUE)
        CloseHandle(handle);
    created = CreateDirectoryW((path + L"\\probe").c_str(), NULL);
    SetThreadToken(NULL, NULL);
    ok(handle == INVALID_HANDLE_VALUE && error == ERROR_ACCESS_DENIED,
       "%s: a standard user may change the access list of %ls: %lu\n", what, path.c_str(), error);
    ok(!created, "%s: a standard user created a folder in %ls\n", what, path.c_str());
    if (created)
        RemoveDirectoryW((path + L"\\probe").c_str());
}

START_TEST(DownloadFolder)
{
    std::wstring root = DownloadsRoot(), parent, aside, target, kept, planted, package;
    HANDLE userToken;
    WCHAR temp[MAX_PATH];
    bool moved = false;
    DWORD error;

    if (!IsAdministratorUser())
    {
        skip("The download folder is written by administrators; run the test as an administrator, not as SYSTEM\n");
        return;
    }
    ok(!root.empty() && root.rfind(L'\\') != std::wstring::npos, "no download folder: '%ls'\n", root.c_str());
    if (root.empty() || root.rfind(L'\\') == std::wstring::npos || !GetTempPathW(ARRAYSIZE(temp), temp))
        return;
    parent = root.substr(0, root.rfind(L'\\'));
    aside = parent + L".lntdrvtest";
    target = std::wstring(temp) + L"lntdrv-target";
    kept = target + L"\\keep.inf";
    planted = root + L"\\planted";
    package = root + L"\\package";
    userToken = StandardUserToken();
    ok(userToken != NULL, "no standard user token: %lu\n", GetLastError());
    if (Exists(parent))
    {
        moved = MoveFileExW(parent.c_str(), aside.c_str(), 0) != FALSE;
        ok(moved, "cannot move %ls aside: %lu\n", parent.c_str(), GetLastError());
        if (!moved)
            goto Done;
    }
    RemoveTree(target);
    ok(CreateDirectoryW(target.c_str(), NULL), "cannot create %ls: %lu\n", target.c_str(), GetLastError());

    error = PrepareDownloads();
    ok(error == ERROR_SUCCESS, "new: prepare returned %lu\n", error);
    CheckTrusted(parent, userToken, "new");
    CheckTrusted(root, userToken, "new");
    RemoveTree(parent);

    ok(CreateOwnedDirectory(parent, AdministratorsOwner), "inherited: cannot create %ls: %lu\n", parent.c_str(),
       GetLastError());
    ok(WriteTestFile(parent + L"\\other"), "inherited: cannot write in %ls\n", parent.c_str());
    error = PrepareDownloads();
    ok(error == ERROR_SUCCESS, "inherited: prepare returned %lu\n", error);
    CheckTrusted(parent, userToken, "inherited");
    CheckTrusted(root, userToken, "inherited");
    ok(Exists(parent + L"\\other"), "inherited: the content of %ls was removed\n", parent.c_str());
    RemoveTree(parent);

    ok(CreateForeignDirectory(parent), "foreign: cannot create %ls: %lu\n", parent.c_str(), GetLastError());
    error = PrepareDownloads();
    ok(error == ERROR_SUCCESS, "foreign: prepare returned %lu\n", error);
    CheckTrusted(parent, userToken, "foreign");
    CheckTrusted(root, userToken, "foreign");

    RemoveTree(root);
    ok(CreateForeignDirectory(root), "planted: cannot create %ls: %lu\n", root.c_str(), GetLastError());
    ok(WriteTestFile(planted), "planted: cannot write %ls\n", planted.c_str());
    error = PrepareDownloads();
    ok(error == ERROR_DIR_NOT_EMPTY, "planted: prepare returned %lu\n", error);
    ok(Exists(planted), "planted: the foreign file was removed\n");
    RemoveTree(root);

    ok(WriteTestFile(kept), "junction: cannot write %ls\n", kept.c_str());
    ok(LntdrvTestCreateJunction(root.c_str(), target.c_str()), "junction: cannot link %ls: %lu\n", root.c_str(),
       GetLastError());
    error = PrepareDownloads();
    ok(error == ERROR_SUCCESS, "junction: prepare returned %lu\n", error);
    CheckTrusted(root, userToken, "junction");
    ok(Exists(kept), "junction: the target content was removed\n");
    ok(!DaclProtected(target), "junction: the access list of the target was replaced\n");
    RemoveTree(root);

    ok(PrepareDownloads() == ERROR_SUCCESS, "tree: prepare failed\n");
    ok(CreateDirectoryW(package.c_str(), NULL), "tree: cannot create %ls: %lu\n", package.c_str(), GetLastError());
    ok(LntdrvTestCreateJunction((package + L"\\link").c_str(), target.c_str()), "tree: cannot link: %lu\n",
       GetLastError());
    DeleteTree(package);
    ok(!Exists(package), "tree: %ls is left\n", package.c_str());
    ok(Exists(kept), "tree: a file was removed through a junction\n");

    ok(WriteTestFile(kept), "link: cannot write %ls\n", kept.c_str());
    ok(LntdrvTestCreateJunction(package.c_str(), target.c_str()), "link: cannot link: %lu\n", GetLastError());
    DeleteTree(package);
    ok(!Exists(package), "link: the junction %ls is left\n", package.c_str());
    ok(Exists(kept), "link: a file was removed through the junction it was given\n");

    RemoveTree(parent);
    RemoveTree(target);

Done:
    if (moved)
        ok(MoveFileExW(aside.c_str(), parent.c_str(), 0), "cannot restore %ls: %lu\n", parent.c_str(), GetLastError());
    if (userToken)
        CloseHandle(userToken);
}
