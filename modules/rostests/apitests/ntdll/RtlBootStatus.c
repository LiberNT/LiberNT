/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the boot status data file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define DATA_SIZE 0xc8
#define FILE_SIZE 0x10800
#define CHECKSUM_OFFSET 0x32

typedef NTSTATUS (NTAPI *PFN_CREATE)(PCWSTR);
typedef NTSTATUS (NTAPI *PFN_CHECK)(HANDLE, PBOOLEAN);
typedef NTSTATUS (NTAPI *PFN_RESTORE)(HANDLE);
typedef NTSTATUS (NTAPI *PFN_SYSTEM_STATUS)(ULONG, PVOID, ULONG, PULONG);
typedef NTSTATUS (NTAPI *PFN_SYSTEM_CHECK)(PBOOLEAN);
typedef NTSTATUS (NTAPI *PFN_SYSTEM_RESTORE)(VOID);
typedef NTSTATUS (NTAPI *PFN_GET_SET)(HANDLE, BOOLEAN, ULONG, PVOID, ULONG, PULONG);

static PFN_CREATE pRtlCreateBootStatusDataFile;
static PFN_GET_SET pRtlGetSetBootStatusData;
static PFN_CHECK pRtlCheckBootStatusIntegrity;
static PFN_RESTORE pRtlRestoreBootStatusDefaults;
static PFN_SYSTEM_STATUS pRtlGetSystemBootStatus;
static PFN_SYSTEM_STATUS pRtlSetSystemBootStatus;
static PFN_SYSTEM_CHECK pRtlCheckSystemBootStatusIntegrity;
static PFN_SYSTEM_RESTORE pRtlRestoreSystemBootStatusDefaults;

static const struct
{
    UCHAR Offset;
    UCHAR Size;
} Items[] =
{
    { 0x00, 4 }, { 0x04, 4 }, { 0x08, 1 }, { 0x09, 1 }, { 0x0a, 1 }, { 0x0b, 1 }, { 0x0c, 1 },
    { 0x10, 0x20 }, { 0x30, 1 }, { 0x31, 1 }, { 0x34, 4 }, { 0x38, 4 }, { 0x3c, 4 }, { 0x40, 0x14 },
    { 0x58, 0x40 }, { CHECKSUM_OFFSET, 1 }, { 0x98, 0x20 }, { 0xb8, 4 }, { 0xbc, 0xc },
};

#define CHECKSUM_ITEM 15

static
ULONG
ReadData(
    _In_ HANDLE File,
    _In_ ULONG Offset,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    OVERLAPPED Position = { 0 };
    DWORD Read = 0;

    Position.Offset = Offset;
    ReadFile(File, Buffer, Size, &Read, &Position);
    return Read;
}

static
VOID
WriteData(
    _In_ HANDLE File,
    _In_ ULONG Offset,
    _In_reads_bytes_(Size) const VOID *Buffer,
    _In_ ULONG Size)
{
    OVERLAPPED Position = { 0 };
    DWORD Written = 0;

    Position.Offset = Offset;
    ok(WriteFile(File, Buffer, Size, &Written, &Position) && Written == Size, "WriteFile error %lu\n", GetLastError());
}

static
UCHAR
SumBytes(
    _In_reads_bytes_(Size) const UCHAR *Data,
    _In_ ULONG Size)
{
    UCHAR Sum = 0;

    while (Size-- != 0)
        Sum += *Data++;
    return Sum;
}

static
VOID
WriteVersion(
    _In_ HANDLE File,
    _In_ ULONG Version)
{
    UCHAR Data[DATA_SIZE] = { 0 };

    RtlCopyMemory(Data, &Version, sizeof(Version));
    Data[CHECKSUM_OFFSET] = (UCHAR)(0 - SumBytes(Data, sizeof(Data)));
    WriteData(File, 0, Data, sizeof(Data));
}

static
VOID
SetSize(
    _In_ HANDLE File,
    _In_ ULONG Size)
{
    ok(SetFilePointer(File, Size, NULL, FILE_BEGIN) == Size && SetEndOfFile(File), "Error %lu\n", GetLastError());
}

static
VOID
CheckVerified(
    _In_ ULONG Line,
    _In_ HANDLE File,
    _In_ NTSTATUS ExpectedStatus,
    _In_ BOOLEAN Expected)
{
    BOOLEAN Verified = 9;
    NTSTATUS Status;

    if (pRtlCheckBootStatusIntegrity == NULL)
        return;

    Status = pRtlCheckBootStatusIntegrity(File, &Verified);
    ok_(__FILE__, Line)(Status == ExpectedStatus, "Status 0x%lx\n", Status);
    ok_(__FILE__, Line)(Verified == Expected, "Verified %u\n", Verified);
}

static
VOID
TestDefaults(
    _In_ HANDLE File)
{
    static UCHAR Data[FILE_SIZE + 1];
    ULONG Length;
    ULONG i;

    RtlZeroMemory(Data, sizeof(Data));
    Length = ReadData(File, 0, Data, sizeof(Data));
    ok(Length == FILE_SIZE, "Length 0x%lx\n", Length);
    ok(*(PULONG)Data == DATA_SIZE, "Version 0x%lx\n", *(PULONG)Data);
    ok(*(PULONG)&Data[4] == SharedUserData->NtProductType, "Product type %lu\n", *(PULONG)&Data[4]);
    ok(Data[8] == 0, "AabEnabled %u\n", Data[8]);
    ok(Data[9] == 30, "AabTimeout %u\n", Data[9]);
    ok(Data[10] == 1, "BootGood %u\n", Data[10]);
    ok(Data[11] == 0, "BootShutdown %u\n", Data[11]);
    ok(Data[0x31] == 1, "BootCheckpoint %u\n", Data[0x31]);
    ok(SumBytes(Data, DATA_SIZE) == 0, "Sum 0x%x\n", SumBytes(Data, DATA_SIZE));
    for (i = DATA_SIZE; i < FILE_SIZE && Data[i] == 0xfe; i++);
    ok(i == FILE_SIZE, "Data[0x%lx] 0x%x\n", i, Data[i]);
    CheckVerified(__LINE__, File, STATUS_SUCCESS, TRUE);
}

static
VOID
TestItems(
    _In_ HANDLE File)
{
    UCHAR Before[DATA_SIZE];
    UCHAR After[DATA_SIZE];
    UCHAR Buffer[0x80];
    NTSTATUS Status;
    ULONG Length;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Items); i++)
    {
        ReadData(File, 0, Before, sizeof(Before));

        Length = 0x99;
        Status = pRtlGetSetBootStatusData(File, TRUE, i, Buffer, Items[i].Size - 1, &Length);
        ok(Status == STATUS_BUFFER_TOO_SMALL, "%lu: Status 0x%lx\n", i, Status);
        ok(Length == 0x99, "%lu: Length 0x%lx\n", i, Length);

        RtlFillMemory(Buffer, sizeof(Buffer), 0xcc);
        Status = pRtlGetSetBootStatusData(File, TRUE, i, Buffer, sizeof(Buffer), &Length);
        ok(Status == STATUS_SUCCESS, "%lu: Status 0x%lx\n", i, Status);
        ok(Length == Items[i].Size, "%lu: Length 0x%lx\n", i, Length);
        ok(!memcmp(Buffer, &Before[Items[i].Offset], Items[i].Size), "%lu: wrong data\n", i);
        ok(Buffer[Items[i].Size] == 0xcc, "%lu: written past the item\n", i);

        /* The version stays, it decides which items there are */
        if (i != 0)
        {
            for (j = 0; j < Items[i].Size; j++)
                Buffer[j] ^= (UCHAR)(0x5a + i + j);
        }

        Length = 0x99;
        Status = pRtlGetSetBootStatusData(File, FALSE, i, Buffer, Items[i].Size - 1, &Length);
        ok(Status == (i == CHECKSUM_ITEM ? STATUS_INVALID_PARAMETER : STATUS_BUFFER_TOO_SMALL), "%lu: Status 0x%lx\n", i, Status);
        ok(Length == 0x99, "%lu: Length 0x%lx\n", i, Length);
        Status = pRtlGetSetBootStatusData(File, FALSE, i, Buffer, sizeof(Buffer), &Length);
        ReadData(File, 0, After, sizeof(After));

        if (i == CHECKSUM_ITEM)
        {
            ok(Status == STATUS_INVALID_PARAMETER, "%lu: Status 0x%lx\n", i, Status);
            ok(!memcmp(Before, After, sizeof(Before)), "%lu: file changed\n", i);
            continue;
        }

        ok(Status == STATUS_SUCCESS, "%lu: Status 0x%lx\n", i, Status);
        ok(Length == Items[i].Size, "%lu: Length 0x%lx\n", i, Length);
        RtlCopyMemory(&Before[Items[i].Offset], Buffer, Items[i].Size);
        Before[CHECKSUM_OFFSET] = 0;
        Before[CHECKSUM_OFFSET] = (UCHAR)(0 - SumBytes(Before, sizeof(Before)));
        ok(!memcmp(Before, After, sizeof(Before)), "%lu: wrong file\n", i);
        CheckVerified(__LINE__, File, STATUS_SUCCESS, TRUE);
    }

    Status = pRtlGetSetBootStatusData(File, TRUE, RTL_NUMBER_OF(Items), Buffer, sizeof(Buffer), NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "Status 0x%lx\n", Status);
    Status = pRtlGetSetBootStatusData(File, TRUE, MAXULONG, Buffer, sizeof(Buffer), NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "Status 0x%lx\n", Status);
    Status = pRtlGetSetBootStatusData(NULL, TRUE, RTL_NUMBER_OF(Items), Buffer, sizeof(Buffer), NULL);
    ok(Status == STATUS_INVALID_HANDLE, "Status 0x%lx\n", Status);
}

static
VOID
TestDamage(
    _In_ HANDLE File)
{
    UCHAR Data[DATA_SIZE];
    UCHAR Value = 1;
    NTSTATUS Status;

    /* A write does not repair a wrong checksum */
    WriteVersion(File, DATA_SIZE);
    CheckVerified(__LINE__, File, STATUS_SUCCESS, TRUE);
    WriteData(File, 0x60, &Value, sizeof(Value));
    CheckVerified(__LINE__, File, STATUS_SUCCESS, FALSE);
    Status = pRtlGetSetBootStatusData(File, FALSE, 4, &Value, sizeof(Value), NULL);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    CheckVerified(__LINE__, File, STATUS_SUCCESS, FALSE);

    if (pRtlRestoreBootStatusDefaults != NULL)
    {
        Status = pRtlRestoreBootStatusDefaults(File);
        ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
        ReadData(File, 0, Data, sizeof(Data));
        ok(Data[0x60] == 0, "Data 0x%x\n", Data[0x60]);
        CheckVerified(__LINE__, File, STATUS_SUCCESS, TRUE);
    }
}

static
VOID
TestVersions(
    _In_ HANDLE File)
{
    static const ULONG Versions[] = { 0, 1, 4, 8, 9, 0xd, 0x30, 0x32, 0x33, 0x34, 0x40, 0x54, 0x88, 0x98, 0xbc, 0xc7, DATA_SIZE, 0xc9, 0x10000, MAXULONG };
    UCHAR Buffer[0x80];
    NTSTATUS Expected;
    NTSTATUS Status;
    ULONG i, j;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    for (i = 0; i < RTL_NUMBER_OF(Versions); i++)
    {
        WriteVersion(File, Versions[i]);
        CheckVerified(__LINE__, File, STATUS_SUCCESS, Versions[i] > CHECKSUM_OFFSET && Versions[i] <= DATA_SIZE);

        for (j = 0; j < RTL_NUMBER_OF(Items); j++)
        {
            Expected = (Items[j].Offset + Items[j].Size <= Versions[i]) ? STATUS_SUCCESS : STATUS_REVISION_MISMATCH;
            Status = pRtlGetSetBootStatusData(File, TRUE, j, Buffer, sizeof(Buffer), NULL);
            ok(Status == Expected, "Version 0x%lx item %lu: Status 0x%lx\n", Versions[i], j, Status);

            if (j == 0)
                continue;

            if (j == CHECKSUM_ITEM)
                Expected = STATUS_INVALID_PARAMETER;
            else if (Versions[i] <= CHECKSUM_OFFSET)
                Expected = STATUS_REVISION_MISMATCH;
            Status = pRtlGetSetBootStatusData(File, FALSE, j, Buffer, sizeof(Buffer), NULL);
            ok(Status == Expected, "Version 0x%lx item %lu: Status 0x%lx\n", Versions[i], j, Status);
        }
    }

    /* The item comes before the version, the version before the size */
    WriteVersion(File, 0);
    Status = pRtlGetSetBootStatusData(File, TRUE, RTL_NUMBER_OF(Items), Buffer, sizeof(Buffer), NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "Status 0x%lx\n", Status);
    Status = pRtlGetSetBootStatusData(File, TRUE, 4, Buffer, 0, NULL);
    ok(Status == STATUS_REVISION_MISMATCH, "Status 0x%lx\n", Status);
}

static
VOID
TestShortFiles(
    _In_ HANDLE File)
{
    UCHAR Buffer[0x80];
    NTSTATUS Status;
    ULONG Length;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    WriteVersion(File, DATA_SIZE);

    /* An item at the end of the file is read as far as it is there */
    SetSize(File, DATA_SIZE - 2);
    CheckVerified(__LINE__, File, STATUS_SUCCESS, FALSE);
    Length = 0x99;
    Status = pRtlGetSetBootStatusData(File, TRUE, 18, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Length == Items[18].Size - 2, "Length 0x%lx\n", Length);
    Buffer[0] = 0x77;
    Status = pRtlGetSetBootStatusData(File, FALSE, 18, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Length == Items[18].Size, "Length 0x%lx\n", Length);
    CheckVerified(__LINE__, File, STATUS_SUCCESS, TRUE);

    /* Without a checksum nothing is written */
    SetSize(File, 0x20);
    Length = 0x99;
    Status = pRtlGetSetBootStatusData(File, TRUE, 10, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_END_OF_FILE, "Status 0x%lx\n", Status);
    ok(Length == 0x99, "Length 0x%lx\n", Length);
    Status = pRtlGetSetBootStatusData(File, FALSE, 3, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_END_OF_FILE, "Status 0x%lx\n", Status);
    ReadData(File, Items[3].Offset, Buffer, 1);
    ok(Buffer[0] == 0, "Data 0x%x\n", Buffer[0]);

    SetSize(File, 0);
    Status = pRtlGetSetBootStatusData(File, TRUE, 0, Buffer, sizeof(Buffer), NULL);
    ok(Status == STATUS_END_OF_FILE, "Status 0x%lx\n", Status);
    CheckVerified(__LINE__, File, STATUS_END_OF_FILE, 9);
}

static
VOID
TestCreate(VOID)
{
    NTSTATUS Status;

    Status = pRtlCreateBootStatusDataFile(L"");
    ok(Status == STATUS_OBJECT_PATH_SYNTAX_BAD, "Status 0x%lx\n", Status);
    Status = pRtlCreateBootStatusDataFile(L"bootstat.dat");
    ok(Status == STATUS_OBJECT_PATH_SYNTAX_BAD, "Status 0x%lx\n", Status);
    Status = pRtlCreateBootStatusDataFile(L"\\SystemRoot");
    ok(Status == STATUS_OBJECT_NAME_COLLISION, "Status 0x%lx\n", Status);
    Status = pRtlCreateBootStatusDataFile(L"\\SystemRoot\\nodirectory\\bootstat.dat");
    ok(Status == STATUS_OBJECT_PATH_NOT_FOUND, "Status 0x%lx\n", Status);
}

static
VOID
TestSystemFile(VOID)
{
    HANDLE File = (HANDLE)(ULONG_PTR)0x77;
    WCHAR Path[MAX_PATH];
    BOOLEAN Verified;
    BOOLEAN Created;
    NTSTATUS Status;
    UCHAR Saved;
    UCHAR Value;
    ULONG Length;

    /* A process cannot lock the file */
    Status = RtlLockBootStatusData(&File);
    ok(Status == STATUS_NOT_SUPPORTED, "Status 0x%lx\n", Status);
    ok(File == NULL, "File %p\n", File);
    if (NT_SUCCESS(Status))
        RtlUnlockBootStatusData(File);

    if (pRtlGetSystemBootStatus == NULL || pRtlSetSystemBootStatus == NULL ||
        pRtlCheckSystemBootStatusIntegrity == NULL || pRtlRestoreSystemBootStatusDefaults == NULL)
    {
        ok(FALSE, "No system boot status\n");
        return;
    }

    Created = NT_SUCCESS(pRtlCreateBootStatusDataFile(NULL));
    Status = pRtlCreateBootStatusDataFile(NULL);
    ok(Status == STATUS_OBJECT_NAME_COLLISION, "Status 0x%lx\n", Status);

    Length = 0x99;
    Status = pRtlGetSystemBootStatus(9, &Saved, sizeof(Saved), &Length);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Length == sizeof(Saved), "Length 0x%lx\n", Length);
    if (NT_SUCCESS(Status))
    {
        Value = Saved ^ 0x21;
        Length = 0x99;
        Status = pRtlSetSystemBootStatus(9, &Value, sizeof(Value), &Length);
        ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
        ok(Length == sizeof(Value), "Length 0x%lx\n", Length);
        Value = 0;
        Status = pRtlGetSystemBootStatus(9, &Value, sizeof(Value), NULL);
        ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
        ok(Value == (UCHAR)(Saved ^ 0x21), "Value 0x%x\n", Value);
        Status = pRtlSetSystemBootStatus(9, &Saved, sizeof(Saved), NULL);
        ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    }

    Status = pRtlGetSystemBootStatus(9, &Value, 0, NULL);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "Status 0x%lx\n", Status);
    Status = pRtlSetSystemBootStatus(9, &Value, 0, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "Status 0x%lx\n", Status);
    Status = pRtlGetSystemBootStatus(RTL_NUMBER_OF(Items), &Value, sizeof(Value), NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "Status 0x%lx\n", Status);
    Status = pRtlSetSystemBootStatus(CHECKSUM_ITEM, &Value, sizeof(Value), NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "Status 0x%lx\n", Status);
    Status = pRtlGetSystemBootStatus(9, NULL, sizeof(Value), NULL);
    ok(Status == STATUS_ACCESS_VIOLATION, "Status 0x%lx\n", Status);

    Verified = 9;
    Status = pRtlCheckSystemBootStatusIntegrity(&Verified);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Verified == TRUE, "Verified %u\n", Verified);
    Status = pRtlCheckSystemBootStatusIntegrity(NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "Status 0x%lx\n", Status);

    /* The rest needs a file that is not in use by the system */
    if (!Created)
    {
        skip("The file is there already\n");
        return;
    }

    Status = pRtlRestoreSystemBootStatusDefaults();
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);

    GetWindowsDirectoryW(Path, RTL_NUMBER_OF(Path));
    wcscat(Path, L"\\bootstat.dat");
    ok((GetFileAttributesW(Path) & ~FILE_ATTRIBUTE_ARCHIVE) == FILE_ATTRIBUTE_SYSTEM, "Attributes 0x%lx\n", GetFileAttributesW(Path));

    /* Somebody else may read the file, but not have it open for writing */
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    Status = pRtlSetSystemBootStatus(9, &Saved, sizeof(Saved), NULL);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    CloseHandle(File);

    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    Status = pRtlGetSystemBootStatus(9, &Saved, sizeof(Saved), NULL);
    ok(Status == STATUS_SHARING_VIOLATION, "Status 0x%lx\n", Status);
    CloseHandle(File);

    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    ok(DeleteFileW(Path), "Error %lu\n", GetLastError());

    Status = pRtlGetSystemBootStatus(RTL_NUMBER_OF(Items), &Value, 0, NULL);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "Status 0x%lx\n", Status);
    Status = pRtlRestoreSystemBootStatusDefaults();
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "Status 0x%lx\n", Status);
}

START_TEST(RtlBootStatus)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    WCHAR NtPath[MAX_PATH + 4] = L"\\??\\";
    PWSTR Path = NtPath + 4;
    NTSTATUS Status;
    HANDLE File;

    pRtlCreateBootStatusDataFile = (PFN_CREATE)GetProcAddress(Ntdll, "RtlCreateBootStatusDataFile");
    pRtlGetSetBootStatusData = (PFN_GET_SET)GetProcAddress(Ntdll, "RtlGetSetBootStatusData");
    pRtlCheckBootStatusIntegrity = (PFN_CHECK)GetProcAddress(Ntdll, "RtlCheckBootStatusIntegrity");
    pRtlRestoreBootStatusDefaults = (PFN_RESTORE)GetProcAddress(Ntdll, "RtlRestoreBootStatusDefaults");
    pRtlGetSystemBootStatus = (PFN_SYSTEM_STATUS)GetProcAddress(Ntdll, "RtlGetSystemBootStatus");
    pRtlSetSystemBootStatus = (PFN_SYSTEM_STATUS)GetProcAddress(Ntdll, "RtlSetSystemBootStatus");
    pRtlCheckSystemBootStatusIntegrity = (PFN_SYSTEM_CHECK)GetProcAddress(Ntdll, "RtlCheckSystemBootStatusIntegrity");
    pRtlRestoreSystemBootStatusDefaults = (PFN_SYSTEM_RESTORE)GetProcAddress(Ntdll, "RtlRestoreSystemBootStatusDefaults");

    ok(pRtlCheckBootStatusIntegrity != NULL, "No RtlCheckBootStatusIntegrity\n");
    ok(pRtlRestoreBootStatusDefaults != NULL, "No RtlRestoreBootStatusDefaults\n");

    TestSystemFile();
    TestCreate();

    GetTempPathW(MAX_PATH - 20, Path);
    wcscat(Path, L"lntbootstat.dat");
    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Path);

    Status = pRtlCreateBootStatusDataFile(NtPath);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("No file, error %lu\n", GetLastError());
        return;
    }

    TestDefaults(File);
    WriteVersion(File, DATA_SIZE);
    TestItems(File);
    TestDamage(File);
    TestVersions(File);
    TestShortFiles(File);

    CloseHandle(File);
    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Path);
}
