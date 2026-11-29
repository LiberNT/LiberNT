/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for mounting disc images through the shell
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <apitest.h>
#include <winioctl.h>
#include <winreg.h>
#include <winuser.h>
#include <shellapi.h>
#include <virtdisk.h>
#include <shlwapi.h>
#include <strsafe.h>
#include "IsoImage.h"

#define SHELL_LETTER_WAIT_MS 30000
#define SHELL_LETTER_POLL_MS 100

static const WCHAR ClsidDiscImageMount[] = L"{9ab3b1c9-3225-4bb4-93b6-bfb3c0d93743}";
static const WCHAR InprocServerKey[] = L"CLSID\\{9AB3B1C9-3225-4BB4-93B6-BFB3C0D93743}\\InprocServer32";

static
DWORD
QueryClassString(
    _In_z_ PCWSTR SubKey,
    _In_opt_z_ PCWSTR ValueName,
    _Out_ PDWORD Type,
    _Out_writes_z_(Length) PWCHAR Buffer,
    _In_ DWORD Length)
{
    HKEY Key;
    DWORD Size = (Length - 1) * sizeof(WCHAR);
    DWORD Error;

    *Type = REG_NONE;
    ZeroMemory(Buffer, Length * sizeof(WCHAR));
    Error = RegOpenKeyExW(HKEY_CLASSES_ROOT, SubKey, 0, KEY_READ, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = RegQueryValueExW(Key, ValueName, NULL, Type, (LPBYTE)Buffer, &Size);
    RegCloseKey(Key);
    return Error;
}

static
VOID
CheckValue(
    _In_z_ PCWSTR SubKey,
    _In_opt_z_ PCWSTR ValueName,
    _In_ DWORD ExpectedType,
    _In_z_ PCWSTR Expected)
{
    WCHAR Buffer[MAX_PATH];
    DWORD Error;
    DWORD Type;

    Error = QueryClassString(SubKey, ValueName, &Type, Buffer, ARRAYSIZE(Buffer));
    ok(Error == ERROR_SUCCESS && Type == ExpectedType && wcscmp(Buffer, Expected) == 0,
       "%S\\%S is %S of type %lu, error %lu, expected %S of type %lu\n",
       SubKey, ValueName ? ValueName : L"", Buffer, Type, Error, Expected, ExpectedType);
}

static
VOID
TestRegistry(VOID)
{
    WCHAR Buffer[MAX_PATH];
    DWORD Error;
    DWORD Type;

    CheckValue(L".iso", NULL, REG_SZ, L"Windows.IsoFile");
    CheckValue(L".img", NULL, REG_SZ, L"Windows.IsoFile");
    CheckValue(L"Windows.IsoFile", NULL, REG_SZ, L"Disc Image File");
    CheckValue(L"Windows.IsoFile", L"FriendlyTypeName", REG_EXPAND_SZ,
               L"@%SystemRoot%\\System32\\shell32.dll,-30602");
    CheckValue(L"Windows.IsoFile\\shell", NULL, REG_SZ, L"mount");
    CheckValue(L"Windows.IsoFile\\shell\\mount", L"MultiSelectModel", REG_SZ, L"Document");
    CheckValue(L"Windows.IsoFile\\shell\\mount", L"CommandStateSync", REG_SZ, L"");
    CheckValue(L"Windows.IsoFile\\shell\\mount", L"ExplorerCommandHandler", REG_SZ, ClsidDiscImageMount);
    CheckValue(L"Windows.IsoFile\\shell\\mount\\command", NULL, REG_EXPAND_SZ, L"%SystemRoot%\\Explorer.exe");
    CheckValue(L"Windows.IsoFile\\shell\\mount\\command", L"DelegateExecute", REG_SZ, ClsidDiscImageMount);
    CheckValue(InprocServerKey, L"ThreadingModel", REG_SZ, L"Apartment");

    Error = QueryClassString(InprocServerKey, NULL, &Type, Buffer, ARRAYSIZE(Buffer));
    ok(Error == ERROR_SUCCESS && StrStrIW(Buffer, L"shell32.dll") != NULL,
       "The mount verb server is %S, error %lu\n", Buffer, Error);

    /* LiberNT has no imageres.dll and its context menu takes the verb title from MUIVerb, not from the ExplorerCommandHandler */
    Error = QueryClassString(L"Windows.IsoFile\\DefaultIcon", NULL, &Type, Buffer, ARRAYSIZE(Buffer));
    todo_ros ok(Error == ERROR_SUCCESS && wcscmp(Buffer, L"%SystemRoot%\\System32\\imageres.dll,-5205") == 0,
                "The disc image icon is %S, error %lu\n", Buffer, Error);
    Error = QueryClassString(L"Windows.IsoFile\\shell\\mount", L"MUIVerb", &Type, Buffer, ARRAYSIZE(Buffer));
    todo_ros ok(Error == ERROR_FILE_NOT_FOUND, "The mount verb has a MUIVerb %S, error %lu\n", Buffer, Error);
}

static
BOOL
IsOurImage(
    _In_ WCHAR Letter)
{
    WCHAR Path[] = L"A:\\HELLO.TXT";
    UCHAR Buffer[ISO_FILE_SIZE];
    DWORD Read = 0;
    HANDLE File;
    ULONG Index;

    Path[0] = Letter;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    if (!ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL) || (Read != ISO_FILE_SIZE))
    {
        CloseHandle(File);
        return FALSE;
    }
    CloseHandle(File);

    for (Index = 0; Index < ISO_FILE_SIZE; Index++)
    {
        if (Buffer[Index] != FilePattern(Index))
            return FALSE;
    }
    return TRUE;
}

static
VOID
ScanCdromLetters(
    _Out_writes_(26) PBOOL Letters)
{
    WCHAR Root[] = L"A:\\";
    WCHAR Letter;

    for (Letter = L'A'; Letter <= L'Z'; Letter++)
    {
        Root[0] = Letter;
        Letters[Letter - L'A'] = GetDriveTypeW(Root) == DRIVE_CDROM;
    }
}

static
WCHAR
WaitForMountedLetter(
    _In_reads_(26) const BOOL *Taken)
{
    WCHAR Root[] = L"A:\\";
    DWORD Waited;
    WCHAR Letter;

    for (Waited = 0; Waited < SHELL_LETTER_WAIT_MS; Waited += SHELL_LETTER_POLL_MS)
    {
        for (Letter = L'A'; Letter <= L'Z'; Letter++)
        {
            Root[0] = Letter;
            if (Taken[Letter - L'A'])
                continue;
            if (GetDriveTypeW(Root) != DRIVE_CDROM)
                continue;
            if (IsOurImage(Letter))
                return Letter;
        }
        Sleep(SHELL_LETTER_POLL_MS);
    }
    return 0;
}

static
BOOL
WaitForLetterGone(
    _In_ WCHAR Letter)
{
    WCHAR Root[] = L"A:\\";
    DWORD Waited;

    Root[0] = Letter;
    for (Waited = 0; Waited < SHELL_LETTER_WAIT_MS / 2; Waited += SHELL_LETTER_POLL_MS)
    {
        if (GetDriveTypeW(Root) != DRIVE_CDROM)
            return TRUE;
        Sleep(SHELL_LETTER_POLL_MS);
    }
    return FALSE;
}

static
BOOL
EjectLetter(
    _In_ WCHAR Letter)
{
    WCHAR Device[] = L"\\\\.\\A:";
    DWORD Returned;
    HANDLE Drive;
    BOOL Result;

    Device[4] = Letter;
    Drive = CreateFileW(Device, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Drive == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = DeviceIoControl(Drive, IOCTL_STORAGE_EJECT_MEDIA, NULL, 0, NULL, 0, &Returned, NULL);
    CloseHandle(Drive);
    return Result;
}

static
BOOL
EjectThroughShell(
    _In_ WCHAR Letter)
{
    SHELLEXECUTEINFOW Sei;
    WCHAR Root[] = L"A:\\";

    Root[0] = Letter;
    ZeroMemory(&Sei, sizeof(Sei));
    Sei.cbSize = sizeof(Sei);
    Sei.fMask = SEE_MASK_INVOKEIDLIST | SEE_MASK_FLAG_NO_UI;
    Sei.lpVerb = L"eject";
    Sei.lpFile = Root;
    Sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&Sei);
}

static
BOOL
IsImageReleased(
    _In_z_ PCWSTR IsoPath)
{
    HANDLE File;

    File = CreateFileW(IsoPath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

static
WCHAR
MountThroughShell(
    _In_z_ PCWSTR IsoPath,
    _In_opt_z_ PCWSTR Verb,
    _In_opt_z_ PCWSTR Class,
    _In_z_ PCSTR How)
{
    SHELLEXECUTEINFOW Sei;
    BOOL Taken[26];
    WCHAR Letter;

    ScanCdromLetters(Taken);

    ZeroMemory(&Sei, sizeof(Sei));
    Sei.cbSize = sizeof(Sei);
    Sei.fMask = SEE_MASK_FLAG_NO_UI;
    if (Class != NULL)
    {
        Sei.fMask |= SEE_MASK_CLASSNAME;
        Sei.lpClass = (PWCHAR)Class;
    }
    Sei.lpFile = (PWCHAR)IsoPath;
    Sei.lpVerb = (PWCHAR)Verb;
    Sei.nShow = SW_SHOWNORMAL;
    ok(ShellExecuteExW(&Sei), "ShellExecuteEx %s failed with %lu\n", How, GetLastError());
    ok((ULONG_PTR)Sei.hInstApp > 32, "ShellExecuteEx %s gave hInstApp %Iu\n", How, (ULONG_PTR)Sei.hInstApp);

    Letter = WaitForMountedLetter(Taken);
    ok(Letter != 0, "The image mounted %s got no drive letter\n", How);
    return Letter;
}

static
VOID
TestMountAndEject(
    _In_z_ PCWSTR IsoPath,
    _In_opt_z_ PCWSTR Verb,
    _In_opt_z_ PCWSTR Class,
    _In_z_ PCSTR How)
{
    WCHAR Letter;

    Letter = MountThroughShell(IsoPath, Verb, Class, How);
    if (Letter == 0)
        return;

    ok(!IsImageReleased(IsoPath), "The image mounted %s is not held open\n", How);
    ok(EjectThroughShell(Letter), "The eject verb on drive %C failed with %lu\n", Letter, GetLastError());
    ok(WaitForLetterGone(Letter), "Drive %C is still present after the eject verb\n", Letter);
    ok(IsImageReleased(IsoPath), "The image mounted %s is still attached after the eject verb\n", How);
}

static
VOID
TestEjectMedia(
    _In_z_ PCWSTR IsoPath)
{
    VIRTUAL_STORAGE_TYPE StorageType;
    WCHAR Root[] = L"A:\\";
    HANDLE Handle = NULL;
    DWORD Error;
    WCHAR Letter;

    Letter = MountThroughShell(IsoPath, NULL, NULL, "for IOCTL_STORAGE_EJECT_MEDIA");
    if (Letter == 0)
        return;
    Root[0] = Letter;

    ok(EjectLetter(Letter), "IOCTL_STORAGE_EJECT_MEDIA on drive %C failed with %lu\n", Letter, GetLastError());
    Sleep(3000);

    /* FIXME: LiberNT's vdisk removes the whole drive on IOCTL_STORAGE_EJECT_MEDIA; Windows keeps an empty drive */
    todo_ros ok(GetDriveTypeW(Root) == DRIVE_CDROM, "Drive %C went away after IOCTL_STORAGE_EJECT_MEDIA\n", Letter);
    todo_ros ok(!IsImageReleased(IsoPath), "The image was detached by IOCTL_STORAGE_EJECT_MEDIA\n");

    if (GetDriveTypeW(Root) != DRIVE_CDROM)
        return;

    StorageType.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
    StorageType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    Error = OpenVirtualDisk(&StorageType, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "Opening the image with an ejected medium gave %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = DetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_SUCCESS, "Detaching the image with an ejected medium gave %lu\n", Error);
    CloseHandle(Handle);
    ok(WaitForLetterGone(Letter), "Drive %C is still present after detaching\n", Letter);
    ok(IsImageReleased(IsoPath), "The image is still attached after detaching\n");
}

static
VOID
TestFindExecutable(
    _In_z_ PCWSTR IsoPath)
{
    WCHAR Expected[MAX_PATH];
    WCHAR Result[MAX_PATH];
    HINSTANCE Instance;

    ok(GetWindowsDirectoryW(Expected, ARRAYSIZE(Expected)) != 0, "GetWindowsDirectoryW failed\n");
    StringCchCatW(Expected, ARRAYSIZE(Expected), L"\\Explorer.exe");

    Result[0] = UNICODE_NULL;
    Instance = FindExecutableW(IsoPath, NULL, Result);
    ok((ULONG_PTR)Instance > 32, "FindExecutable gave %Iu\n", (ULONG_PTR)Instance);
    ok(_wcsicmp(Result, Expected) == 0, "FindExecutable found %S, expected %S\n", Result, Expected);
}

START_TEST(ShellMount)
{
    WCHAR Directory[MAX_PATH];
    WCHAR Path[MAX_PATH];

    TestRegistry();

    ok(GetTempPathW(ARRAYSIZE(Directory), Directory) != 0, "GetTempPathW failed\n");
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%svirtdisk_apitest_shell.iso", Directory);
    DeleteFileW(Path);

    if (!BuildIso(Path))
    {
        skip("Cannot write the test image to %S\n", Directory);
        return;
    }

    TestFindExecutable(Path);
    TestMountAndEject(Path, NULL, NULL, "through the default verb");
    TestMountAndEject(Path, L"mount", NULL, "through the mount verb");
    TestMountAndEject(Path, NULL, L"Windows.IsoFile", "through its class");
    TestEjectMedia(Path);

    ok(DeleteFileW(Path), "The image is still attached at the end: %lu\n", GetLastError());
}
