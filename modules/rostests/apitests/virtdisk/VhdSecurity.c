/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an attached disk gets the rights and the label of its descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <sddl.h>
#include "isotest.h"

static DWORD (WINAPI *pCreateVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, PSECURITY_DESCRIPTOR,
                                          CREATE_VIRTUAL_DISK_FLAG, ULONG, PCREATE_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED, PHANDLE);
static VIRTUAL_STORAGE_TYPE VhdType = { VIRTUAL_STORAGE_TYPE_DEVICE_VHD };
static UCHAR Image[ISO_SECTORS * ISO_SECTOR];

/* What everyone gets by the descriptor, and the policy and level of its label */
static const struct { PCWSTR Text; ACCESS_MASK Everyone; ACCESS_MASK Policy; ULONG Level; } Descriptors[] =
{
    { L"D:(A;;GA;;;WD)", FILE_ALL_ACCESS },
    { L"D:(A;;GA;;;WD)S:(ML;;NW;;;HI)", FILE_ALL_ACCESS, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, SECURITY_MANDATORY_HIGH_RID },
    { L"D:(A;;GA;;;WD)S:(ML;;NWNR;;;LW)", FILE_ALL_ACCESS,
      SYSTEM_MANDATORY_LABEL_NO_WRITE_UP | SYSTEM_MANDATORY_LABEL_NO_READ_UP, SECURITY_MANDATORY_LOW_RID },
    { L"O:WDG:WDD:(A;;GR;;;WD)S:(ML;;NW;;;LW)(AU;SA;GA;;;WD)", FILE_GENERIC_READ,
      SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, SECURITY_MANDATORY_LOW_RID },
    { L"S:(ML;;NW;;;LW)", 0, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, SECURITY_MANDATORY_LOW_RID },
};

static BOOL QuerySecurity(PCWSTR Path, PSECURITY_DESCRIPTOR Sd, ULONG Size)
{
    HANDLE Object;
    DWORD Needed;
    BOOL Ret;

    Object = CreateFileW(Path, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Object != INVALID_HANDLE_VALUE, "%ls: open gave %lu\n", Path, GetLastError());
    if (Object == INVALID_HANDLE_VALUE) return FALSE;
    Ret = GetKernelObjectSecurity(Object, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION,
                                  Sd, Size, &Needed);
    ok(Ret, "%ls: query gave %lu\n", Path, GetLastError());
    CloseHandle(Object);
    return Ret;
}

static void CheckDescriptor(PCWSTR Path, ULONG Case)
{
    PSYSTEM_MANDATORY_LABEL_ACE Label;
    PACCESS_ALLOWED_ACE Allowed;
    BOOL Present, Defaulted;
    ULONG64 Sd[128];
    PACL Acl;
    PSID Sid;

    if (!QuerySecurity(Path, Sd, sizeof(Sd))) return;
    ok(GetSecurityDescriptorOwner(Sd, &Sid, &Defaulted) && Sid && !IsWellKnownSid(Sid, WinWorldSid), "%ls: owner\n",
       Descriptors[Case].Text);

    Acl = NULL;
    ok(GetSecurityDescriptorDacl(Sd, &Present, &Acl, &Defaulted), "%ls: no list\n", Descriptors[Case].Text);
    if (!Present) Acl = NULL;
    ok((Acl != NULL) == (Descriptors[Case].Everyone != 0), "%ls: list %p\n", Descriptors[Case].Text, Acl);
    if (Acl && Descriptors[Case].Everyone)
    {
        ok(Acl->AceCount == 1, "%ls: %u entries\n", Descriptors[Case].Text, Acl->AceCount);
        ok(GetAce(Acl, 0, (PVOID *)&Allowed) && Allowed->Mask == Descriptors[Case].Everyone &&
           IsWellKnownSid(&Allowed->SidStart, WinWorldSid), "%ls: entry of everyone\n", Descriptors[Case].Text);
    }

    Acl = NULL;
    ok(GetSecurityDescriptorSacl(Sd, &Present, &Acl, &Defaulted), "%ls: no label list\n", Descriptors[Case].Text);
    if (!Present) Acl = NULL;
    ok((Acl && Acl->AceCount) == (Descriptors[Case].Policy != 0), "%ls: label list %p of %u\n", Descriptors[Case].Text, Acl,
       Acl ? Acl->AceCount : 0);
    if (Acl && Acl->AceCount && Descriptors[Case].Policy)
    {
        ok(GetAce(Acl, 0, (PVOID *)&Label) && Label->Header.AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE &&
           Label->Mask == Descriptors[Case].Policy && *GetSidSubAuthority(&Label->SidStart, 0) == Descriptors[Case].Level,
           "%ls: label type %u, policy 0x%lx, level 0x%lx\n", Descriptors[Case].Text, Label->Header.AceType, Label->Mask,
           *GetSidSubAuthority(&Label->SidStart, 0));
    }
}

/* Without a descriptor the disk is as open as its file */
static void CheckLikeFile(PCWSTR Path, PCWSTR File)
{
    PACCESS_ALLOWED_ACE Ace[2];
    ULONG64 Sd[2][128];
    BOOL Present, Defaulted;
    PACL Acl[2];
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Acl[i] = NULL;
        if (!QuerySecurity(i ? File : Path, Sd[i], sizeof(Sd[i]))) return;
        ok(GetSecurityDescriptorDacl(Sd[i], &Present, &Acl[i], &Defaulted) && Present && Acl[i], "%ls: no list\n", i ? File : Path);
        if (!Acl[i]) return;
    }
    ok(Acl[0]->AceCount == Acl[1]->AceCount, "%ls: %u entries, not %u\n", Path, Acl[0]->AceCount, Acl[1]->AceCount);
    for (i = 0; i < min(Acl[0]->AceCount, Acl[1]->AceCount); i++)
    {
        ok(GetAce(Acl[0], i, (PVOID *)&Ace[0]) && GetAce(Acl[1], i, (PVOID *)&Ace[1]) && Ace[0]->Mask == Ace[1]->Mask &&
           EqualSid(&Ace[0]->SidStart, &Ace[1]->SidStart), "%ls: entry %lu\n", Path, i);
    }
}

static void TestAttach(PCWSTR File, BOOL IsDisc, ULONG Case)
{
    PSECURITY_DESCRIPTOR Sd = NULL;
    WCHAR Path[MAX_PATH], Root[MAX_PATH];
    HANDLE Disk, Volume;
    ULONG Size = sizeof(Path);
    DWORD Error;

    if (IsDisc)
        Error = OpenIso(File, VIRTUAL_DISK_ACCESS_ATTACH_RO | VIRTUAL_DISK_ACCESS_DETACH | VIRTUAL_DISK_ACCESS_GET_INFO, &Disk);
    else
        Error = pOpenVirtualDisk(&VhdType, File, VIRTUAL_DISK_ACCESS_ALL, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Disk);
    ok(Error == ERROR_SUCCESS, "%ls: open gave %lu\n", File, Error);
    if (Error) return;
    if (Case < RTL_NUMBER_OF(Descriptors))
    {
        ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(Descriptors[Case].Text, SDDL_REVISION_1, &Sd, NULL),
           "%ls: gave %lu\n", Descriptors[Case].Text, GetLastError());
    }

    Error = pAttachVirtualDisk(Disk, Sd, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY |
                               (IsDisc ? ATTACH_VIRTUAL_DISK_FLAG_NO_DRIVE_LETTER : ATTACH_VIRTUAL_DISK_FLAG_NON_PNP), 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%ls, case %lu: attach gave %lu\n", File, Case, Error);
    if (!Error)
    {
        Error = pGetVirtualDiskPhysicalPath(Disk, &Size, Path);
        ok(Error == ERROR_SUCCESS, "%ls: path gave %lu\n", File, Error);
        if (IsDisc)
        {
            /* A disc gets its descriptor when it is mounted at the latest, and one that has it already may refuse this open */
            WaitDevice(Path, TRUE);
            _snwprintf(Root, RTL_NUMBER_OF(Root), L"%ls\\", Path);
            Volume = CreateFileW(Root, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                                 FILE_FLAG_BACKUP_SEMANTICS, NULL);
            ok(Volume != INVALID_HANDLE_VALUE || (Sd && !(Descriptors[Case].Everyone & FILE_TRAVERSE)),
               "%ls, case %lu: open gave %lu\n", Root, Case, GetLastError());
            if (Volume != INVALID_HANDLE_VALUE) CloseHandle(Volume);
        }
        if (Sd)
            CheckDescriptor(Path, Case);
        else
            CheckLikeFile(Path, File);
        Error = pDetachVirtualDisk(Disk, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        ok(Error == ERROR_SUCCESS, "%ls: detach gave %lu\n", File, Error);
    }
    CloseHandle(Disk);
    LocalFree(Sd);
}

START_TEST(VhdSecurity)
{
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters = { CREATE_VIRTUAL_DISK_VERSION_1 };
    WCHAR Temp[MAX_PATH], Iso[MAX_PATH], Vhd[MAX_PATH];
    HANDLE Disk;
    DWORD Error;
    ULONG Case;

    if (!LoadVirtDisk())
    {
        skip("no virtual disks\n");
        return;
    }
    pCreateVirtualDisk = (PVOID)GetProcAddress(GetModuleHandleW(L"virtdisk.dll"), "CreateVirtualDisk");
    VhdType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    GetTempPathW(RTL_NUMBER_OF(Temp), Temp);
    _snwprintf(Iso, RTL_NUMBER_OF(Iso), L"%lsVhdSecurity.iso", Temp);
    _snwprintf(Vhd, RTL_NUMBER_OF(Vhd), L"%lsVhdSecurity.vhd", Temp);
    BuildIso(Image, ISO_SECTORS);
    ok(WriteImage(Iso, Image, sizeof(Image)), "%ls: gave %lu\n", Iso, GetLastError());
    DeleteFileW(Vhd);
    Parameters.Version1.MaximumSize = 8 * 1024 * 1024;
    Parameters.Version1.SectorSizeInBytes = 512;
    Error = pCreateVirtualDisk(&VhdType, Vhd, VIRTUAL_DISK_ACCESS_ALL, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters, NULL, &Disk);
    ok(Error == ERROR_SUCCESS, "%ls: create gave %lu\n", Vhd, Error);
    if (!Error) CloseHandle(Disk);

    for (Case = 0; Case <= RTL_NUMBER_OF(Descriptors); Case++)
    {
        TestAttach(Iso, TRUE, Case);
        if (!Error) TestAttach(Vhd, FALSE, Case);
    }
    DeleteFileW(Iso);
    DeleteFileW(Vhd);
}
