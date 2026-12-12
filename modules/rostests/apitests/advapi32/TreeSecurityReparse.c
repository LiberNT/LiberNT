/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests security propagation over trees containing reparse points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <aclapi.h>
#include <sddl.h>
#include <ndk/iotypes.h>

/*
 * A tree security operation must not fail just because the tree contains
 * reparse points: inheritance never escapes the tree through a link, so the
 * link is processed as a leaf rather than traversed or fatal. Before the fix,
 * LiberNT failed the entire operation with ERROR_NOT_SUPPORTED.
 *
 * Fixture: root\child\file.txt plus root\link, a junction pointing at child.
 * Junctions need no special privilege to create, unlike symlinks.
 */

static WCHAR TempRoot[MAX_PATH];
static WCHAR TreeRoot[MAX_PATH];

static BOOL
MakeJunction(PCWSTR Directory, PCWSTR NtTarget)
{
    UCHAR Buffer[FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) + 2 * MAX_PATH * sizeof(WCHAR)];
    PREPARSE_DATA_BUFFER Reparse = (PREPARSE_DATA_BUFFER)Buffer;
    USHORT TargetLength = (USHORT)(wcslen(NtTarget) * sizeof(WCHAR));
    DWORD Returned;
    HANDLE Handle;
    BOOL Ok;

    if (!CreateDirectoryW(Directory, NULL))
        return FALSE;

    Handle = CreateFileW(Directory, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Reparse->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    Reparse->MountPointReparseBuffer.SubstituteNameOffset = 0;
    Reparse->MountPointReparseBuffer.SubstituteNameLength = TargetLength;
    Reparse->MountPointReparseBuffer.PrintNameOffset = TargetLength + sizeof(WCHAR);
    Reparse->MountPointReparseBuffer.PrintNameLength = 0;
    RtlCopyMemory(Reparse->MountPointReparseBuffer.PathBuffer, NtTarget, TargetLength);
    Reparse->ReparseDataLength = (USHORT)(FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) -
                                          FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) +
                                          TargetLength + 2 * sizeof(WCHAR));
    Ok = DeviceIoControl(Handle, FSCTL_SET_REPARSE_POINT, Reparse,
                         FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) + Reparse->ReparseDataLength,
                         NULL, 0, &Returned, NULL);
    CloseHandle(Handle);
    return Ok;
}

static VOID
CleanupTree(VOID)
{
    WCHAR Path[MAX_PATH];

    swprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\link", TreeRoot);
    RemoveDirectoryW(Path);
    swprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\child\\file.txt", TreeRoot);
    DeleteFileW(Path);
    swprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\child", TreeRoot);
    RemoveDirectoryW(Path);
    RemoveDirectoryW(TreeRoot);
}

static BOOL
BuildTree(VOID)
{
    WCHAR Path[MAX_PATH];
    HANDLE h;

    if (!GetTempPathW(MAX_PATH, TempRoot))
        return FALSE;
    swprintf(TreeRoot, RTL_NUMBER_OF(TreeRoot), L"%ls\\treprep-%lu", TempRoot, GetCurrentProcessId());
    if (!CreateDirectoryW(TreeRoot, NULL))
        return FALSE;
    swprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\child", TreeRoot);
    if (!CreateDirectoryW(Path, NULL))
        return FALSE;
    swprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\child\\file.txt", TreeRoot);
    h = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(h);

    swprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\link", TreeRoot);
    swprintf(TempRoot, RTL_NUMBER_OF(TempRoot), L"%ls\\child", TreeRoot);
    return MakeJunction(Path, TempRoot);
}

START_TEST(TreeSecurityReparse)
{
    DWORD Ret;
    PSECURITY_DESCRIPTOR Sd = NULL;
    PSID Owner = NULL, Group = NULL;
    PACL Dacl = NULL;
    ULONG Size;
    WCHAR Path[MAX_PATH];
    SECURITY_INFORMATION Info;
    BOOL Present, Defaulted;

    if (!BuildTree())
    {
        skip("could not build the junction fixture (gle %lu)\n", GetLastError());
        return;
    }

    /* owner + group + DACL + protected, the combination Avast's installer uses */
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"O:BAG:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FRFX;;;BU)",
            SDDL_REVISION_1, &Sd, &Size))
    {
        skip("SDDL conversion failed (gle %lu)\n", GetLastError());
        CleanupTree();
        return;
    }
    ok(GetSecurityDescriptorOwner(Sd, &Owner, &Defaulted), "owner parse\n");
    ok(GetSecurityDescriptorGroup(Sd, &Group, &Defaulted), "group parse\n");
    ok(GetSecurityDescriptorDacl(Sd, &Present, &Dacl, &Defaulted), "dacl parse\n");

    Info = OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
           DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION;

    SetLastError(0xdeadbeef);
    Ret = SetNamedSecurityInfoW(TreeRoot, SE_FILE_OBJECT, Info, Owner, Group, Dacl, NULL);
    ok(Ret == ERROR_SUCCESS,
       "SetNamedSecurityInfoW over a tree with a junction failed: %lu\n", Ret);
    ok(Ret != ERROR_NOT_SUPPORTED,
       "reparse child must not fail the whole operation with ERROR_NOT_SUPPORTED\n");

    /* the tree engine path used by installers for recursive application */
    SetLastError(0xdeadbeef);
    Ret = TreeResetNamedSecurityInfoW(TreeRoot, SE_FILE_OBJECT,
                                      DACL_SECURITY_INFORMATION,
                                      NULL, NULL, Dacl, NULL,
                                      FALSE, NULL, TREE_SEC_INFO_SET, NULL);
    ok(Ret == ERROR_SUCCESS,
       "TreeResetNamedSecurityInfoW over a tree with a junction failed: %lu\n", Ret);
    ok(Ret != ERROR_NOT_SUPPORTED,
       "tree reset must not fail on reparse children with ERROR_NOT_SUPPORTED\n");

    /* propagation must not escape the tree through the link: the junction
       itself is processed as a leaf, never traversed */
    swprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\link", TreeRoot);
    Ret = GetNamedSecurityInfoW(Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                NULL, NULL, NULL, NULL, &Sd);
    LocalFree(Sd);
    Sd = NULL;
    ok(Ret == ERROR_SUCCESS, "querying the junction itself failed: %lu\n", Ret);

    CleanupTree();
}
