/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test bcdedit against an offline boot configuration data store
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winreg.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <stdio.h>
#include <string.h>

#define OUTPUT_SIZE     (64 * 1024)
#define ENTRY           L"{11111111-2222-3333-4444-555555555555}"
#define ENTRY_A         "{11111111-2222-3333-4444-555555555555}"
#define SECTOR          L"{11111111-2222-3333-4444-666666666666}"
#define SECTOR_A        "{11111111-2222-3333-4444-666666666666}"
#define STARTUP         L"{11111111-2222-3333-4444-777777777777}"
#define STARTUP_A       "{11111111-2222-3333-4444-777777777777}"
#define ISO_PATH        L"\\peak\\setup\\LiberNT.iso"
#define DONE            "The operation completed successfully.\n"
#define RUN_HELP        "Run \"bcdedit /?\" for command line assistance.\n"

static WCHAR Store[MAX_PATH];
static WCHAR Bcdedit[MAX_PATH];
static char Output[OUTPUT_SIZE];
static char Expected[OUTPUT_SIZE];
static char CopyId[39];

static DWORD
Run(
    _In_ PCWSTR Format,
    ...)
{
    WCHAR Command[2048];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Read, Write;
    DWORD Total = 0, Count, Exit = MAXDWORD, Length, i, j;
    va_list Args;

    Length = (DWORD)_snwprintf(Command, ARRAYSIZE(Command), L"\"%s\" ", Bcdedit);
    va_start(Args, Format);
    _vsnwprintf(Command + Length, ARRAYSIZE(Command) - Length, Format, Args);
    va_end(Args);
    Command[ARRAYSIZE(Command) - 1] = UNICODE_NULL;
    Output[0] = ANSI_NULL;

    if (!CreatePipe(&Read, &Write, &Attributes, 0))
        return MAXDWORD;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (!CreateProcessW(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return MAXDWORD;
    }
    CloseHandle(Write);
    while (Total + 1 < OUTPUT_SIZE && ReadFile(Read, Output + Total, OUTPUT_SIZE - 1 - Total, &Count, NULL) && Count)
        Total += Count;
    Output[Total] = ANSI_NULL;
    CloseHandle(Read);
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Exit);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    for (i = 0, j = 0; Output[i]; i++)
    {
        if (Output[i] != '\r')
            Output[j++] = Output[i];
    }
    Output[j] = ANSI_NULL;
    return Exit;
}

#define ok_output(expected) ok(strcmp(Output, expected) == 0, "Output:\n%s\nExpected:\n%s\n", Output, expected)
#define ok_contains(expected) ok(strstr(Output, expected) != NULL, "Output:\n%s\nMissing: %s\n", Output, expected)

static VOID
DeleteStore(VOID)
{
    WCHAR Log[MAX_PATH];

    DeleteFileW(Store);
    _snwprintf(Log, ARRAYSIZE(Log), L"%s.LOG1", Store);
    DeleteFileW(Log);
    _snwprintf(Log, ARRAYSIZE(Log), L"%s.LOG2", Store);
    DeleteFileW(Log);
}

static BOOL
QueryVolumeC(
    _Out_ PARTITION_INFORMATION_EX* Partition,
    _Out_ PULONG Signature,
    _Out_ GUID* DiskId)
{
    BYTE Buffer[FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry[128])];
    PDRIVE_LAYOUT_INFORMATION_EX Layout = (PDRIVE_LAYOUT_INFORMATION_EX)Buffer;
    STORAGE_DEVICE_NUMBER Number;
    WCHAR Disk[64];
    HANDLE Handle;
    DWORD Bytes;
    BOOL Ok;

    Handle = CreateFileW(L"\\\\.\\C:", 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = DeviceIoControl(Handle, IOCTL_DISK_GET_PARTITION_INFO_EX, NULL, 0, Partition, sizeof(*Partition), &Bytes,
                         NULL) &&
         DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Bytes, NULL);
    CloseHandle(Handle);
    if (!Ok)
        return FALSE;
    _snwprintf(Disk, ARRAYSIZE(Disk), L"\\\\.\\PhysicalDrive%lu", Number.DeviceNumber);
    Handle = CreateFileW(Disk, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = DeviceIoControl(Handle, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, Layout, sizeof(Buffer), &Bytes, NULL);
    CloseHandle(Handle);
    if (!Ok)
        return FALSE;
    *Signature = Layout->Mbr.Signature;
    *DiskId = Layout->Gpt.DiskId;
    return Partition->PartitionStyle == PARTITION_STYLE_MBR || Partition->PartitionStyle == PARTITION_STYLE_GPT;
}

static VOID
PutUlong(
    _Out_writes_bytes_(4) PBYTE Data,
    _In_ ULONG Value)
{
    memcpy(Data, &Value, sizeof(Value));
}

static DWORD
BuildPartitionDevice(
    _Out_writes_bytes_(0x48) PBYTE Device,
    _In_ const PARTITION_INFORMATION_EX* Partition,
    _In_ ULONG Signature,
    _In_ const GUID* DiskId)
{
    memset(Device, 0, 0x48);
    PutUlong(Device + 0x00, 6);
    PutUlong(Device + 0x08, 0x48);
    if (Partition->PartitionStyle == PARTITION_STYLE_MBR)
    {
        memcpy(Device + 0x10, &Partition->StartingOffset, sizeof(LARGE_INTEGER));
        PutUlong(Device + 0x24, 1);
        PutUlong(Device + 0x28, Signature);
    }
    else
    {
        memcpy(Device + 0x10, &Partition->Gpt.PartitionId, sizeof(GUID));
        memcpy(Device + 0x28, DiskId, sizeof(GUID));
    }
    return 0x48;
}

static DWORD
QueryFirmwareModified(VOID)
{
    DWORD Value = 0, Size = sizeof(Value);
    HKEY Hive;
    LONG Error;

    Error = RegLoadAppKeyW(Store, &Hive, KEY_READ, REG_PROCESS_APPKEY, 0);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegGetValueW(Hive, L"Description", L"FirmwareModified", RRF_RT_REG_DWORD, NULL, &Value, &Size);
    RegCloseKey(Hive);
    return Error == ERROR_SUCCESS ? Value : Error;
}

static VOID
CheckStoredDevices(VOID)
{
    static const BYTE RamdiskOptions[16] =
    {
        0xe0, 0x34, 0x55, 0xae, 0x24, 0xa9, 0x6c, 0x46, 0xb8, 0x36, 0x75, 0x85, 0x39, 0xa3, 0xee, 0x3a
    };
    PARTITION_INFORMATION_EX Partition;
    BYTE Expected[0x100], Stored[0x100], Parent[0x48];
    ULONG Signature = 0;
    GUID DiskId;
    DWORD Size, ExpectedSize, PathBytes = sizeof(ISO_PATH);
    HKEY Hive;
    LONG Error;

    if (!QueryVolumeC(&Partition, &Signature, &DiskId))
    {
        skip("C: has no partition information\n");
        return;
    }
    BuildPartitionDevice(Parent, &Partition, Signature, &DiskId);

    memset(Expected, 0, sizeof(Expected));
    memcpy(Expected, RamdiskOptions, sizeof(RamdiskOptions));
    ExpectedSize = 0x10 + 0x28 + 0x0c + 0x48 + PathBytes;
    PutUlong(Expected + 0x10, 0);
    PutUlong(Expected + 0x14, 1);
    PutUlong(Expected + 0x18, ExpectedSize - 0x10);
    PutUlong(Expected + 0x20, 3);
    PutUlong(Expected + 0x38, 1);
    PutUlong(Expected + 0x3c, 0x0c + 0x48 + PathBytes);
    PutUlong(Expected + 0x40, 5);
    memcpy(Expected + 0x44, Parent, sizeof(Parent));
    memcpy(Expected + 0x44 + sizeof(Parent), ISO_PATH, PathBytes);
    ok_long(ExpectedSize, 0xbc);

    Error = RegLoadAppKeyW(Store, &Hive, KEY_READ, REG_PROCESS_APPKEY, 0);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;

    Size = sizeof(Stored);
    Error = RegGetValueW(Hive, L"Objects\\" ENTRY L"\\Elements\\21000001", L"Element", RRF_RT_REG_BINARY, NULL,
                         Stored, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok_long(Size, ExpectedSize);
    ok(Size == ExpectedSize && memcmp(Stored, Expected, ExpectedSize) == 0, "osdevice blob differs\n");

    Size = sizeof(Stored);
    Error = RegGetValueW(Hive, L"Objects\\" ENTRY L"\\Elements\\11000001", L"Element", RRF_RT_REG_BINARY, NULL,
                         Stored, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok(Size == ExpectedSize && memcmp(Stored, Expected, ExpectedSize) == 0, "device blob differs\n");

    memset(Expected, 0, sizeof(Expected));
    memcpy(Expected + 0x10, Parent, sizeof(Parent));
    Size = sizeof(Stored);
    Error = RegGetValueW(Hive, L"Objects\\{9dea862c-5cdd-4e70-acc1-f32b344d4795}\\Elements\\11000001", L"Element",
                         RRF_RT_REG_BINARY, NULL, Stored, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok_long(Size, 0x58);
    ok(Size == 0x58 && memcmp(Stored, Expected, 0x58) == 0, "partition blob differs\n");

    Size = sizeof(Stored);
    Error = RegGetValueW(Hive, L"Objects\\{9dea862c-5cdd-4e70-acc1-f32b344d4795}\\Elements\\25000004", L"Element",
                         RRF_RT_REG_BINARY, NULL, Stored, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok_long(Size, 8);
    ok_long(Stored[0], 5);

    Size = sizeof(Stored);
    Error = RegGetValueW(Hive, L"Objects\\{9dea862c-5cdd-4e70-acc1-f32b344d4795}\\Elements\\24000002", L"Element",
                         RRF_RT_REG_MULTI_SZ, NULL, Stored, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok(Size == sizeof(ENTRY) + sizeof(WCHAR) && memcmp(Stored, ENTRY, sizeof(ENTRY)) == 0, "bootsequence differs\n");

    Size = sizeof(Signature);
    Error = RegGetValueW(Hive, L"Objects\\{ae5534e0-a924-466c-b836-758539a3ee3a}\\Description", L"Type",
                         RRF_RT_REG_DWORD, NULL, &Signature, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok_long(Signature, 0x30000000);
    RegCloseKey(Hive);
}

static VOID
TestStoreCommands(VOID)
{
    DeleteStore();
    ok_long(Run(L"/createstore \"%s\"", Store), 0);
    ok_output(DONE);
    ok_long(QueryFirmwareModified(), ERROR_FILE_NOT_FOUND);
    ok_long(Run(L"/createstore \"%s\"", Store), 1);
    ok_output("The store creation operation has failed.\nCannot create a file when that file already exists.\n");
    ok_long(Run(L"/store \"%s\" /enum all", Store), 0);
    ok_output("There are no matching objects or the store is empty.\n");
    ok_long(Run(L"/store \"%s\" /enum", Store), 0);
    ok_output("There are no matching objects or the store is empty.\n");
    ok_long(Run(L"/store \"%s.missing\" /enum", Store), 1);
    ok_output("The boot configuration data store could not be opened.\nThe system cannot find the file specified.\n");
    ok_long(Run(L"/store"), 1);
    ok_output("The specified store parameter is not valid.\nRun bcdedit /? for command line assistance.\n");
    ok_long(Run(L"/store \"%s\" /bogus", Store), 1);
    ok_output("An unknown command was specified.\n" RUN_HELP);
}

static VOID
TestRamdiskEntry(VOID)
{
    ok_long(Run(L"/store \"%s\" /create {bootmgr} /d \"Windows Boot Manager\"", Store), 0);
    ok_output("The entry {bootmgr} was successfully created.\n");
    ok_long(Run(L"/store \"%s\" /create {bootmgr} /d \"Again\"", Store), 1);
    ok_output("An error occurred while attempting the specified create operation.\n"
              "The specified entry already exists.\nCannot create a file when that file already exists.\n");
    ok_long(Run(L"/store \"%s\" /set {bootmgr} device partition=C:", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /create " ENTRY L" /d \"LiberNT Setup\" /application osloader", Store), 0);
    ok_output("The entry " ENTRY_A " was successfully created.\n");
    ok_long(Run(L"/store \"%s\" /create {ramdiskoptions} /d \"Ramdisk Options\"", Store), 0);
    ok_output("The entry {ramdiskoptions} was successfully created.\n");
    ok_long(Run(L"/store \"%s\" /set {ramdiskoptions} ramdisksdidevice partition=C:", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set {ramdiskoptions} ramdisksdipath \\boot\\boot.sdi", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" device ramdisk=[C:]" ISO_PATH L",{ramdiskoptions}", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" osdevice ramdisk=[C:]" ISO_PATH L",{ramdiskoptions}", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" path \\EFI\\LiberNT\\Boot\\winload.efi", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" systemroot \\Windows", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" loadoptions \"RDRAMSIZE=64M KDWATCHDOG=0\"", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /displayorder " ENTRY L" /addlast", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /default " ENTRY, Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /timeout 5", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /bootsequence " ENTRY, Store), 0);
    ok_output(DONE);

    ok_long(Run(L"/store \"%s\" /enum all /v", Store), 0);
    ok_output("\nWindows Boot Manager\n"
              "--------------------\n"
              "identifier              {9dea862c-5cdd-4e70-acc1-f32b344d4795}\n"
              "device                  partition=C:\n"
              "description             Windows Boot Manager\n"
              "default                 " ENTRY_A "\n"
              "displayorder            " ENTRY_A "\n"
              "bootsequence            " ENTRY_A "\n"
              "timeout                 5\n"
              "\nWindows Boot Loader\n"
              "-------------------\n"
              "identifier              " ENTRY_A "\n"
              "device                  ramdisk=[C:]\\peak\\setup\\LiberNT.iso,{ae5534e0-a924-466c-b836-758539a3ee3a}\n"
              "path                    \\EFI\\LiberNT\\Boot\\winload.efi\n"
              "description             LiberNT Setup\n"
              "loadoptions             RDRAMSIZE=64M KDWATCHDOG=0\n"
              "osdevice                ramdisk=[C:]\\peak\\setup\\LiberNT.iso,{ae5534e0-a924-466c-b836-758539a3ee3a}\n"
              "systemroot              \\Windows\n"
              "\nSetup Ramdisk Options\n"
              "---------------------\n"
              "identifier              {ae5534e0-a924-466c-b836-758539a3ee3a}\n"
              "description             Ramdisk Options\n"
              "ramdisksdidevice        partition=C:\n"
              "ramdisksdipath          \\boot\\boot.sdi\n");

    ok_long(Run(L"/store \"%s\" /enum", Store), 0);
    ok_output("\nWindows Boot Manager\n"
              "--------------------\n"
              "identifier              {bootmgr}\n"
              "device                  partition=C:\n"
              "description             Windows Boot Manager\n"
              "default                 {default}\n"
              "displayorder            {default}\n"
              "bootsequence            {default}\n"
              "timeout                 5\n"
              "\nWindows Boot Loader\n"
              "-------------------\n"
              "identifier              {default}\n"
              "device                  ramdisk=[C:]\\peak\\setup\\LiberNT.iso,{ramdiskoptions}\n"
              "path                    \\EFI\\LiberNT\\Boot\\winload.efi\n"
              "description             LiberNT Setup\n"
              "loadoptions             RDRAMSIZE=64M KDWATCHDOG=0\n"
              "osdevice                ramdisk=[C:]\\peak\\setup\\LiberNT.iso,{ramdiskoptions}\n"
              "systemroot              \\Windows\n");

    ok_long(Run(L"/store \"%s\" /enum {ramdiskoptions}", Store), 0);
    ok_output("\nSetup Ramdisk Options\n"
              "---------------------\n"
              "identifier              {ramdiskoptions}\n"
              "description             Ramdisk Options\n"
              "ramdisksdidevice        partition=C:\n"
              "ramdisksdipath          \\boot\\boot.sdi\n");

    CheckStoredDevices();
    ok_long(QueryFirmwareModified(), 1);
}

static VOID
TestEntryCommands(VOID)
{
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" osdevice ramdisk=[boot]\\LiberNT.iso,{ramdiskoptions}", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" device boot", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " SECTOR L" device partition=C:", Store), 1);
    ok_output("An error occurred while attempting to reference the specified entry.\n"
              "The system cannot find the file specified.\n");
    ok_long(Run(L"/store \"%s\" /create " SECTOR L" /d \"Boot sector\" /application bootsector", Store), 0);
    ok_output("The entry " SECTOR_A " was successfully created.\n");
    ok_long(Run(L"/store \"%s\" /create " STARTUP L" /d \"Startup\" /application startup", Store), 0);
    ok_output("The entry " STARTUP_A " was successfully created.\n");
    ok_long(Run(L"/store \"%s\" /set " STARTUP L" device unknown", Store), 1);
    ok_output("The device is not valid as specified.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/store \"%s\" /set " SECTOR L" device partition=C", Store), 1);
    ok_output("The device is not valid as specified.\n" RUN_HELP "A device attached to the system is not functioning.\n");
    ok_long(Run(L"/store \"%s\" /set " SECTOR L" device partition=C:", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " SECTOR L" path \\bootsect.bin", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /create /d \"No application\"", Store), 1);
    ok_output("An error occurred while attempting the specified create operation.\nThe request is not supported.\n");
    ok_long(Run(L"/store \"%s\" /create {current} /d \"Current\"", Store), 1);
    ok_output("The specified entry identifier is not valid.\nThe parameter is incorrect.\n");

    ok_long(Run(L"/store \"%s\" /enum " ENTRY L" /v", Store), 0);
    ok_output("\nWindows Boot Loader\n"
              "-------------------\n"
              "identifier              " ENTRY_A "\n"
              "device                  boot\n"
              "path                    \\EFI\\LiberNT\\Boot\\winload.efi\n"
              "description             LiberNT Setup\n"
              "loadoptions             RDRAMSIZE=64M KDWATCHDOG=0\n"
              "osdevice                ramdisk=[boot]\\LiberNT.iso,{ae5534e0-a924-466c-b836-758539a3ee3a}\n"
              "systemroot              \\Windows\n");
    ok_long(Run(L"/store \"%s\" /enum " SECTOR L" /v", Store), 0);
    ok_output("\nReal-mode Boot Sector\n"
              "---------------------\n"
              "identifier              " SECTOR_A "\n"
              "device                  partition=C:\n"
              "path                    \\bootsect.bin\n"
              "description             Boot sector\n");
    ok_long(Run(L"/store \"%s\" /enum " STARTUP L" /v", Store), 0);
    ok_output("\nReal-mode Application (10400009)\n"
              "--------------------------------\n"
              "identifier              " STARTUP_A "\n"
              "description             Startup\n");

    ok_long(Run(L"/store \"%s\" /copy " ENTRY, Store), 1);
    ok_output("A description for the new entry must be specified.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/store \"%s\" /copy " ENTRY L" /d \"Copy of setup\"", Store), 0);
    ok(strncmp(Output, "The entry was successfully copied to {", 38) == 0 && strlen(Output) == 38 + 37 + 2,
       "Output:\n%s\n", Output);
    memcpy(CopyId, Output + 37, 38);
    CopyId[38] = ANSI_NULL;

    ok_long(Run(L"/store \"%s\" /deletevalue " ENTRY L" loadoptions", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /deletevalue " ENTRY L" loadoptions", Store), 1);
    ok_output("An error occurred while attempting to delete the specified data element.\nElement not found.\n");
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" nonsense 1", Store), 1);
    ok_output("The element data type specified is not recognized, or does not apply to the\n"
              "specified entry.\n" RUN_HELP "Element not found.\n");
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" path", Store), 1);
    ok_output("The set command specified is not valid.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/store \"%s\" /set {99999999-2222-3333-4444-555555555555} description x", Store), 1);
    ok_output("An error occurred while attempting to reference the specified entry.\n"
              "The system cannot find the file specified.\n");
    ok_long(Run(L"/store \"%s\" /enum {99999999-2222-3333-4444-555555555555}", Store), 0);
    ok_output("There are no matching objects or the store is empty.\n");
    ok_long(Run(L"/store \"%s\" /enum {current}", Store), 1);
    ok_output("The specified entry type is invalid.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/store \"%s\" /enum bogus", Store), 1);
    ok_output("The specified entry type is invalid.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" custom:15000077 abc", Store), 1);
    ok_output("The integer data is not valid as specified.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" custom:16000077 maybe", Store), 1);
    ok_output("The boolean data is not valid as specified.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/store \"%s\" /deletevalue " ENTRY, Store), 1);
    ok_output("An error occurred while attempting to reference the specified entry.\n"
              "The system cannot find the file specified.\n");
    ok_long(Run(L"/store \"%s\" /timeout abc", Store), 1);
    ok_output("The timeout value is not valid as specified.\n" RUN_HELP "The parameter is incorrect.\n");

    ok_long(Run(L"/store \"%s\" /set " ENTRY L" custom:12000099 hello", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" custom:25000099 7", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" nx OptIn", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" winpe on", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" inherit {bootloadersettings}", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /deletevalue " ENTRY L" osdevice", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /enum " ENTRY, Store), 0);
    ok_output("\nWindows Boot Loader\n"
              "-------------------\n"
              "identifier              {default}\n"
              "device                  boot\n"
              "path                    \\EFI\\LiberNT\\Boot\\winload.efi\n"
              "description             LiberNT Setup\n"
              "custom:12000099         hello\n"
              "inherit                 {bootloadersettings}\n"
              "systemroot              \\Windows\n"
              "nx                      OptIn\n"
              "custom:25000099         7\n"
              "winpe                   Yes\n");
}

static VOID
TestBootManagerLists(VOID)
{
    ok_long(Run(L"/store \"%s\" /displayorder " SECTOR L" /addfirst", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /displayorder " STARTUP L" /addlast", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /displayorder " ENTRY L" /remove", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /bootsequence " SECTOR L" /addfirst", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /bootsequence " ENTRY L" /addlast", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /enum {bootmgr} /v", Store), 0);
    _snprintf(Expected, sizeof(Expected),
              "\nWindows Boot Manager\n"
              "--------------------\n"
              "identifier              {9dea862c-5cdd-4e70-acc1-f32b344d4795}\n"
              "device                  partition=C:\n"
              "description             Windows Boot Manager\n"
              "default                 " ENTRY_A "\n"
              "displayorder            " SECTOR_A "\n"
              "                        %s\n"
              "                        " STARTUP_A "\n"
              "bootsequence            " SECTOR_A "\n"
              "                        " ENTRY_A "\n"
              "timeout                 5\n", CopyId);
    ok_output(Expected);

    ok_long(Run(L"/store \"%s\" /displayorder", Store), 0);
    ok_output("The entry list data is not valid as specified.\n" RUN_HELP DONE);

    ok_long(Run(L"/store \"%s\" /bootsequence " ENTRY L" /remove", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /set {bootmgr} bootsequence " ENTRY L" " STARTUP, Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /displayorder " ENTRY L" " SECTOR, Store), 0);
    ok_output(DONE);

    ok_long(Run(L"/store \"%s\" /delete {bootmgr}", Store), 1);
    ok_output("This entry cannot be deleted unless the /f switch is specified on the command\n"
              "line.  Run bcdedit /? for more information.\nAccess is denied.\n");
    ok_long(Run(L"/store \"%s\" /delete " STARTUP, Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /delete " STARTUP, Store), 1);
    ok_output("An error occurred while attempting to delete the specified entry.\n"
              "The system cannot find the file specified.\n");
    ok_long(Run(L"/store \"%s\" /set " ENTRY L" device ramdisk=[C:]\\x.iso", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /enum " ENTRY L" /v", Store), 0);
    ok_contains("\ndevice                  ramdisk=[C:]\\x.iso\n");
    ok_long(Run(L"/store \"%s\" /delete {default}", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /enum {bootmgr} /v", Store), 0);
    ok_output("\nWindows Boot Manager\n"
              "--------------------\n"
              "identifier              {9dea862c-5cdd-4e70-acc1-f32b344d4795}\n"
              "device                  partition=C:\n"
              "description             Windows Boot Manager\n"
              "displayorder            " SECTOR_A "\n"
              "timeout                 5\n");
    ok_long(Run(L"/store \"%s\" /displayorder " SECTOR L" /remove", Store), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /enum {bootmgr}", Store), 0);
    ok_output("\nWindows Boot Manager\n"
              "--------------------\n"
              "identifier              {bootmgr}\n"
              "device                  partition=C:\n"
              "description             Windows Boot Manager\n"
              "timeout                 5\n");
}

static VOID
TestSystemStoreCommands(VOID)
{
    WCHAR Saved[MAX_PATH];
    char Before[OUTPUT_SIZE];

    ok_long(Run(L"/store \"%s\" /export \"%s.saved\"", Store, Store), 1);
    ok_output("The store export command is invalid.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/store \"%s\" /import \"%s\"", Store, Store), 1);
    ok_output("The store import command is invalid.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/sysstore C: /store \"%s\"", Store), 1);
    ok_output("The set system store device command is invalid.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/export"), 1);
    ok_output("The store export command is invalid.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/import"), 1);
    ok_output("The store import command is invalid.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/sysstore"), 1);
    ok_output("The set system store device command is invalid.\n" RUN_HELP "The parameter is incorrect.\n");
    ok_long(Run(L"/sysstore Q:"), 1);
    ok_output("The set system store device command has failed.\nA device attached to the system is not functioning.\n");

    _snwprintf(Saved, ARRAYSIZE(Saved), L"%s.saved", Store);
    DeleteFileW(Saved);
    if (Run(L"/enum {bootmgr} /v") != 0)
    {
        skip("the system store cannot be opened: %s", Output);
        return;
    }
    strcpy(Before, Output);
    ok_long(Run(L"/export \"%s\"", Saved), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /enum {bootmgr} /v", Saved), 0);
    ok_output(Before);
    ok_long(Run(L"/import \"%s\"", Saved), 0);
    ok_output(DONE);
    ok_long(Run(L"/enum {bootmgr} /v"), 0);
    ok_output(Before);
    DeleteFileW(Saved);
    _snwprintf(Saved, ARRAYSIZE(Saved), L"%s.saved.LOG1", Store);
    DeleteFileW(Saved);
    _snwprintf(Saved, ARRAYSIZE(Saved), L"%s.saved.LOG2", Store);
    DeleteFileW(Saved);
}

static VOID
TestSwitchCommand(
    _In_ PCWSTR Command,
    _In_ PCSTR Element,
    _In_ BOOL SystemOnly,
    _In_ PCSTR Invalid)
{
    static const PCWSTR Arguments[] = { L"", ENTRY, ENTRY L" maybe", ENTRY L" on on", L"maybe", L"on " ENTRY, L"{unknown} on" };
    char Line[64];
    UINT i;

    trace("/%ls\n", Command);
    ok_long(Run(L"/store \"%s\" /%s " ENTRY L" on", Store, Command), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /enum " ENTRY, Store), 0);
    sprintf(Line, "\n%-23s Yes\n", Element);
    ok_contains(Line);

    ok_long(Run(L"/store \"%s\" /%s " ENTRY L" OFF", Store, Command), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /enum " ENTRY, Store), 0);
    sprintf(Line, "\n%-23s No\n", Element);
    ok_contains(Line);

    ok_long(Run(L"/store \"%s\" /%s " ENTRY L" yes", Store, Command), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /%s " ENTRY L" 0", Store, Command), 0);
    ok_output(DONE);
    ok_long(Run(L"/store \"%s\" /enum " ENTRY, Store), 0);
    ok_contains(Line);

    sprintf(Expected, "%s" RUN_HELP "The parameter is incorrect.\n", Invalid);
    for (i = 0; i < ARRAYSIZE(Arguments); i++)
    {
        ok_long(Run(L"/store \"%s\" /%s %s", Store, Command, Arguments[i]), 1);
        ok_output(Expected);
    }

    ok_long(Run(L"/store \"%s\" /%s " SECTOR L" on", Store, Command), SystemOnly ? 1 : 0);
    ok_output(SystemOnly ? "This command can only modify a Windows Boot Loader entry.\nThe parameter is incorrect.\n" : DONE);
    ok_long(Run(L"/store \"%s\" /%s " STARTUP L" on", Store, Command), 1);
    ok_output("An error occurred while attempting to access the specified entry.\nThe system cannot find the file specified.\n");

    /* Without an identifier the command changes the running system's entry, which this store does not hold */
    ok_long(Run(L"/store \"%s\" /%s on", Store, Command), 1);
    ok_output("An error occurred while attempting to access the specified entry.\nThe system cannot find the file specified.\n");
}

static VOID
TestCurrentEntry(VOID)
{
    BOOL Debug;

    ok_long(Run(L"/store \"%s\" /set debug on", Store), 1);
    ok_output("An error occurred while attempting to reference the specified entry.\nThe system cannot find the file specified.\n");
    ok_long(Run(L"/store \"%s\" /set {current} debug on", Store), 1);
    ok_output("An error occurred while attempting to reference the specified entry.\nThe system cannot find the file specified.\n");

    if (Run(L"/enum {current}") != 0)
    {
        skip("The running system has no entry in the system store\n");
        return;
    }
    Debug = strstr(Output, "\ndebug                   Yes\n") != NULL;
    strcpy(Expected, Output);
    ok_long(Run(L"/debug %s", Debug ? L"on" : L"off"), 0);
    ok_output(DONE);
    ok_long(Run(L"/set debug %s", Debug ? L"on" : L"off"), 0);
    ok_output(DONE);
    if (Debug)
    {
        ok_long(Run(L"/enum {current}"), 0);
        ok_output(Expected);
    }
}

START_TEST(bcdedit_switches)
{
    WCHAR Temp[MAX_PATH];

    GetSystemDirectoryW(Bcdedit, ARRAYSIZE(Bcdedit));
    wcscat(Bcdedit, L"\\bcdedit.exe");
    ok(GetTempPathW(ARRAYSIZE(Temp), Temp) != 0, "GetTempPathW failed: %lu\n", GetLastError());
    _snwprintf(Store, ARRAYSIZE(Store), L"%sbcdedit_switches.bcd", Temp);

    DeleteStore();
    ok_long(Run(L"/createstore \"%s\"", Store), 0);
    ok_long(Run(L"/store \"%s\" /create " ENTRY L" /d \"System\" /application osloader", Store), 0);
    ok_long(Run(L"/store \"%s\" /create " SECTOR L" /d \"Sector\" /application bootsector", Store), 0);

    TestSwitchCommand(L"debug", "debug", TRUE, "The parameters are not valid.\n");
    TestSwitchCommand(L"bootdebug", "bootdebug", FALSE, "The parameters are not valid.\n");
    TestSwitchCommand(L"ems", "ems", TRUE, "The specified EMS settings are not valid.\n");
    TestSwitchCommand(L"bootems", "bootems", FALSE, "The specified EMS settings are not valid.\n");
    TestCurrentEntry();
    DeleteStore();
}

START_TEST(bcdedit)
{
    WCHAR Temp[MAX_PATH];
    UINT Length;

    Length = GetSystemDirectoryW(Bcdedit, ARRAYSIZE(Bcdedit));
    ok(Length != 0 && Length < ARRAYSIZE(Bcdedit) - 16, "GetSystemDirectoryW failed: %lu\n", GetLastError());
    wcscat(Bcdedit, L"\\bcdedit.exe");
    ok(GetFileAttributesW(Bcdedit) != INVALID_FILE_ATTRIBUTES, "%ls is missing\n", Bcdedit);
    ok(GetTempPathW(ARRAYSIZE(Temp), Temp) != 0, "GetTempPathW failed: %lu\n", GetLastError());
    _snwprintf(Store, ARRAYSIZE(Store), L"%sbcdedit_apitest.bcd", Temp);

    TestStoreCommands();
    TestRamdiskEntry();
    TestEntryCommands();
    TestBootManagerLists();
    TestSystemStoreCommands();
    DeleteStore();
}
