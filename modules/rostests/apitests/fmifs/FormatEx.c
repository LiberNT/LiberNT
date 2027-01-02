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
#include <ndk/iofuncs.h>
#include <ndk/rtlfuncs.h>
#include <fmifs/fmifs.h>
#include <apitest_iathook.h>

#define SCRATCH_LABEL L"LNTFMTTEST"
#define FORMAT_LABEL L"LNTFMTNTFS"
#define MAX_COMMANDS 64
#define TOOL_TIMEOUT 60000
#define SMALL_VOLUME (73719 * 512)
#define DEFAULT_FAT32_VOLUME (64 * 1024 * 1024)

typedef VOID (NTAPI *PFORMATEX)(PWCHAR, FMIFS_MEDIA_FLAG, PWCHAR, PWCHAR, BOOLEAN, ULONG, PFMIFSCALLBACK);
typedef NTSTATUS (NTAPI *PNTDEVICEIOCONTROLFILE)(HANDLE, HANDLE, PIO_APC_ROUTINE, PVOID, PIO_STATUS_BLOCK, ULONG,
                                                 PVOID, ULONG, PVOID, ULONG);

typedef enum _HOLDER
{
    HoldVolumeData,
    HoldFile,
    HoldVolumeAttributes,
} HOLDER;

typedef enum _DISK_FAULT
{
    FaultNone,
    FaultUpdateRefused,
    FaultUpdateUnsupported,
    FaultNoPartition,
    FaultShortReply,
} DISK_FAULT;

static PFORMATEX pFormatEx;
static CALLBACKCOMMAND Commands[MAX_COMMANDS];
static ULONG CommandCount;
static ULONG InUseCount;
static ULONG DoneCount;
static BOOLEAN DoneSuccess;
static PNTDEVICEIOCONTROLFILE pNtDeviceIoControlFile;
static DISK_FAULT DiskFault;
static ULONG FaultCount;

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

static NTSTATUS NTAPI
FaultyDeviceIoControlFile(
    _In_ HANDLE File,
    _In_opt_ HANDLE Event,
    _In_opt_ PIO_APC_ROUTINE ApcRoutine,
    _In_opt_ PVOID ApcContext,
    _Out_ PIO_STATUS_BLOCK Iosb,
    _In_ ULONG Code,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_opt_ PVOID Output,
    _In_ ULONG OutputLength)
{
    NTSTATUS Status;

    if ((DiskFault == FaultUpdateRefused || DiskFault == FaultUpdateUnsupported || DiskFault == FaultNoPartition) &&
        (Code == IOCTL_DISK_SET_PARTITION_INFO || Code == IOCTL_DISK_SET_PARTITION_INFO_EX))
    {
        FaultCount++;
        Iosb->Status = DiskFault == FaultUpdateRefused ? STATUS_IO_DEVICE_ERROR : STATUS_INVALID_DEVICE_REQUEST;
        Iosb->Information = 0;
        return Iosb->Status;
    }

    Status = pNtDeviceIoControlFile(File, Event, ApcRoutine, ApcContext, Iosb, Code, Input, InputLength, Output,
                                    OutputLength);
    if (NT_SUCCESS(Status) && Code == IOCTL_DISK_GET_PARTITION_INFO_EX)
    {
        if (DiskFault == FaultNoPartition)
        {
            FaultCount++;
            ((PPARTITION_INFORMATION_EX)Output)->StartingOffset.QuadPart = 0;
        }
        else if (DiskFault == FaultShortReply)
        {
            FaultCount++;
            Iosb->Information = sizeof(PARTITION_STYLE);
        }
    }
    return Status;
}

static WCHAR
GetScratchVolume(VOID)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Label[MAX_PATH + 1];
    WCHAR Letter;
    WCHAR Found = UNICODE_NULL;
    char **Argv;

    if (winetest_get_mainargs(&Argv) < 3 || Argv[2][0] == ANSI_NULL || strcmp(Argv[2] + 1, ":") != 0)
        return UNICODE_NULL;

    for (Letter = L'A'; Letter <= L'Z'; Letter++)
    {
        Root[0] = Letter;
        if (GetDriveTypeW(Root) != DRIVE_FIXED)
            continue;
        if (!GetVolumeInformationW(Root, Label, ARRAYSIZE(Label), NULL, NULL, NULL, NULL, 0))
            continue;
        if (_wcsicmp(Label, SCRATCH_LABEL) != 0 && _wcsicmp(Label, FORMAT_LABEL) != 0)
            continue;
        if (Found != UNICODE_NULL)
            return UNICODE_NULL;
        Found = Letter;
    }
    return Found == (WCHAR)Argv[2][0] ? Found : UNICODE_NULL;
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
    WCHAR NewFileSystem[MAX_PATH + 1];
    PARTITION_INFORMATION_EX Before;
    BOOL Ret;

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

    Ret = GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, NewFileSystem, ARRAYSIZE(NewFileSystem));
    ok(Ret, "%ls: GetVolumeInformation failed, error %lu\n", FileSystem, GetLastError());
    if (Ret)
        ok(wcscmp(NewFileSystem, FileSystem) == 0, "%ls: file system is %ls\n", FileSystem, NewFileSystem);
    CheckPartitionType(Device, FileSystem, &Before, Expected);
}

static BOOL
ReadBootSector(
    _In_ PCWSTR Device,
    _Out_writes_bytes_(512) PBYTE Sector)
{
    HANDLE Volume;
    DWORD Read = 0;
    BOOL Ret;

    Volume = CreateFileW(Device, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "CreateFile(%ls) failed, error %lu\n", Device, GetLastError());
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = ReadFile(Volume, Sector, 512, &Read, NULL);
    ok(Ret && Read == 512, "read %lu bytes of the boot sector, error %lu\n", Read, GetLastError());
    CloseHandle(Volume);
    return Ret && Read == 512;
}

static VOID
SmallVolumeRefusesFat32(
    _In_ WCHAR Letter)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Device[] = L"\\\\.\\?:";
    WCHAR Format[] = L"FAT32";
    WCHAR FileSystem[MAX_PATH + 1];
    BYTE OldSector[512];
    BYTE NewSector[512];
    PARTITION_INFORMATION_EX Before;
    BOOL Ret;

    Root[0] = Letter;
    Device[4] = Letter;
    if (!GetPartitionInfo(Device, L"Small FAT32", &Before) || !ReadBootSector(Device, OldSector))
        return;

    CommandCount = 0;
    InUseCount = 0;
    DoneCount = 0;
    DoneSuccess = TRUE;
    pFormatEx(Root, FMIFS_HARDDISK, Format, FORMAT_LABEL, TRUE, 0, FormatCallback);
    ok(DoneCount == 1, "Small FAT32: DONE was reported %lu times\n", DoneCount);
    if (InUseCount != 0)
    {
        skip("Small FAT32: another program has the scratch volume open\n");
        return;
    }
    ok(DoneSuccess == FALSE, "Small FAT32: FormatEx reported success\n");

    Ret = GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem));
    ok(Ret, "Small FAT32: GetVolumeInformation failed, error %lu\n", GetLastError());
    if (Ret)
        ok(wcscmp(FileSystem, L"FAT") == 0, "Small FAT32: file system is %ls\n", FileSystem);
    if (ReadBootSector(Device, NewSector))
        ok(memcmp(OldSector, NewSector, sizeof(OldSector)) == 0, "Small FAT32: the boot sector changed\n");
    CheckPartitionType(Device, L"Small FAT32", &Before, Before.Mbr.PartitionType);
}

static VOID
FormatWithDiskFault(
    _In_ WCHAR Letter,
    _In_ DISK_FAULT Fault,
    _In_ PCWSTR What)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Device[] = L"\\\\.\\?:";
    WCHAR Format[] = L"FAT32";
    WCHAR FileSystem[MAX_PATH + 1];
    PARTITION_INFORMATION_EX Before;
    BOOLEAN IsMbr;
    BOOL Ret;

    Root[0] = Letter;
    Device[4] = Letter;
    if (!GetPartitionInfo(Device, What, &Before))
        return;
    IsMbr = Before.PartitionStyle == PARTITION_STYLE_MBR;
    if (Fault == FaultUpdateRefused && !IsMbr)
        return; /* Windows also sends the MBR type to a GPT disk, LiberNT does not */

    CommandCount = 0;
    InUseCount = 0;
    DoneCount = 0;
    DoneSuccess = FALSE;
    FaultCount = 0;
    DiskFault = Fault;
    pFormatEx(Root, FMIFS_HARDDISK, Format, FORMAT_LABEL, TRUE, 0, FormatCallback);
    DiskFault = FaultNone;
    ok(DoneCount == 1, "%ls: DONE was reported %lu times\n", What, DoneCount);
    if (InUseCount != 0)
    {
        skip("%ls: another program has the scratch volume open\n", What);
        return;
    }
    if (IsMbr)
        ok(FaultCount != 0, "%ls: the disk was not asked\n", What);
    ok(DoneSuccess == (Fault != FaultUpdateRefused), "%ls: FormatEx reported %d\n", What, DoneSuccess);

    Ret = GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem));
    ok(Ret, "%ls: GetVolumeInformation failed, error %lu\n", What, GetLastError());
    if (Ret)
        ok(wcscmp(FileSystem, Format) == 0, "%ls: file system is %ls\n", What, FileSystem);
    CheckPartitionType(Device, What, &Before,
                       Fault == FaultShortReply ? PARTITION_FAT32_XINT13 : Before.Mbr.PartitionType);
}

static BOOL
StartTool(
    _In_ PCWSTR What,
    _In_ PCWSTR Tool,
    _In_ PCWSTR Arguments,
    _In_ HANDLE Input,
    _Out_ PHANDLE ToolProcess)
{
    WCHAR System[MAX_PATH];
    WCHAR Command[MAX_PATH * 3];
    SECURITY_ATTRIBUTES Attributes;
    STARTUPINFOW Startup;
    PROCESS_INFORMATION Process;
    HANDLE Sink;
    BOOL Ret;
    int Length;

    Length = GetSystemDirectoryW(System, ARRAYSIZE(System));
    ok(Length > 0 && Length < ARRAYSIZE(System), "%ls: GetSystemDirectory returned %d\n", What, Length);
    if (Length <= 0 || Length >= ARRAYSIZE(System))
        return FALSE;

    Attributes.nLength = sizeof(Attributes);
    Attributes.lpSecurityDescriptor = NULL;
    Attributes.bInheritHandle = TRUE;
    Sink = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Attributes, OPEN_EXISTING, 0, NULL);
    ok(Sink != INVALID_HANDLE_VALUE, "%ls: CreateFile(NUL) failed, error %lu\n", What, GetLastError());
    if (Sink == INVALID_HANDLE_VALUE)
        return FALSE;

    swprintf(Command, ARRAYSIZE(Command), L"\"%ls\\%ls\"%ls", System, Tool, Arguments);
    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = Input;
    Startup.hStdOutput = Sink;
    Startup.hStdError = Sink;
    Ret = CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Ret, "%ls: CreateProcess failed, error %lu\n", What, GetLastError());
    CloseHandle(Sink);
    if (!Ret)
        return FALSE;
    CloseHandle(Process.hThread);
    *ToolProcess = Process.hProcess;
    return TRUE;
}

static BOOL
WaitForTool(
    _In_ PCWSTR What,
    _In_ HANDLE ToolProcess,
    _In_ DWORD Timeout)
{
    DWORD Wait;

    if (WaitForSingleObject(ToolProcess, Timeout) == WAIT_OBJECT_0)
        return TRUE;
    TerminateProcess(ToolProcess, 1);
    Wait = WaitForSingleObject(ToolProcess, TOOL_TIMEOUT);
    ok(Wait == WAIT_OBJECT_0, "%ls: the tool is still running, wait returned %lu\n", What, Wait);
    return FALSE;
}

static VOID
TimeoutEndsDiskpart(VOID)
{
    SECURITY_ATTRIBUTES Attributes;
    HANDLE Read;
    HANDLE Write;
    HANDLE Diskpart;
    DWORD Exit = STILL_ACTIVE;
    BOOL Ret;

    Attributes.nLength = sizeof(Attributes);
    Attributes.lpSecurityDescriptor = NULL;
    Attributes.bInheritHandle = TRUE;
    Ret = CreatePipe(&Read, &Write, &Attributes, 0);
    ok(Ret, "CreatePipe failed, error %lu\n", GetLastError());
    if (!Ret)
        return;

    /* Diskpart waits for a command that never comes */
    if (StartTool(L"Timeout", L"diskpart.exe", L"", Read, &Diskpart))
    {
        ok(!WaitForTool(L"Timeout", Diskpart, 0), "Timeout: diskpart ended by itself\n");
        ok(GetExitCodeProcess(Diskpart, &Exit) && Exit == 1, "Timeout: diskpart exit code is %lu\n", Exit);
        CloseHandle(Diskpart);
    }
    CloseHandle(Read);
    CloseHandle(Write);
}

/* Returns FALSE after a timeout: a service may still be formatting, so the caller must stop */
static BOOL
FinishTool(
    _In_ WCHAR Letter,
    _In_ PCWSTR What,
    _In_ HANDLE ToolProcess,
    _In_ const PARTITION_INFORMATION_EX *Before,
    _In_ PCWSTR FileSystem,
    _In_ BYTE Expected)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Device[] = L"\\\\.\\?:";
    WCHAR NewFileSystem[MAX_PATH + 1];
    DWORD Exit;
    BOOL Ret;

    Root[0] = Letter;
    Device[4] = Letter;
    Ret = WaitForTool(What, ToolProcess, TOOL_TIMEOUT);
    ok(Ret, "%ls: the tool did not end in time\n", What);
    if (!Ret)
    {
        CloseHandle(ToolProcess);
        return FALSE;
    }
    Ret = GetExitCodeProcess(ToolProcess, &Exit);
    ok(Ret, "%ls: GetExitCodeProcess failed, error %lu\n", What, GetLastError());
    CloseHandle(ToolProcess);
    if (!Ret)
        return TRUE;
    ok(Exit == 0, "%ls: the tool exited with %lu\n", What, Exit);
    if (Exit != 0)
        return TRUE;

    Ret = GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, NewFileSystem, ARRAYSIZE(NewFileSystem));
    ok(Ret, "%ls: GetVolumeInformation failed, error %lu\n", What, GetLastError());
    if (!Ret)
        return TRUE;
    ok(wcscmp(NewFileSystem, FileSystem) == 0, "%ls: file system is %ls\n", What, NewFileSystem);

    CheckPartitionType(Device, What, Before, Expected);
    return TRUE;
}

static BOOL
DiskpartSetsPartitionType(
    _In_ WCHAR Letter,
    _In_ BOOL NameFileSystem,
    _In_ PCWSTR FileSystem,
    _In_ PCWSTR Result,
    _In_ BYTE Expected)
{
    WCHAR Device[] = L"\\\\.\\?:";
    WCHAR What[32];
    WCHAR Temp[MAX_PATH + 1];
    WCHAR Script[MAX_PATH];
    WCHAR Arguments[MAX_PATH + 8];
    CHAR Text[128];
    PARTITION_INFORMATION_EX Before;
    HANDLE File;
    HANDLE Diskpart;
    DWORD Written = 0;
    BOOL Ret;
    int Length;

    Device[4] = Letter;
    _snwprintf(What, ARRAYSIZE(What) - 1, L"diskpart %ls%ls", NameFileSystem ? L"" : L"default ", FileSystem);
    What[ARRAYSIZE(What) - 1] = UNICODE_NULL;

    if (!GetPartitionInfo(Device, What, &Before))
        return TRUE;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    ok(Length > 0 && Length < ARRAYSIZE(Temp), "%ls: GetTempPath returned %d\n", What, Length);
    if (Length <= 0 || Length >= ARRAYSIZE(Temp))
        return TRUE;
    Ret = GetTempFileNameW(Temp, L"fmt", 0, Script) != 0;
    ok(Ret, "%ls: GetTempFileName(%ls) failed, error %lu\n", What, Temp, GetLastError());
    if (!Ret)
        return TRUE;

    Length = sprintf(Text, "select volume %c\r\nformat %ls%ls quick override label=%ls\r\n", (CHAR)Letter,
                     NameFileSystem ? L"fs=" : L"", NameFileSystem ? FileSystem : L"", FORMAT_LABEL);
    File = CreateFileW(Script, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: CreateFile(%ls) failed, error %lu\n", What, Script, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Script);
        return TRUE;
    }
    Ret = WriteFile(File, Text, Length, &Written, NULL);
    ok(Ret && Written == Length, "%ls: wrote %lu of %d bytes, error %lu\n", What, Written, Length, GetLastError());
    CloseHandle(File);
    if (!Ret || Written != Length)
    {
        DeleteFileW(Script);
        return TRUE;
    }

    swprintf(Arguments, ARRAYSIZE(Arguments), L" /s \"%ls\"", Script);
    Ret = TRUE;
    if (StartTool(What, L"diskpart.exe", Arguments, GetStdHandle(STD_INPUT_HANDLE), &Diskpart))
        Ret = FinishTool(Letter, What, Diskpart, &Before, Result, Expected);
    DeleteFileW(Script);
    return Ret;
}

static BOOL
FormatComSetsPartitionType(
    _In_ WCHAR Letter,
    _In_ PCWSTR FileSystem,
    _In_ PCWSTR Result,
    _In_ BYTE Expected)
{
    static const CHAR Answers[] = "LNTFMTNTFS\r\nY\r\n";
    WCHAR Device[] = L"\\\\.\\?:";
    WCHAR What[32];
    WCHAR Arguments[64];
    SECURITY_ATTRIBUTES Attributes;
    PARTITION_INFORMATION_EX Before;
    HANDLE Read;
    HANDLE Write;
    HANDLE Format;
    DWORD Written = 0;
    BOOL Ret;

    Device[4] = Letter;
    _snwprintf(What, ARRAYSIZE(What) - 1, L"format.com default %ls", FileSystem);
    What[ARRAYSIZE(What) - 1] = UNICODE_NULL;
    if (!GetPartitionInfo(Device, What, &Before))
        return TRUE;

    Attributes.nLength = sizeof(Attributes);
    Attributes.lpSecurityDescriptor = NULL;
    Attributes.bInheritHandle = TRUE;
    Ret = CreatePipe(&Read, &Write, &Attributes, 0);
    ok(Ret, "%ls: CreatePipe failed, error %lu\n", What, GetLastError());
    if (!Ret)
        return TRUE;
    Ret = WriteFile(Write, Answers, sizeof(Answers) - 1, &Written, NULL);
    ok(Ret && Written == sizeof(Answers) - 1, "%ls: wrote %lu bytes, error %lu\n", What, Written, GetLastError());

    swprintf(Arguments, ARRAYSIZE(Arguments), L" %c: /Q /X /Y /V:%ls", Letter, FORMAT_LABEL);
    Ret = TRUE;
    if (StartTool(What, L"format.com", Arguments, Read, &Format))
        Ret = FinishTool(Letter, What, Format, &Before, Result, Expected);
    CloseHandle(Read);
    CloseHandle(Write);
    return Ret;
}

static BOOL
EraseFileSystem(
    _In_ WCHAR Letter)
{
    static const BYTE Zeros[65536];
    WCHAR Root[] = L"?:\\";
    WCHAR Device[] = L"\\\\.\\?:";
    HANDLE Volume;
    DWORD Bytes = 0;
    BOOL Ret;

    Root[0] = Letter;
    Device[4] = Letter;
    Volume = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "Erase: CreateFile failed, error %lu\n", GetLastError());
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;
    if (!DeviceIoControl(Volume, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &Bytes, NULL))
    {
        skip("Erase: another program has the scratch volume open\n");
        CloseHandle(Volume);
        return FALSE;
    }
    Ret = WriteFile(Volume, Zeros, sizeof(Zeros), &Bytes, NULL);
    ok(Ret && Bytes == sizeof(Zeros), "Erase: wrote %lu bytes, error %lu\n", Bytes, GetLastError());
    ok(DeviceIoControl(Volume, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Bytes, NULL),
       "Erase: FSCTL_DISMOUNT_VOLUME failed, error %lu\n", GetLastError());
    CloseHandle(Volume);

    Ret = GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, NULL, 0);
    ok(!Ret, "Erase: the volume still has a file system\n");
    return !Ret;
}

START_TEST(FormatEx)
{
    HMODULE Module;
    HMODULE Caller;
    HMODULE KernelBase;
    ULONG_PTR Original;
    WCHAR Device[] = L"\\\\.\\?:";
    PARTITION_INFORMATION_EX Info;
    PCWSTR Default = L"FAT32";
    BYTE DefaultType = PARTITION_FAT32_XINT13;
    BOOL HaveInfo;
    WCHAR Letter;

    Letter = GetScratchVolume();
    if (Letter == UNICODE_NULL)
    {
        skip("Pass the drive letter of the only fixed volume labelled %ls or %ls, for example FormatEx T:\n",
             SCRATCH_LABEL, FORMAT_LABEL);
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

    Device[4] = Letter;
    HaveInfo = GetPartitionInfo(Device, L"Scratch volume", &Info);
    if (HaveInfo && Info.PartitionLength.QuadPart < SMALL_VOLUME)
    {
        FormatSetsPartitionType(Letter, L"FAT", PARTITION_XINT13);
        SmallVolumeRefusesFat32(Letter);
        FreeLibrary(Module);
        return;
    }
    if (HaveInfo && Info.PartitionLength.QuadPart < DEFAULT_FAT32_VOLUME)
    {
        Default = L"NTFS";
        DefaultType = PARTITION_IFS;
    }

    FormatHeld(Letter, HoldVolumeData);
    FormatHeld(Letter, HoldFile);
    FormatHeld(Letter, HoldVolumeAttributes);
    FormatSetsPartitionType(Letter, L"FAT32", PARTITION_FAT32_XINT13);
    FormatSetsPartitionType(Letter, L"FAT", PARTITION_XINT13);
    FormatHeld(Letter, HoldVolumeData);
    FormatHeld(Letter, HoldFile);
    FormatSetsPartitionType(Letter, L"NTFS", PARTITION_IFS);
    TimeoutEndsDiskpart();
    if (!DiskpartSetsPartitionType(Letter, TRUE, L"FAT32", L"FAT32", PARTITION_FAT32_XINT13) ||
        !DiskpartSetsPartitionType(Letter, FALSE, L"FAT32", Default, DefaultType) ||
        !DiskpartSetsPartitionType(Letter, TRUE, L"FAT32", L"FAT32", PARTITION_FAT32_XINT13) ||
        !FormatComSetsPartitionType(Letter, L"FAT32", Default, DefaultType) ||
        !DiskpartSetsPartitionType(Letter, TRUE, L"NTFS", L"NTFS", PARTITION_IFS))
    {
        return;
    }
    if (EraseFileSystem(Letter) && !DiskpartSetsPartitionType(Letter, FALSE, L"NTFS", L"NTFS", PARTITION_IFS))
        return;
    if (EraseFileSystem(Letter) && !FormatComSetsPartitionType(Letter, L"NTFS", L"NTFS", PARTITION_IFS))
        return;

    /* Windows sends the disk requests from ifsutil.dll */
    Caller = GetModuleHandleW(L"ifsutil.dll");
    if (Caller == NULL)
        Caller = Module;
    KernelBase = GetModuleHandleW(L"kernelbase.dll");
    pNtDeviceIoControlFile = NtDeviceIoControlFile;
    if (RedirectIat(Caller, "ntdll.dll", "NtDeviceIoControlFile", (ULONG_PTR)FaultyDeviceIoControlFile, &Original) &&
        RedirectIat(KernelBase, "ntdll.dll", "NtDeviceIoControlFile", (ULONG_PTR)FaultyDeviceIoControlFile, &Original))
    {
        FormatWithDiskFault(Letter, FaultUpdateRefused, L"Refused update");
        FormatWithDiskFault(Letter, FaultUpdateUnsupported, L"Unsupported update");
        FormatWithDiskFault(Letter, FaultNoPartition, L"No partition");
        FormatWithDiskFault(Letter, FaultShortReply, L"Short reply");
        RestoreIat(KernelBase, "ntdll.dll", "NtDeviceIoControlFile", Original);
    }
    RestoreIat(Caller, "ntdll.dll", "NtDeviceIoControlFile", (ULONG_PTR)pNtDeviceIoControlFile);

    FreeLibrary(Module);
}
