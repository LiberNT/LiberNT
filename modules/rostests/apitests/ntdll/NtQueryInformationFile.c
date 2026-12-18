/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Test for NtQueryInformationFile
 * COPYRIGHT:   Copyright 2019 Thomas Faber (thomas.faber@reactos.org)
 */

#include "precomp.h"

#define ntv6(x) (LOBYTE(LOWORD(GetVersion())) >= 6 ? (x) : 0)

typedef struct _TEST_FILE_ALL_INFORMATION
{
    FILE_BASIC_INFORMATION BasicInformation;
    FILE_STANDARD_INFORMATION StandardInformation;
    FILE_INTERNAL_INFORMATION InternalInformation;
    FILE_EA_INFORMATION EaInformation;
    FILE_ACCESS_INFORMATION AccessInformation;
    FILE_POSITION_INFORMATION PositionInformation;
    FILE_MODE_INFORMATION ModeInformation;
    ULONG AlignmentRequirement;
    FILE_NAME_INFORMATION NameInformation;
} TEST_FILE_ALL_INFORMATION;

static void TestAllInformationLength(HANDLE hFile, BOOLEAN Ntfs)
{
    NTSTATUS Status;
    IO_STATUS_BLOCK IoStatusBlock;
    ULONG64 Storage[(sizeof(TEST_FILE_ALL_INFORMATION) + MAX_PATH * sizeof(WCHAR)) / sizeof(ULONG64)];

    Status = NtQueryInformationFile(hFile,
                                    &IoStatusBlock,
                                    Storage,
                                    FIELD_OFFSET(TEST_FILE_ALL_INFORMATION, NameInformation.FileName) - 1,
                                    FileAllInformation);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    if (Ntfs)
    {
        Status = NtQueryInformationFile(hFile,
                                        &IoStatusBlock,
                                        Storage,
                                        sizeof(TEST_FILE_ALL_INFORMATION) - 1,
                                        FileAllInformation);
        ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    }
    Status = NtQueryInformationFile(hFile,
                                    &IoStatusBlock,
                                    Storage,
                                    sizeof(Storage),
                                    FileAllInformation);
    ok_hex(Status, STATUS_SUCCESS);
}

static BOOLEAN IsOnNtfs(PCSTR Path)
{
    CHAR Root[4], FileSystem[MAX_PATH];

    StringCchCopyNA(Root, ARRAYSIZE(Root), Path, 3);
    if (!GetVolumeInformationA(Root, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)))
        return FALSE;
    return !strcmp(FileSystem, "NTFS");
}

static HANDLE OpenFatVolumeRoot(void)
{
    WCHAR Drives[256], FileSystem[MAX_PATH];
    LPWSTR Drive;

    if (!GetLogicalDriveStringsW(ARRAYSIZE(Drives), Drives))
        return INVALID_HANDLE_VALUE;
    for (Drive = Drives; *Drive; Drive += wcslen(Drive) + 1)
    {
        if (GetDriveTypeW(Drive) != DRIVE_FIXED && GetDriveTypeW(Drive) != DRIVE_REMOVABLE)
            continue;
        if (!GetVolumeInformationW(Drive, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)))
            continue;
        if (!wcsncmp(FileSystem, L"FAT", 3))
            return CreateFileW(Drive, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                               OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    }
    return INVALID_HANDLE_VALUE;
}

#define PIDS_HEADER FIELD_OFFSET(FILE_PROCESS_IDS_USING_FILE_INFORMATION, ProcessIdList)

static NTSTATUS QueryProcessIds(HANDLE hFile, PVOID Buffer, ULONG Length, PIO_STATUS_BLOCK IoStatusBlock)
{
    RtlFillMemory(Buffer, Length, 0xcc);
    IoStatusBlock->Status = 0x1234;
    IoStatusBlock->Information = 0x5678;
    return NtQueryInformationFile(hFile, IoStatusBlock, Buffer, Length, FileProcessIdsUsingFileInformation);
}

static BOOLEAN ListHasProcess(PFILE_PROCESS_IDS_USING_FILE_INFORMATION Info, ULONG Capacity, ULONG_PTR ProcessId)
{
    ULONG i;

    for (i = 0; i < Info->NumberOfProcessIdsInList && i < Capacity; i++)
    {
        if (Info->ProcessIdList[i] == ProcessId)
            return TRUE;
    }
    return FALSE;
}

static void TestProcessIdsUsingFile(PCSTR ExePath)
{
    ULONG_PTR Storage[16];
    PFILE_PROCESS_IDS_USING_FILE_INFORMATION Info = (PVOID)Storage;
    ULONG_PTR Self = GetCurrentProcessId();
    CHAR Path[MAX_PATH];
    PSTR Slash;
    HANDLE hFile, hOther, hDup, hSync, hChildCopy;
    IO_STATUS_BLOCK IoStatusBlock;
    STARTUPINFOA StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING NtPath;
    WCHAR WidePath[MAX_PATH];
    NTSTATUS Status;
    ULONG Length;

    StringCchCopyA(Path, ARRAYSIZE(Path), ExePath);
    Slash = strrchr(Path, '\\');
    if (!Slash)
    {
        skip("No directory in %s\n", ExePath);
        return;
    }
    StringCchCopyA(Slash + 1, ARRAYSIZE(Path) - (Slash + 1 - Path), "NtQueryInformationFile_pids.tmp");

    hFile = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFileA failed with %lu\n", GetLastError());
    if (hFile == INVALID_HANDLE_VALUE)
        return;

    /* The file object asked about is not listed: alone, it has no user */
    Status = QueryProcessIds(hFile, Storage, sizeof(Storage), &IoStatusBlock);
    ok_hex(Status, STATUS_SUCCESS);
    ok_hex(IoStatusBlock.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatusBlock.Information, PIDS_HEADER);
    ok_eq_ulong(Info->NumberOfProcessIdsInList, 0UL);

    for (Length = 0; Length < sizeof(FILE_PROCESS_IDS_USING_FILE_INFORMATION); Length += 4)
    {
        Status = QueryProcessIds(hFile, Storage, Length, &IoStatusBlock);
        ok(Status == STATUS_INFO_LENGTH_MISMATCH, "Length %lu: Status = 0x%lx\n", Length, Status);
        ok(IoStatusBlock.Status == 0x1234, "Length %lu: IoStatus = 0x%lx\n", Length, IoStatusBlock.Status);
        ok(IoStatusBlock.Information == 0x5678, "Length %lu: Information = %Iu\n", Length, (size_t)IoStatusBlock.Information);
    }

    Status = NtQueryInformationFile(hFile, &IoStatusBlock, (PUCHAR)Storage + 4, sizeof(Storage) - 4,
                                    FileProcessIdsUsingFileInformation);
    ok_hex(Status, STATUS_DATATYPE_MISALIGNMENT);

    /* Another open of the same file names this process, however many handles reach it */
    hOther = CreateFileA(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(hOther != INVALID_HANDLE_VALUE, "CreateFileA failed with %lu\n", GetLastError());
    if (hOther == INVALID_HANDLE_VALUE)
    {
        CloseHandle(hFile);
        return;
    }
    ok(DuplicateHandle(GetCurrentProcess(), hOther, GetCurrentProcess(), &hDup, 0, FALSE, DUPLICATE_SAME_ACCESS),
       "DuplicateHandle failed with %lu\n", GetLastError());
    Status = QueryProcessIds(hFile, Storage, sizeof(Storage), &IoStatusBlock);
    ok_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatusBlock.Information, PIDS_HEADER + sizeof(ULONG_PTR));
    ok_eq_ulong(Info->NumberOfProcessIdsInList, 1UL);
    ok_eq_ulongptr(Info->ProcessIdList[0], Self);
    CloseHandle(hDup);

    /* A handle opened without FILE_READ_ATTRIBUTES may not ask */
    if (SUCCEEDED(StringCchPrintfW(WidePath, ARRAYSIZE(WidePath), L"%hs", Path)) &&
        RtlDosPathNameToNtPathName_U(WidePath, &NtPath, NULL, NULL))
    {
        InitializeObjectAttributes(&ObjectAttributes, &NtPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtOpenFile(&hSync, SYNCHRONIZE, &ObjectAttributes, &IoStatusBlock,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT);
        ok_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = QueryProcessIds(hSync, Storage, sizeof(Storage), &IoStatusBlock);
            ok_hex(Status, STATUS_ACCESS_DENIED);
            ok_hex(IoStatusBlock.Status, 0x1234);
            NtClose(hSync);
        }
        RtlFreeUnicodeString(&NtPath);
    }

    /* A second process holding the file is listed as well, and leaves the list when it ends */
    if (!CreateProcessA(ExePath, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        skip("CreateProcessA failed with %lu\n", GetLastError());
        CloseHandle(hOther);
        CloseHandle(hFile);
        return;
    }
    ok(DuplicateHandle(GetCurrentProcess(), hOther, ProcessInfo.hProcess, &hChildCopy, 0, FALSE, DUPLICATE_SAME_ACCESS),
       "DuplicateHandle failed with %lu\n", GetLastError());
    Status = QueryProcessIds(hFile, Storage, sizeof(Storage), &IoStatusBlock);
    ok_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatusBlock.Information, PIDS_HEADER + 2 * sizeof(ULONG_PTR));
    ok_eq_ulong(Info->NumberOfProcessIdsInList, 2UL);
    ok(ListHasProcess(Info, ARRAYSIZE(Storage) - 1, Self), "Own process not listed\n");
    ok(ListHasProcess(Info, ARRAYSIZE(Storage) - 1, ProcessInfo.dwProcessId), "Second process not listed\n");

    /* Too short for the list: only the length it needs is returned */
    Status = QueryProcessIds(hFile, Storage, PIDS_HEADER + sizeof(ULONG_PTR), &IoStatusBlock);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    ok_hex(IoStatusBlock.Status, 0x1234);
    ok_eq_ulongptr(IoStatusBlock.Information, PIDS_HEADER + 2 * sizeof(ULONG_PTR));
    ok_hex(Info->NumberOfProcessIdsInList, 0xccccccccUL);

    TerminateProcess(ProcessInfo.hProcess, 0);
    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    Status = QueryProcessIds(hFile, Storage, sizeof(Storage), &IoStatusBlock);
    ok_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Info->NumberOfProcessIdsInList, 1UL);
    ok_eq_ulongptr(Info->ProcessIdList[0], Self);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);

    CloseHandle(hOther);
    Status = QueryProcessIds(hFile, Storage, sizeof(Storage), &IoStatusBlock);
    ok_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Info->NumberOfProcessIdsInList, 0UL);
    CloseHandle(hFile);
}

static void TestUnwritableBuffer(HANDLE hFile)
{
    static const struct
    {
        FILE_INFORMATION_CLASS Class;
        ULONG Length;
    } Classes[] =
    {
        { FileAccessInformation, sizeof(FILE_ACCESS_INFORMATION) },
        { FileModeInformation, sizeof(FILE_MODE_INFORMATION) },
        { FileAlignmentInformation, sizeof(ULONG) },
        { FileIoCompletionNotificationInformation, sizeof(FILE_IO_COMPLETION_NOTIFICATION_INFORMATION) },
    };
    PUCHAR ReadOnly, Reserved;
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;
    ULONG i;

    ReadOnly = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READONLY);
    Reserved = VirtualAlloc(NULL, 0x1000, MEM_RESERVE, PAGE_READWRITE);
    ok(ReadOnly != NULL && Reserved != NULL, "VirtualAlloc failed\n");
    if (ReadOnly == NULL || Reserved == NULL)
        return;
    for (i = 0; i < _countof(Classes); i++)
    {
        IoStatusBlock.Status = 0x12345678;
        IoStatusBlock.Information = 0x87654321;
        Status = NtQueryInformationFile(hFile, &IoStatusBlock, ReadOnly, Classes[i].Length, Classes[i].Class);
        ok(Status == STATUS_ACCESS_VIOLATION, "class %d read-only: Status = %lx\n", Classes[i].Class, Status);
        ok(IoStatusBlock.Status == 0x12345678, "class %d read-only: IoStatusBlock.Status = %lx\n", Classes[i].Class, IoStatusBlock.Status);
        ok(IoStatusBlock.Information == 0x87654321, "class %d read-only: Information = %Ix\n", Classes[i].Class, (size_t)IoStatusBlock.Information);
        ok(ReadOnly[0] == 0, "class %d read-only: buffer written\n", Classes[i].Class);

        IoStatusBlock.Status = 0x12345678;
        IoStatusBlock.Information = 0x87654321;
        Status = NtQueryInformationFile(hFile, &IoStatusBlock, Reserved, Classes[i].Length, Classes[i].Class);
        ok(Status == STATUS_ACCESS_VIOLATION, "class %d reserved: Status = %lx\n", Classes[i].Class, Status);
        ok(IoStatusBlock.Status == 0x12345678, "class %d reserved: IoStatusBlock.Status = %lx\n", Classes[i].Class, IoStatusBlock.Status);
        ok(IoStatusBlock.Information == 0x87654321, "class %d reserved: Information = %Ix\n", Classes[i].Class, (size_t)IoStatusBlock.Information);
    }
    VirtualFree(ReadOnly, 0, MEM_RELEASE);
    VirtualFree(Reserved, 0, MEM_RELEASE);
}

static void TestNumaNodeNoDevice(PCSTR Label, HANDLE hFile)
{
    IO_STATUS_BLOCK IoStatusBlock;
    USHORT Node[2];
    NTSTATUS Status;

    ok(hFile != INVALID_HANDLE_VALUE, "%s: open failed (%lu)\n", Label, GetLastError());
    if (hFile == INVALID_HANDLE_VALUE)
        return;
    Node[0] = Node[1] = 0xcccc;
    IoStatusBlock.Status = 0x12345678;
    IoStatusBlock.Information = 0x87654321;
    Status = NtQueryInformationFile(hFile, &IoStatusBlock, Node, sizeof(Node), FileNumaNodeInformation);
    ok(Status == STATUS_NO_SUCH_DEVICE, "%s: Status = %lx\n", Label, Status);
    ok(IoStatusBlock.Status == 0x12345678, "%s: IoStatusBlock.Status = %lx\n", Label, IoStatusBlock.Status);
    ok(IoStatusBlock.Information == 0x87654321, "%s: Information = %Ix\n", Label, (size_t)IoStatusBlock.Information);
    ok(Node[0] == 0xcccc && Node[1] == 0xcccc, "%s: buffer written %x %x\n", Label, Node[0], Node[1]);
    CloseHandle(hFile);
}

static void TestNumaNode(HANDLE hFile)
{
    IO_STATUS_BLOCK IoStatusBlock;
    USHORT Node[2];
    NTSTATUS Status;

    Node[0] = Node[1] = 0xcccc;
    IoStatusBlock.Status = 0x12345678;
    IoStatusBlock.Information = 0x87654321;
    Status = NtQueryInformationFile(hFile, &IoStatusBlock, Node, sizeof(Node), FileNumaNodeInformation);
    ok(Status == STATUS_SUCCESS, "file: Status = %lx\n", Status);
    ok(IoStatusBlock.Status == STATUS_SUCCESS, "file: IoStatusBlock.Status = %lx\n", IoStatusBlock.Status);
    ok(IoStatusBlock.Information == sizeof(FILE_NUMA_NODE_INFORMATION), "file: Information = %Ix\n", (size_t)IoStatusBlock.Information);
    ok(Node[1] == 0xcccc, "file: wrote past the node %x\n", Node[1]);

    IoStatusBlock.Status = 0x12345678;
    IoStatusBlock.Information = 0x87654321;
    Status = NtQueryInformationFile(hFile, &IoStatusBlock, Node, 1, FileNumaNodeInformation);
    ok(Status == STATUS_INFO_LENGTH_MISMATCH, "file short: Status = %lx\n", Status);
    ok(IoStatusBlock.Status == 0x12345678, "file short: IoStatusBlock.Status = %lx\n", IoStatusBlock.Status);

    TestNumaNodeNoDevice("nul", CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL));
    TestNumaNodeNoDevice("pipe", CreateNamedPipeA("\\\\.\\pipe\\NtQueryInformationFileNuma", PIPE_ACCESS_DUPLEX, 0, 1, 64, 64, 0, NULL));
    TestNumaNodeNoDevice("mailslot", CreateMailslotA("\\\\.\\mailslot\\NtQueryInformationFileNuma", 0, 0, NULL));
}

START_TEST(NtQueryInformationFile)
{
    NTSTATUS Status;

    Status = NtQueryInformationFile(NULL, NULL, NULL, 0, 0);
    ok(Status == STATUS_INVALID_INFO_CLASS ||
       ntv6(Status == STATUS_NOT_IMPLEMENTED), "Status = %lx\n", Status);

    Status = NtQueryInformationFile(NULL, NULL, NULL, 0, 0x80000000);
    ok(Status == STATUS_INVALID_INFO_CLASS ||
       ntv6(Status == STATUS_NOT_IMPLEMENTED), "Status = %lx\n", Status);

    /* Get the full path of the current executable */
    CHAR Path[MAX_PATH];
    DWORD Length = GetModuleFileNameA(NULL, Path, _countof(Path));
    ok(Length != 0, "GetModuleFileNameA failed\n");
    if (Length == 0)
        return;

    /* Open the file */
    HANDLE hFile = CreateFileA(Path,
                               GENERIC_READ,
                               FILE_SHARE_READ,
                               NULL,
                               OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL,
                               NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFileA failed\n");
    if (hFile == INVALID_HANDLE_VALUE)
        return;

    /* Query FileEndOfFileInformation */
    FILE_END_OF_FILE_INFORMATION EndOfFileInformation;
    EndOfFileInformation.EndOfFile.QuadPart = 0xdeaddead;
    Status = NtQueryInformationFile(hFile,
                                    NULL,
                                    &EndOfFileInformation,
                                    sizeof(EndOfFileInformation),
                                    FileEndOfFileInformation);
    ok_hex(Status, STATUS_INVALID_INFO_CLASS);
    ok(EndOfFileInformation.EndOfFile.QuadPart == 0xdeaddead, "EndOfFile is modified\n");

    FILE_BASIC_INFORMATION BasicInformation;
    IO_STATUS_BLOCK IoStatusBlock;
    ULONG64 Storage[8];
    Status = NtQueryInformationFile(hFile,
                                    &IoStatusBlock,
                                    (PUCHAR)Storage + 1,
                                    sizeof(FILE_BASIC_INFORMATION),
                                    FileBasicInformation);
    ok_hex(Status, STATUS_DATATYPE_MISALIGNMENT);
    Status = NtQueryInformationFile(hFile,
                                    &IoStatusBlock,
                                    (PUCHAR)Storage + 1,
                                    sizeof(FILE_STANDARD_INFORMATION),
                                    FileStandardInformation);
    ok_hex(Status, STATUS_DATATYPE_MISALIGNMENT);
    Status = NtQueryInformationFile(hFile,
                                    &IoStatusBlock,
                                    &BasicInformation,
                                    sizeof(BasicInformation),
                                    FileBasicInformation);
    ok_hex(Status, STATUS_SUCCESS);

    TestAllInformationLength(hFile, IsOnNtfs(Path));
    TestUnwritableBuffer(hFile);
    TestNumaNode(hFile);
    CloseHandle(hFile);

    TestProcessIdsUsingFile(Path);

    hFile = OpenFatVolumeRoot();
    if (hFile == INVALID_HANDLE_VALUE)
    {
        skip("No FAT volume\n");
        return;
    }
    TestAllInformationLength(hFile, FALSE);
    CloseHandle(hFile);
}
