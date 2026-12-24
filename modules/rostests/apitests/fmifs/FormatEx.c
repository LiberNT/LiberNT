/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test FormatEx on a volume that is in use
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <windef.h>
#include <winbase.h>
#include <winioctl.h>
#include <ndk/rtlfuncs.h>
#include <fmifs/fmifs.h>

#define SCRATCH_LABEL L"LNTFMTTEST"
#define FORMAT_LABEL L"LNTFMTNTFS"
#define MAX_COMMANDS 64
#define DISKPART_TIMEOUT 60000

typedef VOID (NTAPI *PFORMATEX)(PWCHAR, FMIFS_MEDIA_FLAG, PWCHAR, PWCHAR, BOOLEAN, ULONG, PFMIFSCALLBACK);

typedef enum _HOLDER
{
    HoldVolumeData,
    HoldFile,
    HoldVolumeAttributes,
} HOLDER;

static PFORMATEX pFormatEx;
static CALLBACKCOMMAND Commands[MAX_COMMANDS];
static ULONG CommandCount;
static ULONG InUseCount;
static ULONG DoneCount;
static BOOLEAN DoneSuccess;

static BOOLEAN NTAPI
FormatCallback(
    _In_ CALLBACKCOMMAND Command,
    _In_ ULONG SubAction,
    _In_ PVOID ActionInfo)
{
    if (Command == PROGRESS || Command == STRUCTUREPROGRESS)
        return TRUE;
    if (CommandCount < MAX_COMMANDS)
        Commands[CommandCount] = Command;
    CommandCount++;
    if (Command == VOLUMEINUSE)
        InUseCount++;
    if (Command == DONE)
    {
        DoneCount++;
        DoneSuccess = *(PBOOLEAN)ActionInfo;
    }
    return TRUE;
}

static WCHAR
FindScratchVolume(VOID)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Label[MAX_PATH + 1];
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        Root[0] = Letter;
        if (GetDriveTypeW(Root) != DRIVE_FIXED)
            continue;
        if (!GetVolumeInformationW(Root, Label, ARRAYSIZE(Label), NULL, NULL, NULL, NULL, 0))
            continue;
        if (_wcsicmp(Label, SCRATCH_LABEL) == 0 || _wcsicmp(Label, FORMAT_LABEL) == 0)
            return Letter;
    }
    return UNICODE_NULL;
}

static BOOL
GetPartitionInfo(
    _In_ PCWSTR Device,
    _In_ PCWSTR What,
    _Out_ PPARTITION_INFORMATION_EX Info)
{
    HANDLE Volume;
    DWORD Bytes;
    BOOL Ret;

    Volume = CreateFileW(Device, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "%ls: CreateFile(%ls) failed, error %lu\n", What, Device, GetLastError());
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = DeviceIoControl(Volume, IOCTL_DISK_GET_PARTITION_INFO_EX, NULL, 0, Info, sizeof(*Info), &Bytes, NULL);
    ok(Ret, "%ls: IOCTL_DISK_GET_PARTITION_INFO_EX failed, error %lu\n", What, GetLastError());
    CloseHandle(Volume);
    return Ret;
}

static VOID
CheckPartitionType(
    _In_ PCWSTR Device,
    _In_ PCWSTR What,
    _In_ const PARTITION_INFORMATION_EX *Before,
    _In_ BYTE ExpectedMbrType)
{
    PARTITION_INFORMATION_EX After;

    if (!GetPartitionInfo(Device, What, &After))
        return;
    ok(After.PartitionStyle == Before->PartitionStyle, "%ls: partition style changed from %d to %d\n",
       What, Before->PartitionStyle, After.PartitionStyle);
    if (After.PartitionStyle == PARTITION_STYLE_MBR)
        ok(After.Mbr.PartitionType == ExpectedMbrType, "%ls: partition type is 0x%02x, expected 0x%02x\n",
           What, After.Mbr.PartitionType, ExpectedMbrType);
    else if (After.PartitionStyle == PARTITION_STYLE_GPT)
        ok(IsEqualGUID(&After.Gpt.PartitionType, &Before->Gpt.PartitionType), "%ls: GPT partition type changed\n", What);
    else
        ok(FALSE, "%ls: unexpected partition style %d\n", What, After.PartitionStyle);
}

static VOID
FormatHeld(
    _In_ WCHAR Letter,
    _In_ HOLDER Holder)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Device[] = L"\\\\.\\?:";
    WCHAR File[] = L"?:\\held.txt";
    WCHAR FileSystem[MAX_PATH + 1];
    WCHAR OldFileSystem[MAX_PATH + 1];
    WCHAR Label[MAX_PATH + 1];
    WCHAR What[16];
    PARTITION_INFORMATION_EX Before;
    BYTE Sector[512];
    HANDLE Held;
    DWORD Read;
    BOOL Ret;

    Root[0] = Letter;
    Device[4] = Letter;
    File[0] = Letter;
    OldFileSystem[0] = UNICODE_NULL;
    GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, OldFileSystem, ARRAYSIZE(OldFileSystem));
    swprintf(What, ARRAYSIZE(What), L"Holder %d", Holder);
    if (!GetPartitionInfo(Device, What, &Before))
        return;

    if (Holder == HoldVolumeData)
        Held = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    else if (Holder == HoldFile)
        Held = CreateFileW(File, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_ALWAYS, 0, NULL);
    else
        Held = CreateFileW(Device, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    ok(Held != INVALID_HANDLE_VALUE, "Holder %d: CreateFile failed, error %lu\n", Holder, GetLastError());
    if (Held == INVALID_HANDLE_VALUE)
        return;

    CommandCount = 0;
    InUseCount = 0;
    DoneCount = 0;
    DoneSuccess = FALSE;
    pFormatEx(Root, FMIFS_HARDDISK, L"NTFS", FORMAT_LABEL, TRUE, 0, FormatCallback);
    ok(DoneCount == 1, "Holder %d: DONE was reported %lu times\n", Holder, DoneCount);

    if (Holder == HoldVolumeAttributes)
    {
        ok(InUseCount == 0, "Holder %d: VOLUMEINUSE was reported %lu times\n", Holder, InUseCount);
        ok(DoneSuccess == TRUE, "Holder %d: FormatEx reported failure\n", Holder);
    }
    else
    {
        ok(CommandCount == 2, "Holder %d: %lu callbacks were reported\n", Holder, CommandCount);
        ok(Commands[0] == VOLUMEINUSE, "Holder %d: first callback is %d\n", Holder, Commands[0]);
        ok(Commands[1] == DONE, "Holder %d: second callback is %d\n", Holder, Commands[1]);
        ok(DoneSuccess == FALSE, "Holder %d: FormatEx reported success\n", Holder);
    }

    if (Holder == HoldVolumeData)
    {
        SetFilePointer(Held, 0, NULL, FILE_BEGIN);
        Ret = ReadFile(Held, Sector, sizeof(Sector), &Read, NULL);
        ok(Ret, "Holder %d: the held volume handle no longer reads, error %lu\n", Holder, GetLastError());
    }
    CloseHandle(Held);
    if (Holder == HoldFile)
        DeleteFileW(File);

    if (Holder != HoldVolumeAttributes)
        CheckPartitionType(Device, What, &Before, Before.Mbr.PartitionType);

    Label[0] = UNICODE_NULL;
    FileSystem[0] = UNICODE_NULL;
    Ret = GetVolumeInformationW(Root, Label, ARRAYSIZE(Label), NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem));
    ok(Ret, "Holder %d: GetVolumeInformation failed, error %lu\n", Holder, GetLastError());
    if (!Ret)
        return;
    if (Holder == HoldVolumeAttributes)
    {
        ok(wcscmp(FileSystem, L"NTFS") == 0, "Holder %d: file system is %ls\n", Holder, FileSystem);
        ok(_wcsicmp(Label, FORMAT_LABEL) == 0, "Holder %d: label is %ls\n", Holder, Label);
    }
    else
    {
        ok(wcscmp(FileSystem, OldFileSystem) == 0, "Holder %d: file system changed from %ls to %ls\n",
           Holder, OldFileSystem, FileSystem);
    }
}

static VOID
FormatSetsPartitionType(
    _In_ WCHAR Letter,
    _In_ PCWSTR FileSystem,
    _In_ BYTE Expected)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Device[] = L"\\\\.\\?:";
    WCHAR Format[16];
    PARTITION_INFORMATION_EX Before;

    Root[0] = Letter;
    Device[4] = Letter;
    wcscpy(Format, FileSystem);
    if (!GetPartitionInfo(Device, FileSystem, &Before))
        return;

    CommandCount = 0;
    InUseCount = 0;
    DoneCount = 0;
    DoneSuccess = FALSE;
    pFormatEx(Root, FMIFS_HARDDISK, Format, FORMAT_LABEL, TRUE, 0, FormatCallback);
    ok(DoneCount == 1, "%ls: DONE was reported %lu times\n", FileSystem, DoneCount);
    if (InUseCount != 0)
    {
        skip("%ls: another program has the scratch volume open\n", FileSystem);
        return;
    }
    ok(DoneSuccess == TRUE, "%ls: FormatEx reported failure\n", FileSystem);
    if (DoneSuccess != TRUE)
        return;

    CheckPartitionType(Device, FileSystem, &Before, Expected);
}

static VOID
DiskpartSetsPartitionType(
    _In_ WCHAR Letter,
    _In_ PCWSTR FileSystem,
    _In_ BYTE Expected)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Device[] = L"\\\\.\\?:";
    WCHAR NewFileSystem[MAX_PATH + 1];
    WCHAR What[32];
    WCHAR Temp[MAX_PATH + 1];
    WCHAR Script[MAX_PATH];
    WCHAR System[MAX_PATH];
    WCHAR Command[MAX_PATH * 3];
    CHAR Text[128];
    SECURITY_ATTRIBUTES Attributes;
    STARTUPINFOW Startup;
    PROCESS_INFORMATION Process;
    PARTITION_INFORMATION_EX Before;
    HANDLE File;
    HANDLE Sink;
    DWORD Written = 0;
    DWORD Wait;
    DWORD Exit;
    BOOL Ret;
    int Length;

    Root[0] = Letter;
    Device[4] = Letter;
    _snwprintf(What, ARRAYSIZE(What) - 1, L"diskpart %ls", FileSystem);
    What[ARRAYSIZE(What) - 1] = UNICODE_NULL;

    if (!GetPartitionInfo(Device, What, &Before))
        return;

    Length = GetSystemDirectoryW(System, ARRAYSIZE(System));
    ok(Length > 0 && Length < ARRAYSIZE(System), "%ls: GetSystemDirectory returned %d\n", What, Length);
    if (Length <= 0 || Length >= ARRAYSIZE(System))
        return;
    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    ok(Length > 0 && Length < ARRAYSIZE(Temp), "%ls: GetTempPath returned %d\n", What, Length);
    if (Length <= 0 || Length >= ARRAYSIZE(Temp))
        return;
    Ret = GetTempFileNameW(Temp, L"fmt", 0, Script) != 0;
    ok(Ret, "%ls: GetTempFileName(%ls) failed, error %lu\n", What, Temp, GetLastError());
    if (!Ret)
        return;

    Length = sprintf(Text, "select volume %c\r\nformat fs=%ls quick override label=%ls\r\n",
                     (CHAR)Letter, FileSystem, FORMAT_LABEL);
    File = CreateFileW(Script, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: CreateFile(%ls) failed, error %lu\n", What, Script, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Script);
        return;
    }
    Ret = WriteFile(File, Text, Length, &Written, NULL);
    ok(Ret && Written == Length, "%ls: wrote %lu of %d bytes, error %lu\n", What, Written, Length, GetLastError());
    CloseHandle(File);
    if (!Ret || Written != Length)
    {
        DeleteFileW(Script);
        return;
    }

    Attributes.nLength = sizeof(Attributes);
    Attributes.lpSecurityDescriptor = NULL;
    Attributes.bInheritHandle = TRUE;
    Sink = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Attributes, OPEN_EXISTING, 0, NULL);
    ok(Sink != INVALID_HANDLE_VALUE, "%ls: CreateFile(NUL) failed, error %lu\n", What, GetLastError());
    if (Sink == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Script);
        return;
    }

    swprintf(Command, ARRAYSIZE(Command), L"\"%ls\\diskpart.exe\" /s \"%ls\"", System, Script);
    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Sink;
    Startup.hStdError = Sink;
    Ret = CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Ret, "%ls: CreateProcess failed, error %lu\n", What, GetLastError());
    CloseHandle(Sink);
    if (!Ret)
    {
        DeleteFileW(Script);
        return;
    }
    CloseHandle(Process.hThread);

    Wait = WaitForSingleObject(Process.hProcess, DISKPART_TIMEOUT);
    ok(Wait == WAIT_OBJECT_0, "%ls: waiting for diskpart returned %lu, error %lu\n", What, Wait, GetLastError());
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, 1);
        CloseHandle(Process.hProcess);
        DeleteFileW(Script);
        return;
    }
    Ret = GetExitCodeProcess(Process.hProcess, &Exit);
    ok(Ret, "%ls: GetExitCodeProcess failed, error %lu\n", What, GetLastError());
    CloseHandle(Process.hProcess);
    DeleteFileW(Script);
    if (!Ret)
        return;
    ok(Exit == 0, "%ls: diskpart exited with %lu\n", What, Exit);
    if (Exit != 0)
        return;

    Ret = GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, NewFileSystem, ARRAYSIZE(NewFileSystem));
    ok(Ret, "%ls: GetVolumeInformation failed, error %lu\n", What, GetLastError());
    if (!Ret)
        return;
    ok(wcscmp(NewFileSystem, FileSystem) == 0, "%ls: file system is %ls\n", What, NewFileSystem);

    CheckPartitionType(Device, What, &Before, Expected);
}

START_TEST(FormatEx)
{
    HMODULE Module;
    WCHAR Letter;

    Letter = FindScratchVolume();
    if (Letter == UNICODE_NULL)
    {
        skip("No fixed volume labelled %ls or %ls\n", SCRATCH_LABEL, FORMAT_LABEL);
        return;
    }

    Module = LoadLibraryW(L"fmifs.dll");
    ok(Module != NULL, "LoadLibrary(fmifs.dll) failed, error %lu\n", GetLastError());
    if (Module == NULL)
        return;
    pFormatEx = (PFORMATEX)GetProcAddress(Module, "FormatEx");
    ok(pFormatEx != NULL, "FormatEx is not exported\n");
    if (pFormatEx == NULL)
        return;

    FormatHeld(Letter, HoldVolumeData);
    FormatHeld(Letter, HoldFile);
    FormatHeld(Letter, HoldVolumeAttributes);
    FormatSetsPartitionType(Letter, L"FAT32", PARTITION_FAT32_XINT13);
    FormatSetsPartitionType(Letter, L"FAT", PARTITION_XINT13);
    FormatHeld(Letter, HoldVolumeData);
    FormatHeld(Letter, HoldFile);
    FormatSetsPartitionType(Letter, L"NTFS", PARTITION_IFS);
    DiskpartSetsPartitionType(Letter, L"FAT32", PARTITION_FAT32_XINT13);
    DiskpartSetsPartitionType(Letter, L"NTFS", PARTITION_IFS);

    FreeLibrary(Module);
}
