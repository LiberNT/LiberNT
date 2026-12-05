/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the security of files on a file system without security support
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(FatFileSecurity)
{
    static SID_IDENTIFIER_AUTHORITY WorldAuthority = { SECURITY_WORLD_SID_AUTHORITY };
    const SECURITY_INFORMATION Information = OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    WCHAR Root[MAX_PATH], FileSystem[32], Path[MAX_PATH];
    BYTE Buffer[256];
    PSECURITY_DESCRIPTOR Descriptor = (PSECURITY_DESCRIPTOR)Buffer;
    SECURITY_DESCRIPTOR NewDescriptor;
    BYTE AclBuffer[64];
    PACL NewAcl = (PACL)AclBuffer;
    PSID World = NULL, Owner, Group;
    PACL Dacl;
    BOOL Present, Defaulted;
    SECURITY_DESCRIPTOR_CONTROL Control;
    DWORD Revision, Needed;
    HANDLE File;

    GetModuleFileNameW(NULL, Root, ARRAYSIZE(Root));
    Root[3] = UNICODE_NULL;
    if (!GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) ||
        (wcscmp(FileSystem, L"FAT") && wcscmp(FileSystem, L"FAT32")))
    {
        skip("%ls is not a FAT volume\n", Root);
        return;
    }

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%sfatsec.tmp", Root);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(File);
    AllocateAndInitializeSid(&WorldAuthority, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &World);

    Needed = 0;
    SetLastError(0xdeadbeef);
    ok(!GetFileSecurityW(Path, Information, NULL, 0, &Needed), "GetFileSecurityW with no buffer succeeded\n");
    ok_err(ERROR_INSUFFICIENT_BUFFER);
    ok_int(Needed, 44);

    Needed = 0;
    ok(GetFileSecurityW(Path, Information, Descriptor, sizeof(Buffer), &Needed), "GetFileSecurityW failed: %lu\n", GetLastError());
    ok(GetSecurityDescriptorControl(Descriptor, &Control, &Revision), "GetSecurityDescriptorControl failed\n");
    ok_hex(Control, SE_SELF_RELATIVE | SE_DACL_PRESENT);
    Owner = Group = NULL;
    ok(GetSecurityDescriptorOwner(Descriptor, &Owner, &Defaulted), "GetSecurityDescriptorOwner failed\n");
    ok(Owner && EqualSid(Owner, World), "The owner is not Everyone\n");
    ok(GetSecurityDescriptorGroup(Descriptor, &Group, &Defaulted), "GetSecurityDescriptorGroup failed\n");
    ok(Group && EqualSid(Group, World), "The group is not Everyone\n");
    Present = FALSE;
    Dacl = (PACL)1;
    ok(GetSecurityDescriptorDacl(Descriptor, &Present, &Dacl, &Defaulted), "GetSecurityDescriptorDacl failed\n");
    ok(Present, "The DACL is not present\n");
    ok(Dacl == NULL, "The DACL is not NULL\n");

    InitializeSecurityDescriptor(&NewDescriptor, SECURITY_DESCRIPTOR_REVISION);
    InitializeAcl(NewAcl, sizeof(AclBuffer), ACL_REVISION);
    AddAccessAllowedAce(NewAcl, ACL_REVISION, FILE_GENERIC_READ, World);
    SetSecurityDescriptorDacl(&NewDescriptor, TRUE, NewAcl, FALSE);
    ok(SetFileSecurityW(Path, DACL_SECURITY_INFORMATION, &NewDescriptor), "SetFileSecurityW failed: %lu\n", GetLastError());

    Dacl = (PACL)1;
    ok(GetFileSecurityW(Path, DACL_SECURITY_INFORMATION, Descriptor, sizeof(Buffer), &Needed), "GetFileSecurityW failed: %lu\n", GetLastError());
    ok(GetSecurityDescriptorDacl(Descriptor, &Present, &Dacl, &Defaulted) && Present && Dacl == NULL, "The new DACL was stored\n");

    FreeSid(World);
    DeleteFileW(Path);
}
