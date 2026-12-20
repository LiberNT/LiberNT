/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DOS paths of a volume reached through long mount points
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PATH_CHARS 40000

static WCHAR Names[PATH_CHARS];

static BOOL
FindByLabel(
    _In_ PCWSTR Label,
    _Out_writes_(64) PWSTR Volume)
{
    WCHAR Name[64], Got[64];
    HANDLE Find;

    Find = FindFirstVolumeW(Name, RTL_NUMBER_OF(Name));
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        Got[0] = UNICODE_NULL;
        if (GetVolumeInformationW(Name, Got, RTL_NUMBER_OF(Got), NULL, NULL, NULL, NULL, 0) &&
            !_wcsicmp(Got, Label))
        {
            StringCchCopyW(Volume, 64, Name);
            FindVolumeClose(Find);
            return TRUE;
        }
    } while (FindNextVolumeW(Find, Name, RTL_NUMBER_OF(Name)));
    FindVolumeClose(Find);
    return FALSE;
}

static VOID
DropDriveLetters(
    _In_ PCWSTR Volume)
{
    WCHAR List[512];
    PWSTR Path;
    DWORD Length = 0;

    if (!GetVolumePathNamesForVolumeNameW(Volume, List, RTL_NUMBER_OF(List), &Length))
        return;
    for (Path = List; *Path; Path += wcslen(Path) + 1)
    {
        if (wcslen(Path) == 3)
            DeleteVolumeMountPointW(Path);
    }
}

/* Appends Chars characters of nested directory names to Path and creates them */
static BOOL
MakeChain(
    _Inout_updates_(PATH_CHARS) PWSTR Path,
    _In_ WCHAR First,
    _In_ ULONG Chars)
{
    SIZE_T End;
    ULONG Count, Index;

    while (Chars > 0)
    {
        Count = min(Chars, 200);
        End = wcslen(Path);
        for (Index = 0; Index < Count - 1; Index++)
            Path[End + Index] = (Index == 0) ? First : (WCHAR)(L'a' + Index % 26);
        Path[End + Count - 1] = L'\\';
        Path[End + Count] = UNICODE_NULL;
        Chars -= Count;
        if (!CreateDirectoryW(Path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    return TRUE;
}

static VOID
RemoveChain(
    _Inout_ PWSTR Path,
    _In_ SIZE_T Keep)
{
    PWSTR Slash;

    while (wcslen(Path) > Keep)
    {
        RemoveDirectoryW(Path);
        Path[wcslen(Path) - 1] = UNICODE_NULL;
        Slash = wcsrchr(Path, L'\\');
        if (!Slash)
            break;
        Slash[1] = UNICODE_NULL;
    }
}

/* The single-path query gives the path without its last backslash, and refuses one that does not fit 16 bits */
static VOID
QueryOnePath(
    _In_ HANDLE MountMgr,
    _In_ PCWSTR Volume,
    _In_ PCWSTR Expected,
    _In_ BOOL TooLong)
{
    struct
    {
        USHORT NameLength;
        WCHAR Name[64];
    } Target;
    MOUNTMGR_VOLUME_PATHS Small;
    PMOUNTMGR_VOLUME_PATHS Paths;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;
    ULONG Length;

    /* \\?\Volume{...}\ becomes \??\Volume{...} */
    StringCchCopyW(Target.Name, RTL_NUMBER_OF(Target.Name), L"\\??");
    StringCchCatW(Target.Name, RTL_NUMBER_OF(Target.Name), Volume + 3);
    Target.Name[wcslen(Target.Name) - 1] = UNICODE_NULL;
    Target.NameLength = (USHORT)(wcslen(Target.Name) * sizeof(WCHAR));
    Length = FIELD_OFFSET(MOUNTMGR_TARGET_NAME, DeviceName) + Target.NameLength;
    RtlZeroMemory(&Small, sizeof(Small));

    Status = NtDeviceIoControlFile(MountMgr, NULL, NULL, NULL, &Iosb, IOCTL_MOUNTMGR_QUERY_DOS_VOLUME_PATH,
                                   &Target, Length, &Small, sizeof(Small));
    if (TooLong)
    {
        ok(Status == STATUS_INTEGER_OVERFLOW, "the query of a path of %Iu characters returned 0x%08lx\n",
           wcslen(Expected), Status);
        return;
    }
    ok(Status == STATUS_BUFFER_OVERFLOW, "the short query returned 0x%08lx\n", Status);
    ok(Small.MultiSzLength == (wcslen(Expected) + 1) * sizeof(WCHAR),
       "the path needs %lu bytes, expected %Iu\n", Small.MultiSzLength, (wcslen(Expected) + 1) * sizeof(WCHAR));
    if (Status != STATUS_BUFFER_OVERFLOW)
        return;

    Paths = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Paths) + Small.MultiSzLength);
    if (!Paths)
    {
        skip("no memory for %lu bytes\n", Small.MultiSzLength);
        return;
    }
    Status = NtDeviceIoControlFile(MountMgr, NULL, NULL, NULL, &Iosb, IOCTL_MOUNTMGR_QUERY_DOS_VOLUME_PATH,
                                   &Target, Length, Paths, sizeof(*Paths) + Small.MultiSzLength);
    ok(Status == STATUS_SUCCESS, "the full query returned 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok(Paths->MultiSzLength == Small.MultiSzLength, "the path takes %lu bytes, %lu before\n",
           Paths->MultiSzLength, Small.MultiSzLength);
        ok(wcslen(Paths->MultiSz) == wcslen(Expected) - 1 && !wcsncmp(Paths->MultiSz, Expected, wcslen(Expected) - 1),
           "the path has %Iu characters, expected %Iu\n", wcslen(Paths->MultiSz), wcslen(Expected) - 1);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Paths);
}

START_TEST(LongMountPointPath)
{
    static WCHAR Mid[PATH_CHARS], Leaf[PATH_CHARS], Expected[PATH_CHARS];
    static const ULONG Sizes[] = { 16000, 18000 };
    WCHAR Host[16], V0[64], V1[64], V2[64];
    HANDLE MountMgr;
    DWORD Length;
    ULONG Index;

    if (!FindByLabel(L"LNTV0", V0) || !FindByLabel(L"LNTV1", V1) || !FindByLabel(L"LNTV2", V2))
    {
        skip("Needs an NTFS volume LNTV0 with a drive letter, an NTFS volume LNTV1 and a volume LNTV2\n");
        return;
    }
    MountMgr = GetMountMgrHandle(FILE_READ_ATTRIBUTES);
    if (!MountMgr)
    {
        skip("Cannot open the mount point manager\n");
        return;
    }

    DropDriveLetters(V1);
    DropDriveLetters(V2);
    Length = 0;
    ok(GetVolumePathNamesForVolumeNameW(V0, Names, RTL_NUMBER_OF(Names), &Length) && wcslen(Names) == 3,
       "LNTV0 has no drive letter\n");
    StringCchCopyW(Host, RTL_NUMBER_OF(Host), Names);

    for (Index = 0; Index < RTL_NUMBER_OF(Sizes); Index++)
    {
        StringCchCopyW(Mid, RTL_NUMBER_OF(Mid), L"\\\\?\\");
        StringCchCatW(Mid, RTL_NUMBER_OF(Mid), Host);
        StringCchCopyW(Leaf, RTL_NUMBER_OF(Leaf), V1);
        if (!MakeChain(Mid, L'P' + (WCHAR)Index, Sizes[Index]) || !MakeChain(Leaf, L'Q' + (WCHAR)Index, Sizes[Index]))
        {
            skip("Cannot create directories of %lu characters: %lu\n", Sizes[Index], GetLastError());
            break;
        }

        ok(SetVolumeMountPointW(Mid, V1), "mounting LNTV1 at %Iu characters failed: %lu\n", wcslen(Mid), GetLastError());
        ok(SetVolumeMountPointW(Leaf, V2), "mounting LNTV2 at %Iu characters failed: %lu\n", wcslen(Leaf), GetLastError());

        /* The DOS path of LNTV2 goes through both mount points */
        StringCchCopyW(Expected, RTL_NUMBER_OF(Expected), Mid + 4);
        StringCchCatW(Expected, RTL_NUMBER_OF(Expected), Leaf + wcslen(V1));

        Length = 0;
        Names[0] = UNICODE_NULL;
        ok(GetVolumePathNamesForVolumeNameW(V2, Names, RTL_NUMBER_OF(Names), &Length),
           "GetVolumePathNamesForVolumeNameW failed: %lu\n", GetLastError());
        ok(!wcscmp(Names, Expected), "%lu: the first path has %Iu characters, expected %Iu\n",
           Sizes[Index], wcslen(Names), wcslen(Expected));

        QueryOnePath(MountMgr, V2, Expected, wcslen(Expected) - 1 > UNICODE_STRING_MAX_CHARS);

        ok(DeleteVolumeMountPointW(Leaf), "unmounting LNTV2 failed: %lu\n", GetLastError());
        ok(DeleteVolumeMountPointW(Mid), "unmounting LNTV1 failed: %lu\n", GetLastError());
        RemoveChain(Leaf, wcslen(V1));
        RemoveChain(Mid, 4 + wcslen(Host));
    }

    CloseHandle(MountMgr);
}
