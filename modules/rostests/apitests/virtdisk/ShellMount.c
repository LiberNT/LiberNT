/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the shell verbs that mount and eject disc and disk image files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <shlobj.h>
#include <shellapi.h>
#include "isotest.h"

static WCHAR ImagePath[MAX_PATH];

static ULONG CountAttached(void)
{
    WCHAR Paths[4096];
    ULONG Size = sizeof(Paths), Count = 0;
    PWSTR p;

    memset(Paths, 0, sizeof(Paths));
    if (pGetAllAttachedVirtualDiskPhysicalPaths(&Size, Paths) != ERROR_SUCCESS)
        return (ULONG)-1;
    for (p = Paths; p < Paths + RTL_NUMBER_OF(Paths) && *p; p += wcslen(p) + 1)
    {
        if (!_wcsicmp(p, ImagePath))
            Count++;
    }
    return Count;
}

static BOOL WaitAttached(ULONG Expected)
{
    ULONG Waited;

    for (Waited = 0; Waited < 10000; Waited += 50)
    {
        if (CountAttached() == Expected)
            return TRUE;
        Sleep(50);
    }
    return CountAttached() == Expected;
}

static BOOL FindImageDevice(PWSTR Device, PULONG Flags)
{
    union
    {
        STORAGE_DEPENDENCY_INFO Info;
        UCHAR Buffer[4096];
    } u;
    WCHAR Name[32];
    HANDLE Handle;
    ULONG Number, Used;
    BOOL Found = FALSE;

    for (Number = 0; Number < 32 && !Found; Number++)
    {
        wsprintfW(Name, L"\\\\.\\CDROM%lu", Number);
        Handle = CreateFileW(Name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Handle == INVALID_HANDLE_VALUE)
            continue;
        memset(&u, 0, sizeof(u));
        u.Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_2;
        if (pGetStorageDependencyInformation(Handle, GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE | GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES,
                                             sizeof(u), &u.Info, &Used) == ERROR_SUCCESS &&
            u.Info.NumberEntries == 1 &&
            u.Info.Version2Entries[0].DependentVolumeRelativePath &&
            !_wcsicmp(u.Info.Version2Entries[0].DependentVolumeRelativePath, ImagePath + 2))
        {
            lstrcpyW(Device, Name);
            *Flags = u.Info.Version2Entries[0].DependencyTypeFlags;
            Found = TRUE;
        }
        CloseHandle(Handle);
    }
    return Found;
}

static HRESULT InvokeDriveVerb(WCHAR Letter, PCSTR Verb)
{
    WCHAR Root[] = L"A:\\";
    CMINVOKECOMMANDINFO Invoke;
    PCUITEMID_CHILD Child;
    IShellFolder *Folder;
    IContextMenu *Menu;
    PIDLIST_ABSOLUTE Pidl;
    HMENU PopupMenu;
    HRESULT hr;

    Root[0] = Letter;
    hr = SHParseDisplayName(Root, NULL, &Pidl, 0, NULL);
    ok(hr == S_OK, "parse %ls: 0x%lx\n", Root, hr);
    if (FAILED(hr))
        return hr;
    hr = SHBindToParent(Pidl, &IID_IShellFolder, (void **)&Folder, &Child);
    ok(hr == S_OK, "bind to the parent of %ls: 0x%lx\n", Root, hr);
    if (SUCCEEDED(hr))
    {
        hr = IShellFolder_GetUIObjectOf(Folder, NULL, 1, &Child, &IID_IContextMenu, NULL, (void **)&Menu);
        ok(hr == S_OK, "context menu of %ls: 0x%lx\n", Root, hr);
        if (SUCCEEDED(hr))
        {
            PopupMenu = CreatePopupMenu();
            hr = IContextMenu_QueryContextMenu(Menu, PopupMenu, 0, 1, 0x7fff, CMF_NORMAL);
            ok(SUCCEEDED(hr), "query the context menu of %ls: 0x%lx\n", Root, hr);
            memset(&Invoke, 0, sizeof(Invoke));
            Invoke.cbSize = sizeof(Invoke);
            Invoke.fMask = CMIC_MASK_FLAG_NO_UI;
            Invoke.lpVerb = Verb;
            Invoke.nShow = SW_SHOWNORMAL;
            hr = IContextMenu_InvokeCommand(Menu, &Invoke);
            DestroyMenu(PopupMenu);
            IContextMenu_Release(Menu);
        }
        IShellFolder_Release(Folder);
    }
    CoTaskMemFree(Pidl);
    return hr;
}

static void TestMenu(void)
{
    PCUITEMID_CHILD Child;
    PIDLIST_ABSOLUTE Pidl;
    IShellFolder *Folder;
    IContextMenu *Menu;
    WCHAR Verb[64], Text[64];
    HMENU PopupMenu;
    UINT Default, Id;
    INT Count, Index;
    BOOL Found = FALSE;
    HRESULT hr;

    hr = SHParseDisplayName(ImagePath, NULL, &Pidl, 0, NULL);
    ok(hr == S_OK, "parse %ls: 0x%lx\n", ImagePath, hr);
    if (FAILED(hr))
        return;
    hr = SHBindToParent(Pidl, &IID_IShellFolder, (void **)&Folder, &Child);
    ok(hr == S_OK, "bind to the parent of %ls: 0x%lx\n", ImagePath, hr);
    if (SUCCEEDED(hr))
    {
        hr = IShellFolder_GetUIObjectOf(Folder, NULL, 1, &Child, &IID_IContextMenu, NULL, (void **)&Menu);
        ok(hr == S_OK, "context menu of %ls: 0x%lx\n", ImagePath, hr);
        if (SUCCEEDED(hr))
        {
            PopupMenu = CreatePopupMenu();
            hr = IContextMenu_QueryContextMenu(Menu, PopupMenu, 0, 1, 0x7fff, CMF_NORMAL);
            ok(SUCCEEDED(hr), "query the context menu of %ls: 0x%lx\n", ImagePath, hr);
            Default = GetMenuDefaultItem(PopupMenu, FALSE, 0);
            Count = GetMenuItemCount(PopupMenu);
            for (Index = 0; Index < Count && !Found; Index++)
            {
                Id = GetMenuItemID(PopupMenu, Index);
                if (Id == (UINT)-1 || Id == 0)
                    continue;
                memset(Verb, 0, sizeof(Verb));
                if (FAILED(IContextMenu_GetCommandString(Menu, Id - 1, GCS_VERBW, NULL, (LPSTR)Verb, RTL_NUMBER_OF(Verb))) ||
                    _wcsicmp(Verb, L"mount"))
                {
                    continue;
                }
                Found = TRUE;
                memset(Text, 0, sizeof(Text));
                GetMenuStringW(PopupMenu, Index, Text, RTL_NUMBER_OF(Text), MF_BYPOSITION);
                ok(!wcscmp(Text, L"Mount"), "mount item text '%ls'\n", Text);
                ok(Id == Default, "mount item %u is not the default item %u\n", Id, Default);
            }
            ok(Found, "no mount item in the context menu of %ls\n", ImagePath);
            DestroyMenu(PopupMenu);
            IContextMenu_Release(Menu);
        }
        IShellFolder_Release(Folder);
    }
    CoTaskMemFree(Pidl);
}

START_TEST(ShellMount)
{
    WCHAR TempDir[MAX_PATH], Device[32], FilePath[] = L"A:\\HELLO.TXT";
    SHELLEXECUTEINFOW Execute;
    STORAGE_DEVICE_NUMBER Number;
    HANDLE File;
    char Text[64];
    UCHAR *Image;
    ULONG Flags = 0;
    DWORD Error, Read;
    WCHAR Letter;
    HRESULT hr;
    BOOL Ret;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (!LoadVirtDisk())
    {
        ok(FALSE, "virtdisk.dll lacks an export\n");
        return;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    GetTempPathW(MAX_PATH, TempDir);
    GetLongPathNameW(TempDir, TempDir, MAX_PATH);
    wsprintfW(ImagePath, L"%lslntshell%lu.iso", TempDir, GetCurrentProcessId());
    Image = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ISO_SECTORS * ISO_SECTOR);
    BuildIso(Image, ISO_SECTORS);
    ok(WriteImage(ImagePath, Image, ISO_SECTORS * ISO_SECTOR), "cannot write %ls\n", ImagePath);
    HeapFree(GetProcessHeap(), 0, Image);

    TestMenu();

    memset(&Execute, 0, sizeof(Execute));
    Execute.cbSize = sizeof(Execute);
    Execute.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    Execute.lpVerb = L"mount";
    Execute.lpFile = ImagePath;
    Execute.nShow = SW_SHOWNORMAL;
    Ret = ShellExecuteExW(&Execute);
    Error = GetLastError();
    ok(Ret, "mount verb: error %lu\n", Error);
    ok(WaitAttached(1), "the mount verb did not attach %ls\n", ImagePath);

    ok(FindImageDevice(Device, &Flags), "no device for %ls\n", ImagePath);
    trace("mounted on %ls, dependency flags 0x%lx\n", Device, Flags);
    Letter = 0;
    if (GetDeviceNumber(Device, &Number))
        Letter = FindDriveLetter(Number.DeviceNumber);
    ok(Letter != 0, "no drive letter for %ls\n", ImagePath);
    if (Letter)
    {
        FilePath[0] = Letter;
        File = CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", FilePath, GetLastError());
        if (File != INVALID_HANDLE_VALUE)
        {
            memset(Text, 0, sizeof(Text));
            Ret = ReadFile(File, Text, sizeof(Text), &Read, NULL);
            ok(Ret && !strcmp(Text, IsoFileText), "content '%s'\n", Text);
            CloseHandle(File);
        }
    }

    Execute.lpVerb = NULL;
    Ret = ShellExecuteExW(&Execute);
    Error = GetLastError();
    ok(Ret, "default verb: error %lu\n", Error);
    Sleep(1000);
    ok(CountAttached() == 1, "the default verb left %lu attachments\n", CountAttached());

    if (Letter)
    {
        hr = InvokeDriveVerb(Letter, "eject");
        ok(hr == S_OK, "eject verb: 0x%lx\n", hr);
        ok(WaitAttached(0), "the eject verb did not detach %ls\n", ImagePath);
        ok(WaitDevice(Device, FALSE), "%ls is still present after the eject verb\n", Device);
    }

    Error = DeleteFileW(ImagePath) ? ERROR_SUCCESS : GetLastError();
    ok(Error == ERROR_SUCCESS, "delete %ls: error %lu\n", ImagePath, Error);
    CoUninitialize();
}

static BOOL FindVhdDisk(PCWSTR Path, PULONG DiskNumber, PULONG Flags)
{
    union
    {
        STORAGE_DEPENDENCY_INFO Info;
        UCHAR Buffer[4096];
    } u;
    STORAGE_DEVICE_NUMBER Number;
    WCHAR Name[32];
    HANDLE Handle;
    ULONG Index, Used;
    BOOL Found = FALSE;

    for (Index = 0; Index < 32 && !Found; Index++)
    {
        wsprintfW(Name, L"\\\\.\\PhysicalDrive%lu", Index);
        Handle = CreateFileW(Name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Handle == INVALID_HANDLE_VALUE)
            continue;
        memset(&u, 0, sizeof(u));
        u.Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_2;
        if (pGetStorageDependencyInformation(Handle, GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE | GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES,
                                             sizeof(u), &u.Info, &Used) == ERROR_SUCCESS &&
            u.Info.NumberEntries == 1 &&
            u.Info.Version2Entries[0].DependentVolumeRelativePath &&
            !_wcsicmp(u.Info.Version2Entries[0].DependentVolumeRelativePath, Path + 2) &&
            GetDeviceNumber(Name, &Number))
        {
            *DiskNumber = Number.DeviceNumber;
            *Flags = u.Info.Version2Entries[0].DependencyTypeFlags;
            Found = TRUE;
        }
        CloseHandle(Handle);
    }
    return Found;
}

static void TestShellVhd(ULONG DeviceId, PCWSTR Extension, PCSTR What)
{
    WCHAR TempDir[MAX_PATH], FilePath[] = L"A:\\HELLO.TXT", Disk[32];
    SHELLEXECUTEINFOW Execute;
    ULONG DiskNumber = MAXDWORD, Flags = 0;
    HANDLE File;
    char Text[64];
    DWORD Error, Read;
    WCHAR Letter = 0;
    HRESULT hr;
    BOOL Ret;

    GetTempPathW(MAX_PATH, TempDir);
    GetLongPathNameW(TempDir, TempDir, MAX_PATH);
    wsprintfW(ImagePath, L"%lslntshell%lu%ls", TempDir, GetCurrentProcessId(), Extension);
    ok(MakeVhdVolume(DeviceId, ImagePath), "%s cannot build %ls\n", What, ImagePath);
    ok(CountAttached() == 0, "%s %ls is attached before the mount verb\n", What, ImagePath);

    TestMenu();

    memset(&Execute, 0, sizeof(Execute));
    Execute.cbSize = sizeof(Execute);
    Execute.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    Execute.lpVerb = L"mount";
    Execute.lpFile = ImagePath;
    Execute.nShow = SW_SHOWNORMAL;
    Ret = ShellExecuteExW(&Execute);
    Error = GetLastError();
    ok(Ret, "%s mount verb: error %lu\n", What, Error);
    ok(WaitAttached(1), "%s the mount verb did not attach %ls\n", What, ImagePath);

    ok(FindVhdDisk(ImagePath, &DiskNumber, &Flags), "%s no disk for %ls\n", What, ImagePath);
    trace("%s mounted on disk %lu, dependency flags 0x%lx\n", What, DiskNumber, Flags);
    if (DiskNumber != MAXDWORD)
    {
        ok(!(Flags & DEPENDENT_DISK_FLAG_READ_ONLY), "%s the mount verb attached read-only: flags 0x%lx\n", What, Flags);
        ok(Flags & DEPENDENT_DISK_FLAG_PERMANENT_LIFETIME, "%s the mount verb attach is not permanent: flags 0x%lx\n", What, Flags);
        Letter = FindVhdVolumeLetter(DiskNumber);
    }
    ok(Letter != 0, "%s no drive letter for %ls\n", What, ImagePath);
    if (Letter)
    {
        FilePath[0] = Letter;
        File = CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "%s open %ls: error %lu\n", What, FilePath, GetLastError());
        if (File != INVALID_HANDLE_VALUE)
        {
            memset(Text, 0, sizeof(Text));
            Ret = ReadFile(File, Text, sizeof(Text), &Read, NULL);
            ok(Ret && !strcmp(Text, "LiberNT VHD mount test\r\n"), "%s content '%s'\n", What, Text);
            CloseHandle(File);
        }
    }

    Execute.lpVerb = NULL;
    Ret = ShellExecuteExW(&Execute);
    Error = GetLastError();
    ok(Ret, "%s default verb: error %lu\n", What, Error);
    Sleep(1000);
    ok(CountAttached() == 1, "%s the default verb left %lu attachments\n", What, CountAttached());

    if (Letter)
    {
        wsprintfW(Disk, L"\\\\.\\PhysicalDrive%lu", DiskNumber);
        hr = InvokeDriveVerb(Letter, "eject");
        ok(hr == S_OK, "%s eject verb: 0x%lx\n", What, hr);
        ok(WaitAttached(0), "%s the eject verb did not detach %ls\n", What, ImagePath);
        ok(WaitDevice(Disk, FALSE), "%s %ls is still present after the eject verb\n", What, Disk);
    }

    Error = DeleteFileW(ImagePath) ? ERROR_SUCCESS : GetLastError();
    ok(Error == ERROR_SUCCESS, "%s delete %ls: error %lu\n", What, ImagePath, Error);
}

START_TEST(ShellVhdMount)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!LoadVirtDisk())
    {
        ok(FALSE, "virtdisk.dll lacks an export\n");
        return;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    TestShellVhd(VIRTUAL_STORAGE_TYPE_DEVICE_VHD, L".vhd", "VHD");
    TestShellVhd(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, L".vhdx", "VHDX");
    CoUninitialize();
}
