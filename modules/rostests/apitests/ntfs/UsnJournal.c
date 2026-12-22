/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the NTFS change journal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <strsafe.h>
#include <sddl.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define READ_BUFFER_SIZE (64 * 1024)
#define MAX_TEST_RECORDS 4096
#define V2_NAME_OFFSET FIELD_OFFSET(USN_RECORD_V2, FileName)
#define USN_ALIGN(Length) (((Length) + 7) & ~7UL)
#define LONG_NAME_CHARS 200
#define ENUM_FILES 8

typedef struct _TEST_RECORD
{
    ULONG Length;
    USHORT Major;
    USHORT Minor;
    ULONGLONG Frn;
    ULONGLONG Parent;
    USN Usn;
    LARGE_INTEGER TimeStamp;
    ULONG Reason;
    ULONG SourceInfo;
    ULONG SecurityId;
    ULONG Attributes;
    USHORT NameLength;
    USHORT NameOffset;
    WCHAR Name[MAX_PATH];
} TEST_RECORD, *PTEST_RECORD;

static WCHAR VolumeRoot[] = L"?:\\";
static WCHAR VolumePath[] = L"\\\\.\\?:";

static
BOOL
FindTestVolume(VOID)
{
    WCHAR Label[MAX_PATH + 1];
    WCHAR FileSystem[MAX_PATH + 1];
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        VolumeRoot[0] = Letter;
        if (GetVolumeInformationW(VolumeRoot, Label, ARRAYSIZE(Label), NULL, NULL, NULL,
                                  FileSystem, ARRAYSIZE(FileSystem)) &&
            !wcscmp(Label, TEST_VOLUME_LABEL) &&
            !wcscmp(FileSystem, L"NTFS"))
        {
            VolumePath[4] = Letter;
            return TRUE;
        }
    }
    skip("No NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
    return FALSE;
}

static
HANDLE
OpenVolume(_In_ BOOL Overlapped)
{
    HANDLE Volume;

    Volume = CreateFileW(VolumePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, Overlapped ? FILE_FLAG_OVERLAPPED : 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", VolumePath, GetLastError());
    return Volume;
}

static
ULONGLONG
GetPathReference(_In_ PCWSTR Path)
{
    BY_HANDLE_FILE_INFORMATION Information;
    HANDLE File;
    ULONGLONG Reference = 0;

    File = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return 0;
    if (GetFileInformationByHandle(File, &Information))
        Reference = ((ULONGLONG)Information.nFileIndexHigh << 32) | Information.nFileIndexLow;
    else
        ok(FALSE, "GetFileInformationByHandle(%ls) failed: %lu\n", Path, GetLastError());
    CloseHandle(File);
    return Reference;
}

#define USN_SIZE_UNIT (256 * 1024ULL)
#define USN_GIB (1024ULL * 1024 * 1024)

/* The sizes a create request is given on a volume of this size */
static
VOID
ExpectedJournalSize(_In_ ULONGLONG RequestMaximum,
                    _In_ ULONGLONG RequestDelta,
                    _Out_ PULONGLONG Maximum,
                    _Out_ PULONGLONG Delta)
{
    ULARGE_INTEGER Total;

    Total.QuadPart = 0;
    ok(GetDiskFreeSpaceExW(VolumeRoot, NULL, &Total, NULL), "GetDiskFreeSpaceExW failed: %lu\n", GetLastError());
    if (Total.QuadPart < USN_GIB)
    {
        *Maximum = 4 * USN_SIZE_UNIT;
        *Delta = USN_SIZE_UNIT;
    }
    else if (RequestMaximum == 0 || RequestMaximum == 32 * 1024 * 1024)
    {
        *Maximum = Total.QuadPart < 8 * USN_GIB ? 8 * USN_SIZE_UNIT : Total.QuadPart < 16 * USN_GIB ? 16 * USN_SIZE_UNIT
                                                                                                  : 128 * USN_SIZE_UNIT;
        *Delta = *Maximum / 4;
    }
    else
    {
        *Maximum = max(4 * USN_SIZE_UNIT, RequestMaximum / USN_SIZE_UNIT * USN_SIZE_UNIT);
        *Delta = max(USN_SIZE_UNIT, min(RequestDelta, *Maximum / 4) / USN_SIZE_UNIT * USN_SIZE_UNIT);
    }
}

static
BOOL
QueryJournal(_In_ HANDLE Volume, _Out_ PUSN_JOURNAL_DATA_V0 Data)
{
    DWORD Returned = 0;

    ZeroMemory(Data, sizeof(*Data));
    return DeviceIoControl(Volume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, Data, sizeof(*Data), &Returned, NULL);
}

static
BOOL
CreateJournal(_In_ HANDLE Volume, _In_ ULONGLONG MaximumSize, _In_ ULONGLONG AllocationDelta)
{
    CREATE_USN_JOURNAL_DATA Create;
    DWORD Returned = 0;

    Create.MaximumSize = MaximumSize;
    Create.AllocationDelta = AllocationDelta;
    return DeviceIoControl(Volume, FSCTL_CREATE_USN_JOURNAL, &Create, sizeof(Create), NULL, 0, &Returned, NULL);
}

static
BOOL
DeleteJournal(_In_ HANDLE Volume, _In_ ULONGLONG JournalId, _In_ ULONG Flags)
{
    DELETE_USN_JOURNAL_DATA Delete;
    DWORD Returned = 0;

    Delete.UsnJournalID = JournalId;
    Delete.DeleteFlags = Flags;
    return DeviceIoControl(Volume, FSCTL_DELETE_USN_JOURNAL, &Delete, sizeof(Delete), NULL, 0, &Returned, NULL);
}

static
VOID
CopyRecord(_Out_ PTEST_RECORD Record, _In_ const USN_RECORD_V2 *Source)
{
    ULONG Chars;

    ZeroMemory(Record, sizeof(*Record));
    Record->Length = Source->RecordLength;
    Record->Major = Source->MajorVersion;
    Record->Minor = Source->MinorVersion;
    Record->Frn = Source->FileReferenceNumber;
    Record->Parent = Source->ParentFileReferenceNumber;
    Record->Usn = Source->Usn;
    Record->TimeStamp = Source->TimeStamp;
    Record->Reason = Source->Reason;
    Record->SourceInfo = Source->SourceInfo;
    Record->SecurityId = Source->SecurityId;
    Record->Attributes = Source->FileAttributes;
    Record->NameLength = Source->FileNameLength;
    Record->NameOffset = Source->FileNameOffset;
    Chars = min(Source->FileNameLength / sizeof(WCHAR), ARRAYSIZE(Record->Name) - 1);
    if (Source->FileNameOffset + Chars * sizeof(WCHAR) <= Source->RecordLength)
        CopyMemory(Record->Name, (const UCHAR *)Source + Source->FileNameOffset, Chars * sizeof(WCHAR));
}

/* Reads every record from StartUsn on, as V2 records, without waiting */
static
BOOL
ReadJournal(_In_ HANDLE Volume,
            _In_ ULONGLONG JournalId,
            _In_ USN StartUsn,
            _In_ ULONG ReasonMask,
            _In_ ULONG ReturnOnlyOnClose,
            _Out_writes_(MaxRecords) PTEST_RECORD Records,
            _In_ ULONG MaxRecords,
            _Out_ PULONG Count,
            _Out_opt_ USN *NextUsn,
            _Out_opt_ PULONG PayloadBytes)
{
    READ_USN_JOURNAL_DATA_V0 Read;
    PUCHAR Buffer;
    DWORD Returned;
    ULONG Offset;
    BOOL Result = TRUE;

    *Count = 0;
    if (PayloadBytes)
        *PayloadBytes = 0;
    Buffer = HeapAlloc(GetProcessHeap(), 0, READ_BUFFER_SIZE);
    if (!Buffer)
        return FALSE;

    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = StartUsn;
    Read.ReasonMask = ReasonMask;
    Read.ReturnOnlyOnClose = ReturnOnlyOnClose;
    Read.UsnJournalID = JournalId;
    for (;;)
    {
        Returned = 0;
        if (!DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, NULL))
        {
            ok(FALSE, "FSCTL_READ_USN_JOURNAL from %I64d failed: %lu\n", Read.StartUsn, GetLastError());
            Result = FALSE;
            break;
        }
        if (Returned < sizeof(USN))
        {
            ok(FALSE, "FSCTL_READ_USN_JOURNAL returned %lu bytes\n", Returned);
            Result = FALSE;
            break;
        }
        if (PayloadBytes)
            *PayloadBytes += Returned - sizeof(USN);
        for (Offset = sizeof(USN); Offset + V2_NAME_OFFSET <= Returned;)
        {
            const USN_RECORD_V2 *Record = (const USN_RECORD_V2 *)(Buffer + Offset);

            if (Record->RecordLength < V2_NAME_OFFSET || Offset + Record->RecordLength > Returned)
            {
                ok(FALSE, "Record at offset %lu has length %lu of %lu returned\n",
                   Offset, Record->RecordLength, Returned);
                Result = FALSE;
                break;
            }
            if (*Count < MaxRecords)
                CopyRecord(&Records[(*Count)++], Record);
            Offset += Record->RecordLength;
        }
        Read.StartUsn = *(USN *)Buffer;
        if (!Result || Returned == sizeof(USN))
            break;
    }
    if (NextUsn)
        *NextUsn = Read.StartUsn;
    HeapFree(GetProcessHeap(), 0, Buffer);
    return Result;
}

static
ULONG
CollectReasons(_In_reads_(Count) const TEST_RECORD *Records,
               _In_ ULONG Count,
               _In_ ULONGLONG Frn,
               _Out_writes_(MaxReasons) PULONG Reasons,
               _In_ ULONG MaxReasons)
{
    ULONG Index;
    ULONG Found = 0;

    for (Index = 0; Index < Count; Index++)
    {
        if (Records[Index].Frn == Frn && Found < MaxReasons)
            Reasons[Found++] = Records[Index].Reason;
    }
    return Found;
}

static
VOID
ExpectReasons(_In_reads_(Count) const TEST_RECORD *Records,
              _In_ ULONG Count,
              _In_ ULONGLONG Frn,
              _In_reads_(ExpectedCount) const ULONG *Expected,
              _In_ ULONG ExpectedCount,
              _In_ PCSTR What)
{
    ULONG Reasons[32];
    ULONG Found;
    ULONG Index;
    CHAR Text[512];
    BOOL Same;

    Found = CollectReasons(Records, Count, Frn, Reasons, ARRAYSIZE(Reasons));
    Same = Found == ExpectedCount;
    for (Index = 0; Same && Index < Found; Index++)
        Same = Reasons[Index] == Expected[Index];
    Text[0] = ANSI_NULL;
    for (Index = 0; Index < Found; Index++)
        StringCchPrintfA(Text + strlen(Text), ARRAYSIZE(Text) - strlen(Text), " %08lx", Reasons[Index]);
    ok(Same, "%s: got %lu records:%s, expected %lu\n", What, Found, Text, ExpectedCount);
}

static
const TEST_RECORD *
FindRecord(_In_reads_(Count) const TEST_RECORD *Records,
           _In_ ULONG Count,
           _In_ ULONGLONG Frn,
           _In_ ULONG Reason)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Records[Index].Frn == Frn && Records[Index].Reason == Reason)
            return &Records[Index];
    }
    return NULL;
}

static
VOID
CheckRecordShape(_In_opt_ const TEST_RECORD *Record,
                 _In_ ULONGLONG Parent,
                 _In_ PCWSTR Name,
                 _In_ ULONG Attributes,
                 _In_ const LARGE_INTEGER *Before,
                 _In_ const LARGE_INTEGER *After,
                 _In_ PCSTR What)
{
    ULONG NameBytes = (ULONG)wcslen(Name) * sizeof(WCHAR);

    ok(Record != NULL, "%s: no record\n", What);
    if (!Record)
        return;
    ok(Record->Major == 2 && Record->Minor == 0, "%s: version %u.%u\n", What, Record->Major, Record->Minor);
    ok(Record->Length == USN_ALIGN(V2_NAME_OFFSET + NameBytes), "%s: length %lu for %lu name bytes\n",
       What, Record->Length, NameBytes);
    ok(Record->NameOffset == V2_NAME_OFFSET, "%s: name offset %u\n", What, Record->NameOffset);
    ok(Record->NameLength == NameBytes, "%s: name length %u, expected %lu\n", What, Record->NameLength, NameBytes);
    ok(!wcscmp(Record->Name, Name), "%s: name %ls, expected %ls\n", What, Record->Name, Name);
    ok(Record->Parent == Parent, "%s: parent %I64x, expected %I64x\n", What, Record->Parent, Parent);
    ok(Record->Attributes == Attributes, "%s: attributes %lx, expected %lx\n", What, Record->Attributes, Attributes);
    ok(Record->SecurityId == 0, "%s: security id %lu\n", What, Record->SecurityId);
    ok(Record->SourceInfo == 0, "%s: source info %lx\n", What, Record->SourceInfo);
    ok(Record->Usn % sizeof(ULONGLONG) == 0, "%s: usn %I64d not aligned\n", What, Record->Usn);
    ok(Record->TimeStamp.QuadPart >= Before->QuadPart && Record->TimeStamp.QuadPart <= After->QuadPart,
       "%s: time stamp %I64d outside %I64d..%I64d\n", What, Record->TimeStamp.QuadPart,
       Before->QuadPart, After->QuadPart);
}

static
VOID
SystemTime(_Out_ PLARGE_INTEGER Time)
{
    FILETIME FileTime;

    GetSystemTimeAsFileTime(&FileTime);
    Time->LowPart = FileTime.dwLowDateTime;
    Time->HighPart = (LONG)FileTime.dwHighDateTime;
}

/* Creates a journal for the test, or returns FALSE when one is already active */
static
BOOL
StartJournal(_In_ HANDLE Volume, _Out_ PUSN_JOURNAL_DATA_V0 Data)
{
    if (QueryJournal(Volume, Data))
    {
        skip("A change journal is already active on %ls\n", VolumePath);
        return FALSE;
    }
    ok(GetLastError() == ERROR_JOURNAL_NOT_ACTIVE, "Query without a journal failed with %lu\n", GetLastError());
    if (!CreateJournal(Volume, 1024 * 1024, 64 * 1024))
    {
        ok(FALSE, "FSCTL_CREATE_USN_JOURNAL failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (!QueryJournal(Volume, Data))
    {
        ok(FALSE, "FSCTL_QUERY_USN_JOURNAL after create failed: %lu\n", GetLastError());
        return FALSE;
    }
    ok(Data->FirstUsn == 0 && Data->NextUsn == 0 && Data->LowestValidUsn == 0,
       "New journal first %I64d next %I64d lowest %I64d\n", Data->FirstUsn, Data->NextUsn, Data->LowestValidUsn);
    return TRUE;
}

static
VOID
StopJournal(_In_ HANDLE Volume, _In_ ULONGLONG JournalId)
{
    ok(DeleteJournal(Volume, JournalId, USN_DELETE_FLAG_DELETE | USN_DELETE_FLAG_NOTIFY),
       "FSCTL_DELETE_USN_JOURNAL failed: %lu\n", GetLastError());
}

START_TEST(UsnJournalLifecycle)
{
    static const struct
    {
        ULONGLONG Maximum;
        ULONGLONG Delta;
    } Sizes[] =
    {
        { 0, 0 },
        { 0, 1024 * 1024 },
        { 1024 * 1024, 0 },
        { 100000, 1000 },
        { 8 * 1024 * 1024, 64 * 1024 },
        { 8 * 1024 * 1024, 16 * 1024 * 1024 },
        { 16 * 1024 * 1024, 8 * 1024 * 1024 },
        { 0x5C1000, 0x96000 },
        { 5971968, 4 * 1024 * 1024 },
        { 31 * 1024 * 1024, 4 * 1024 * 1024 },
        { 32 * 1024 * 1024, 4 * 1024 * 1024 },
        { 32 * 1024 * 1024 + 256 * 1024, 8 * 1024 * 1024 },
        { 512 * 1024 * 1024, 64 * 1024 * 1024 },
    };
    ULONG Index;
    ULONGLONG First = 0, NextStart;
    ULONGLONG Maximum, Delta;
    USN_JOURNAL_DATA_V0 Data, Again;
    USN_JOURNAL_DATA_V1 Data1;
    USN_JOURNAL_DATA_V2 Data2;
    READ_USN_JOURNAL_DATA_V0 Read;
    MFT_ENUM_DATA_V0 Enum;
    LARGE_INTEGER Before, After;
    UCHAR Buffer[512];
    WCHAR EnumDir[MAX_PATH], EnumFile[MAX_PATH];
    DWORD Returned;
    HANDLE Volume, File;
    BOOL Result;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;

    if (QueryJournal(Volume, &Data))
    {
        skip("A change journal is already active on %ls\n", VolumePath);
        CloseHandle(Volume);
        return;
    }
    ok(GetLastError() == ERROR_JOURNAL_NOT_ACTIVE, "Query without a journal failed with %lu\n", GetLastError());

    StringCchPrintfW(EnumDir, ARRAYSIZE(EnumDir), L"%lsusnenum-%lu", VolumeRoot, GetCurrentProcessId());
    ok(CreateDirectoryW(EnumDir, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    for (Index = 0; Index < ENUM_FILES; Index++)
    {
        StringCchPrintfW(EnumFile, ARRAYSIZE(EnumFile), L"%ls\\enumeration-file-%02lu.txt", EnumDir, Index);
        File = CreateFileW(EnumFile, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", EnumFile, GetLastError());
        CloseHandle(File);
    }

    ZeroMemory(&Read, sizeof(Read));
    Read.ReasonMask = MAXDWORD;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, sizeof(Buffer),
                             &Returned, NULL);
    ok(!Result && GetLastError() == ERROR_JOURNAL_NOT_ACTIVE, "Read without a journal: %d, %lu\n",
       Result, GetLastError());

    Enum.StartFileReferenceNumber = 0;
    Enum.LowUsn = 0;
    Enum.HighUsn = MAXLONGLONG;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_ENUM_USN_DATA, &Enum, sizeof(Enum), Buffer, sizeof(Buffer),
                             &Returned, NULL);
    ok(Result && Returned > sizeof(ULONGLONG) + V2_NAME_OFFSET, "Enumeration without a journal: %d, %lu, %lu bytes\n",
       Result, GetLastError(), Returned);
    if (Result)
    {
        DWORD Offset;
        TEST_RECORD Copy;
        ULONGLONG Last = 0;
        ULONG Seen = 0;

        for (Offset = sizeof(ULONGLONG); Offset + V2_NAME_OFFSET <= Returned; Offset += Copy.Length)
        {
            CopyRecord(&Copy, (const USN_RECORD_V2 *)(Buffer + Offset));
            if (Copy.Length < V2_NAME_OFFSET)
                break;
            ok(Copy.Major == 2 && Copy.Usn == 0 && Copy.Reason == 0 && Copy.TimeStamp.QuadPart == 0,
               "Enumerated %ls: version %u usn %I64d reason %lx time %I64d\n", Copy.Name, Copy.Major, Copy.Usn,
               Copy.Reason, Copy.TimeStamp.QuadPart);
            ok((Copy.Frn & 0xFFFFFFFFFFFFULL) >= 0x10, "Enumerated system file %I64x %ls\n", Copy.Frn, Copy.Name);
            ok((Copy.Frn & 0xFFFFFFFFFFFFULL) > (Last & 0xFFFFFFFFFFFFULL), "Enumerated %I64x after %I64x\n",
               Copy.Frn, Last);
            ok(wcscmp(Copy.Name, L"$Quota") && wcscmp(Copy.Name, L"$ObjId") && wcscmp(Copy.Name, L"$Reparse"),
               "Enumerated system file %I64x %ls\n", Copy.Frn, Copy.Name);
            if (!Seen)
                First = Copy.Frn & 0xFFFFFFFFFFFFULL;
            Last = Copy.Frn;
            Seen++;
        }
        NextStart = *(PULONGLONG)Buffer;
        ok(Seen > 0 && NextStart > (Last & 0xFFFFFFFFFFFFULL), "Enumeration next %I64x after %I64x\n", NextStart, Last);
        Enum.StartFileReferenceNumber = NextStart;
        Returned = 0;
        ok(DeviceIoControl(Volume, FSCTL_ENUM_USN_DATA, &Enum, sizeof(Enum), Buffer, sizeof(Buffer), &Returned, NULL) &&
           Returned >= sizeof(ULONGLONG) + V2_NAME_OFFSET, "Enumeration from %I64x failed: %lu\n", NextStart,
           GetLastError());
        if (Returned >= sizeof(ULONGLONG) + V2_NAME_OFFSET)
            ok((((const USN_RECORD_V2 *)(Buffer + sizeof(ULONGLONG)))->FileReferenceNumber & 0xFFFFFFFFFFFFULL) ==
               NextStart, "Enumeration from %I64x started at %I64x\n", NextStart,
               ((const USN_RECORD_V2 *)(Buffer + sizeof(ULONGLONG)))->FileReferenceNumber);
    }
    for (Index = 0; Index < 3; Index++)
    {
        static const DWORD Lengths[] = { 4, 8, 16 };

        Enum.StartFileReferenceNumber = 0;
        Returned = 0;
        SetLastError(0xdeadbeef);
        *(PULONGLONG)Buffer = 0xdeadbeefdeadbeefULL;
        Result = DeviceIoControl(Volume, FSCTL_ENUM_USN_DATA, &Enum, sizeof(Enum), Buffer, Lengths[Index],
                                 &Returned, NULL);
        if (Index == 0)
            ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Enumeration into %lu bytes: %d, %lu\n",
               Lengths[Index], Result, GetLastError());
        else
            ok(Result && Returned == sizeof(ULONGLONG), "Enumeration into %lu bytes: %d, %lu, %lu bytes\n",
               Lengths[Index], Result, GetLastError(), Returned);
        if (Index != 0)
            ok(*(PULONGLONG)Buffer == First, "Enumeration into %lu bytes: next %I64x, first record %I64x\n",
               Lengths[Index], *(PULONGLONG)Buffer, First);
    }
    Enum.StartFileReferenceNumber = 0x7fffffff;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_ENUM_USN_DATA, &Enum, sizeof(Enum), Buffer, sizeof(Buffer),
                             &Returned, NULL);
    ok(!Result && GetLastError() == ERROR_HANDLE_EOF, "Enumeration past the end: %d, %lu, %lu bytes\n",
       Result, GetLastError(), Returned);

    SystemTime(&Before);
    ok(CreateJournal(Volume, 1024 * 1024, 64 * 1024), "FSCTL_CREATE_USN_JOURNAL failed: %lu\n", GetLastError());
    SystemTime(&After);

    Returned = 0;
    ok(DeviceIoControl(Volume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, &Data, sizeof(Data), &Returned, NULL),
       "FSCTL_QUERY_USN_JOURNAL failed: %lu\n", GetLastError());
    ok(Returned == sizeof(Data), "Query returned %lu bytes\n", Returned);
    ok((LONGLONG)Data.UsnJournalID >= Before.QuadPart && (LONGLONG)Data.UsnJournalID <= After.QuadPart,
       "Journal id %I64x outside %I64x..%I64x\n", Data.UsnJournalID, Before.QuadPart, After.QuadPart);
    ok(Data.FirstUsn == 0, "FirstUsn %I64d\n", Data.FirstUsn);
    ok(Data.LowestValidUsn == 0, "LowestValidUsn %I64d\n", Data.LowestValidUsn);
    ok(Data.NextUsn >= 0 && Data.NextUsn % sizeof(ULONGLONG) == 0, "NextUsn %I64d\n", Data.NextUsn);
    ok(Data.MaxUsn == 0x00000FFFFFFF0000LL, "MaxUsn %I64x\n", Data.MaxUsn);
    ExpectedJournalSize(1024 * 1024, 64 * 1024, &Maximum, &Delta);
    ok(Data.MaximumSize == Maximum, "MaximumSize %I64u, expected %I64u\n", Data.MaximumSize, Maximum);
    ok(Data.AllocationDelta == Delta, "AllocationDelta %I64u, expected %I64u\n", Data.AllocationDelta, Delta);

    Returned = 0;
    ok(DeviceIoControl(Volume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, &Data1, sizeof(Data1), &Returned, NULL),
       "V1 query failed: %lu\n", GetLastError());
    ok(Returned == sizeof(Data1), "V1 query returned %lu bytes\n", Returned);
    ok(Data1.MinSupportedMajorVersion == 2 && Data1.MaxSupportedMajorVersion == 4, "V1 versions %u..%u\n",
       Data1.MinSupportedMajorVersion, Data1.MaxSupportedMajorVersion);

    Returned = 0;
    ok(DeviceIoControl(Volume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, &Data2, sizeof(Data2), &Returned, NULL),
       "V2 query failed: %lu\n", GetLastError());
    ok(Returned == sizeof(Data2), "V2 query returned %lu bytes\n", Returned);
    ok(Data2.UsnJournalID == Data.UsnJournalID, "V2 journal id %I64x\n", Data2.UsnJournalID);
    ok(Data2.Flags == 0 && Data2.RangeTrackChunkSize == 0 && Data2.RangeTrackFileSizeThreshold == 0,
       "V2 range tracking %lx %I64u %I64d\n", Data2.Flags, Data2.RangeTrackChunkSize,
       Data2.RangeTrackFileSizeThreshold);

    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, Buffer, sizeof(ULONGLONG), &Returned, NULL);
    ok(!Result && GetLastError() == ERROR_INVALID_USER_BUFFER, "Short query: %d, %lu, %lu bytes\n",
       Result, GetLastError(), Returned);

    ok(CreateJournal(Volume, 4 * 1024 * 1024, 1024 * 1024), "Second create failed: %lu\n", GetLastError());
    ok(QueryJournal(Volume, &Again), "Query after the second create failed: %lu\n", GetLastError());
    ok(Again.UsnJournalID == Data.UsnJournalID, "Second create changed the id to %I64x\n", Again.UsnJournalID);
    ExpectedJournalSize(4 * 1024 * 1024, 1024 * 1024, &Maximum, &Delta);
    ok(Again.MaximumSize == Maximum, "MaximumSize after the second create %I64u\n", Again.MaximumSize);
    ok(Again.AllocationDelta == Delta, "AllocationDelta after the second create %I64u\n", Again.AllocationDelta);

    SetLastError(0xdeadbeef);
    Result = DeleteJournal(Volume, Data.UsnJournalID + 1, USN_DELETE_FLAG_DELETE);
    ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "Delete with another id: %d, %lu\n",
       Result, GetLastError());
    SetLastError(0xdeadbeef);
    Result = DeleteJournal(Volume, Data.UsnJournalID, 0);
    ok(Result, "Delete without flags failed: %lu\n", GetLastError());
    ok(QueryJournal(Volume, &Again), "Query after the deletes that did nothing failed: %lu\n", GetLastError());
    ok(Again.UsnJournalID == Data.UsnJournalID, "The journal id became %I64x\n", Again.UsnJournalID);

    ok(DeleteJournal(Volume, Data.UsnJournalID, USN_DELETE_FLAG_DELETE | USN_DELETE_FLAG_NOTIFY),
       "FSCTL_DELETE_USN_JOURNAL failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = QueryJournal(Volume, &Again);
    ok(!Result && GetLastError() == ERROR_JOURNAL_NOT_ACTIVE, "Query after delete: %d, %lu\n",
       Result, GetLastError());

    ok(CreateJournal(Volume, 1024 * 1024, 64 * 1024), "Create after delete failed: %lu\n", GetLastError());
    ok(QueryJournal(Volume, &Again), "Query after the new create failed: %lu\n", GetLastError());
    ok(Again.UsnJournalID != Data.UsnJournalID, "The new journal kept id %I64x\n", Again.UsnJournalID);
    ok(Again.FirstUsn == 0 && Again.NextUsn == 0 && Again.LowestValidUsn == 0,
       "New journal first %I64d next %I64d lowest %I64d\n", Again.FirstUsn, Again.NextUsn, Again.LowestValidUsn);
    StopJournal(Volume, Again.UsnJournalID);

    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        ok(CreateJournal(Volume, Sizes[Index].Maximum, Sizes[Index].Delta), "Create %lu failed: %lu\n",
           Index, GetLastError());
        ok(QueryJournal(Volume, &Again), "Query %lu failed: %lu\n", Index, GetLastError());
        ExpectedJournalSize(Sizes[Index].Maximum, Sizes[Index].Delta, &Maximum, &Delta);
        ok(Again.MaximumSize == Maximum && Again.AllocationDelta == Delta,
           "Create %I64u/%I64u gave %I64u/%I64u, expected %I64u/%I64u\n", Sizes[Index].Maximum, Sizes[Index].Delta,
           Again.MaximumSize, Again.AllocationDelta, Maximum, Delta);
        StopJournal(Volume, Again.UsnJournalID);
    }
    for (Index = 0; Index < ENUM_FILES; Index++)
    {
        StringCchPrintfW(EnumFile, ARRAYSIZE(EnumFile), L"%ls\\enumeration-file-%02lu.txt", EnumDir, Index);
        ok(DeleteFileW(EnumFile), "Deleting %ls failed: %lu\n", EnumFile, GetLastError());
    }
    ok(RemoveDirectoryW(EnumDir), "RemoveDirectoryW failed: %lu\n", GetLastError());
    CloseHandle(Volume);
}

START_TEST(UsnJournalRecords)
{
    static const ULONG CreateDir[] = { USN_REASON_FILE_CREATE, USN_REASON_FILE_CREATE | USN_REASON_CLOSE };
    static const ULONG CreateFile[] = { USN_REASON_FILE_CREATE, USN_REASON_FILE_CREATE | USN_REASON_DATA_EXTEND,
                                        USN_REASON_FILE_CREATE | USN_REASON_DATA_EXTEND | USN_REASON_CLOSE };
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH], NewPath[MAX_PATH], LinkPath[MAX_PATH], StreamPath[MAX_PATH];
    WCHAR DirName[64];
    USN_JOURNAL_DATA_V0 Data, After;
    LARGE_INTEGER Before, Done;
    PTEST_RECORD Records;
    ULONGLONG RootRef, DirRef, FileRef;
    ULONG Count, Index, Payload, Total;
    USN NextUsn;
    HANDLE Volume, File;
    DWORD Written;
    const TEST_RECORD *Record;
    BOOL Result;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    if (!Records || !StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }

    RootRef = GetPathReference(VolumeRoot);
    StringCchPrintfW(DirName, ARRAYSIZE(DirName), L"usnjrnl-%lu", GetCurrentProcessId());
    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%ls%ls", VolumeRoot, DirName);
    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\probe.txt", DirPath);
    StringCchPrintfW(NewPath, ARRAYSIZE(NewPath), L"%ls\\renamed.txt", DirPath);
    StringCchPrintfW(LinkPath, ARRAYSIZE(LinkPath), L"%ls\\link.txt", DirPath);
    StringCchPrintfW(StreamPath, ARRAYSIZE(StreamPath), L"%ls:ads", NewPath);

    SystemTime(&Before);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    DirRef = GetPathReference(DirPath);
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FilePath, GetLastError());
    ok(WriteFile(File, "hello\r\n", 7, &Written, NULL) && Written == 7, "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);
    FileRef = GetPathReference(FilePath);
    SystemTime(&Done);

    ok(ReadJournal(Volume, Data.UsnJournalID, Data.NextUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS,
                   &Count, &NextUsn, &Payload), "Reading the creations failed\n");
    ExpectReasons(Records, Count, DirRef, CreateDir, ARRAYSIZE(CreateDir), "Directory creation");
    ExpectReasons(Records, Count, FileRef, CreateFile, ARRAYSIZE(CreateFile), "File creation");
    CheckRecordShape(FindRecord(Records, Count, DirRef, USN_REASON_FILE_CREATE), RootRef, DirName,
                     FILE_ATTRIBUTE_DIRECTORY, &Before, &Done, "Directory create record");
    CheckRecordShape(FindRecord(Records, Count, FileRef, USN_REASON_FILE_CREATE | USN_REASON_DATA_EXTEND |
                                USN_REASON_CLOSE),
                     DirRef, L"probe.txt", FILE_ATTRIBUTE_ARCHIVE, &Before, &Done, "File close record");
    Total = 0;
    for (Index = 0; Index < Count; Index++)
    {
        Total += Records[Index].Length;
        if (Index + 1 < Count)
            ok(Records[Index + 1].Usn == Records[Index].Usn + Records[Index].Length,
               "Record %lu at %I64d does not follow %I64d + %lu\n", Index + 1, Records[Index + 1].Usn,
               Records[Index].Usn, Records[Index].Length);
    }
    ok(Count > 0 && Records[0].Usn == Data.NextUsn, "First record at %I64d, journal was at %I64d\n",
       Count ? Records[0].Usn : -1, Data.NextUsn);
    ok(Payload == Total, "Reads returned %lu record bytes for %lu\n", Payload, Total);
    ok(QueryJournal(Volume, &After), "Query failed: %lu\n", GetLastError());
    ok(NextUsn == After.NextUsn, "Read ended at %I64d, journal at %I64d\n", NextUsn, After.NextUsn);

    ok(MoveFileW(FilePath, NewPath), "MoveFileW failed: %lu\n", GetLastError());
    File = CreateFileW(NewPath, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", NewPath, GetLastError());
    ok(WriteFile(File, "J", 1, &Written, NULL), "Overwrite failed: %lu\n", GetLastError());
    CloseHandle(File);
    File = CreateFileW(NewPath, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(SetFilePointer(File, 100, NULL, FILE_BEGIN) == 100 && SetEndOfFile(File), "Extend failed: %lu\n",
       GetLastError());
    ok(SetFilePointer(File, 3, NULL, FILE_BEGIN) == 3 && SetEndOfFile(File), "Truncate failed: %lu\n",
       GetLastError());
    CloseHandle(File);
    ok(SetFileAttributesW(NewPath, FILE_ATTRIBUTE_READONLY), "SetFileAttributesW failed: %lu\n", GetLastError());
    ok(SetFileAttributesW(NewPath, FILE_ATTRIBUTE_NORMAL), "SetFileAttributesW failed: %lu\n", GetLastError());
    ok(CreateHardLinkW(LinkPath, NewPath, NULL), "CreateHardLinkW failed: %lu\n", GetLastError());
    ok(DeleteFileW(LinkPath), "Deleting the link failed: %lu\n", GetLastError());
    File = CreateFileW(StreamPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", StreamPath, GetLastError());
    ok(WriteFile(File, "ads", 3, &Written, NULL), "Stream write failed: %lu\n", GetLastError());
    CloseHandle(File);

    ok(ReadJournal(Volume, Data.UsnJournalID, After.NextUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS,
                   &Count, &NextUsn, NULL), "Reading the changes failed\n");
    {
        static const ULONG Attributes[] = { 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x1, 0x1, 0x80, 0x80,
                                            0x80, 0x20, 0x20, 0x20, 0x20 };
        ULONG Checked = 0;

        for (Index = 0; Index < Count; Index++)
        {
            if (Records[Index].Frn != FileRef)
                continue;
            if (Checked < ARRAYSIZE(Attributes))
                ok(Records[Index].Attributes == Attributes[Checked], "Change %lu (%08lx) has attributes %lx\n",
                   Checked, Records[Index].Reason, Records[Index].Attributes);
            ok(Records[Index].Parent == DirRef, "Change %lu has parent %I64x\n", Checked, Records[Index].Parent);
            if (Records[Index].Reason & (USN_REASON_STREAM_CHANGE | USN_REASON_BASIC_INFO_CHANGE))
                ok(!wcscmp(Records[Index].Name, L"renamed.txt"), "Change %lu has name %ls\n", Checked,
                   Records[Index].Name);
            Checked++;
        }
    }
    {
        READ_USN_JOURNAL_DATA_V0 Read;
        UCHAR Small[512];
        DWORD Returned;
        static const struct
        {
            LONGLONG Offset;
            BOOLEAN Absolute;
            DWORD Length;
            DWORD Error;
            DWORD Bytes;
        } Probes[] =
        {
            { 8, FALSE, sizeof(Small), ERROR_INVALID_PARAMETER, 0 },
            { 1, FALSE, sizeof(Small), ERROR_INVALID_PARAMETER, 0 },
            { -8, TRUE, sizeof(Small), ERROR_INVALID_PARAMETER, 0 },
            { 0x100000, FALSE, sizeof(Small), ERROR_SUCCESS, sizeof(USN) },
            { 0x7fffffffffffLL, FALSE, sizeof(Small), ERROR_SUCCESS, sizeof(USN) },
            { 0, FALSE, 16, ERROR_SUCCESS, sizeof(USN) },
            { 0, FALSE, 4, ERROR_INSUFFICIENT_BUFFER, 0 },
        };
        ULONG Probe;

        for (Probe = 0; Probe < ARRAYSIZE(Probes); Probe++)
        {
            ZeroMemory(&Read, sizeof(Read));
            Read.StartUsn = Probes[Probe].Absolute ? Probes[Probe].Offset : After.NextUsn + Probes[Probe].Offset;
            Read.ReasonMask = MAXDWORD;
            Read.UsnJournalID = Data.UsnJournalID;
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, Probes[Probe].Length,
                                     &Returned, NULL);
            if (Probes[Probe].Error == ERROR_SUCCESS)
                ok(Result && Returned == Probes[Probe].Bytes && *(USN *)Small == Read.StartUsn,
                   "Read probe %lu from %I64d: %d, %lu, %lu bytes, next %I64d\n", Probe, Read.StartUsn, Result,
                   GetLastError(), Returned, Returned >= sizeof(USN) ? *(USN *)Small : -1);
            else
                ok(!Result && GetLastError() == Probes[Probe].Error, "Read probe %lu from %I64d: %d, %lu\n", Probe,
                   Read.StartUsn, Result, GetLastError());
        }
    }
    {
        READ_USN_JOURNAL_DATA_V1 Read1;
        UCHAR Big[1024];
        DWORD Returned = 0;
        ULONG Versions;

        for (Versions = 0; Versions < 5; Versions++)
        {
            static const USHORT Ranges[][3] = { { 2, 2, 2 }, { 3, 3, 3 }, { 2, 3, 3 }, { 2, 4, 3 }, { 4, 4, 0 } };

            ZeroMemory(&Read1, sizeof(Read1));
            Read1.StartUsn = After.NextUsn;
            Read1.ReasonMask = MAXDWORD;
            Read1.UsnJournalID = Data.UsnJournalID;
            Read1.MinMajorVersion = Ranges[Versions][0];
            Read1.MaxMajorVersion = Ranges[Versions][1];
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read1, sizeof(Read1), Big, sizeof(Big),
                                     &Returned, NULL);
            if (Ranges[Versions][2] == 0)
            {
                ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "V1 read %u..%u: %d, %lu\n",
                   Ranges[Versions][0], Ranges[Versions][1], Result, GetLastError());
                continue;
            }
            ok(Result && Returned >= sizeof(USN) + sizeof(USN_RECORD_COMMON_HEADER), "V1 read %u..%u: %d, %lu\n",
               Ranges[Versions][0], Ranges[Versions][1], Result, GetLastError());
            if (Returned >= sizeof(USN) + sizeof(USN_RECORD_COMMON_HEADER))
            {
                PUSN_RECORD_COMMON_HEADER Header = (PUSN_RECORD_COMMON_HEADER)(Big + sizeof(USN));
                USHORT Major = Ranges[Versions][2];

                ok(Header->MajorVersion == Major && Header->MinorVersion == 0, "V1 read %u..%u gave version %u.%u\n",
                   Ranges[Versions][0], Ranges[Versions][1], Header->MajorVersion, Header->MinorVersion);
                if (Major == 3 && Returned >= sizeof(USN) + FIELD_OFFSET(USN_RECORD_V3, FileName))
                {
                    const USN_RECORD_V3 *Record3 = (const USN_RECORD_V3 *)Header;
                    ULONGLONG Parts[2];

                    CopyMemory(Parts, Record3->FileReferenceNumber.Identifier, sizeof(Parts));
                    ok(Parts[0] == FileRef && Parts[1] == 0, "V3 reference %I64x:%I64x\n", Parts[1], Parts[0]);
                    CopyMemory(Parts, Record3->ParentFileReferenceNumber.Identifier, sizeof(Parts));
                    ok(Parts[0] == DirRef && Parts[1] == 0, "V3 parent %I64x:%I64x\n", Parts[1], Parts[0]);
                    ok(Record3->RecordLength == USN_ALIGN(FIELD_OFFSET(USN_RECORD_V3, FileName) +
                                                          Record3->FileNameLength) &&
                       Record3->FileNameOffset == FIELD_OFFSET(USN_RECORD_V3, FileName) &&
                       Record3->Usn == After.NextUsn && Record3->Reason == USN_REASON_RENAME_OLD_NAME,
                       "V3 record length %lu offset %u usn %I64d reason %lx\n", Record3->RecordLength,
                       Record3->FileNameOffset, Record3->Usn, Record3->Reason);
                }
            }
        }
    }
    {
        static const ULONG Changes[] =
        {
            USN_REASON_RENAME_OLD_NAME,
            USN_REASON_RENAME_NEW_NAME,
            USN_REASON_RENAME_NEW_NAME | USN_REASON_CLOSE,
            USN_REASON_DATA_OVERWRITE,
            USN_REASON_DATA_OVERWRITE | USN_REASON_CLOSE,
            USN_REASON_DATA_EXTEND,
            USN_REASON_DATA_EXTEND | USN_REASON_DATA_TRUNCATION,
            USN_REASON_DATA_EXTEND | USN_REASON_DATA_TRUNCATION | USN_REASON_CLOSE,
            USN_REASON_BASIC_INFO_CHANGE,
            USN_REASON_BASIC_INFO_CHANGE | USN_REASON_CLOSE,
            USN_REASON_BASIC_INFO_CHANGE,
            USN_REASON_BASIC_INFO_CHANGE | USN_REASON_CLOSE,
            USN_REASON_HARD_LINK_CHANGE | USN_REASON_CLOSE,
            USN_REASON_HARD_LINK_CHANGE | USN_REASON_CLOSE,
            USN_REASON_STREAM_CHANGE,
            USN_REASON_STREAM_CHANGE | USN_REASON_NAMED_DATA_EXTEND,
            USN_REASON_STREAM_CHANGE | USN_REASON_NAMED_DATA_EXTEND | USN_REASON_CLOSE,
        };

        ExpectReasons(Records, Count, FileRef, Changes, ARRAYSIZE(Changes), "File changes");
    }
    Record = FindRecord(Records, Count, FileRef, USN_REASON_RENAME_OLD_NAME);
    ok(Record && !wcscmp(Record->Name, L"probe.txt"), "Old name record %ls\n", Record ? Record->Name : L"-");
    Record = FindRecord(Records, Count, FileRef, USN_REASON_RENAME_NEW_NAME);
    ok(Record && !wcscmp(Record->Name, L"renamed.txt"), "New name record %ls\n", Record ? Record->Name : L"-");
    for (Index = 0; Index < Count; Index++)
    {
        if (Records[Index].Frn == FileRef && (Records[Index].Reason & USN_REASON_HARD_LINK_CHANGE))
            ok(!wcscmp(Records[Index].Name, L"link.txt") && Records[Index].Parent == DirRef,
               "Link record %08lx %ls parent %I64x\n", Records[Index].Reason, Records[Index].Name,
               Records[Index].Parent);
    }

    ok(ReadJournal(Volume, Data.UsnJournalID, Data.NextUsn, MAXDWORD, TRUE, Records, MAX_TEST_RECORDS,
                   &Count, NULL, NULL), "Reading the close records failed\n");
    for (Index = 0; Index < Count; Index++)
        ok(Records[Index].Reason & USN_REASON_CLOSE, "Close-only read returned %08lx\n", Records[Index].Reason);
    ok(ReadJournal(Volume, Data.UsnJournalID, Data.NextUsn, USN_REASON_RENAME_NEW_NAME, FALSE, Records,
                   MAX_TEST_RECORDS, &Count, NULL, NULL), "Reading the rename records failed\n");
    {
        static const ULONG Renames[] = { USN_REASON_RENAME_NEW_NAME, USN_REASON_RENAME_NEW_NAME | USN_REASON_CLOSE };

        ExpectReasons(Records, Count, FileRef, Renames, ARRAYSIZE(Renames), "Rename mask");
    }
    for (Index = 0; Index < Count; Index++)
        ok(Records[Index].Reason & USN_REASON_RENAME_NEW_NAME, "Masked read returned %08lx\n",
           Records[Index].Reason);

    {
        static const ULONG Open[] = { USN_REASON_DATA_OVERWRITE };
        static const ULONG Closed[] = { USN_REASON_DATA_OVERWRITE, USN_REASON_DATA_OVERWRITE | USN_REASON_CLOSE };
        HANDLE Second;

        File = CreateFileW(NewPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        Second = CreateFileW(NewPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE, "Opening %ls twice failed: %lu\n",
           NewPath, GetLastError());
        ok(WriteFile(File, "K", 1, &Written, NULL), "Overwrite failed: %lu\n", GetLastError());
        CloseHandle(File);
        ok(ReadJournal(Volume, Data.UsnJournalID, NextUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS,
                       &Count, NULL, NULL), "Reading with a handle left failed\n");
        ExpectReasons(Records, Count, FileRef, Open, ARRAYSIZE(Open), "Write with a handle left");
        CloseHandle(Second);
        ok(ReadJournal(Volume, Data.UsnJournalID, NextUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS,
                       &Count, &NextUsn, NULL), "Reading after the last handle failed\n");
        ExpectReasons(Records, Count, FileRef, Closed, ARRAYSIZE(Closed), "Write after the last handle");
    }

    ok(DeleteFileW(NewPath), "DeleteFileW failed: %lu\n", GetLastError());
    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
    ok(ReadJournal(Volume, Data.UsnJournalID, NextUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS,
                   &Count, NULL, NULL), "Reading the deletions failed\n");
    {
        static const ULONG Deleted[] = { USN_REASON_FILE_DELETE | USN_REASON_CLOSE };

        ExpectReasons(Records, Count, FileRef, Deleted, ARRAYSIZE(Deleted), "File deletion");
        ExpectReasons(Records, Count, DirRef, Deleted, ARRAYSIZE(Deleted), "Directory deletion");
    }

    {
        READ_USN_JOURNAL_DATA_V0 Read;
        UCHAR Small[256];
        DWORD Returned = 0;

        ZeroMemory(&Read, sizeof(Read));
        Read.StartUsn = Data.NextUsn;
        Read.ReasonMask = MAXDWORD;
        Read.UsnJournalID = Data.UsnJournalID + 1;
        SetLastError(0xdeadbeef);
        Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small),
                                 &Returned, NULL);
        ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "Read with another journal id: %d, %lu\n",
           Result, GetLastError());
    }

    StopJournal(Volume, Data.UsnJournalID);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}

START_TEST(UsnJournalFileData)
{
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data, After;
    READ_FILE_USN_DATA Versions;
    MFT_ENUM_DATA_V0 Enum;
    PTEST_RECORD Records;
    ULONGLONG DirRef, FileRef;
    ULONG Count, Index;
    USN FileUsn = -1, DirUsn = -1;
    PUCHAR Buffer;
    DWORD Returned, Written, Offset;
    HANDLE Volume, File;
    BOOL FoundFile, FoundDir, Result;
    TEST_RECORD Copy;
    ULONG Calls;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    Buffer = HeapAlloc(GetProcessHeap(), 0, READ_BUFFER_SIZE);
    if (!Records || !Buffer || !StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }

    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusnfile-%lu", VolumeRoot, GetCurrentProcessId());
    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\data.bin", DirPath);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(WriteFile(File, "data", 4, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);
    DirRef = GetPathReference(DirPath);
    FileRef = GetPathReference(FilePath);
    ok(ReadJournal(Volume, Data.UsnJournalID, Data.NextUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS,
                   &Count, NULL, NULL), "Reading the journal failed\n");
    for (Index = 0; Index < Count; Index++)
    {
        if (Records[Index].Frn == FileRef)
            FileUsn = Records[Index].Usn;
        else if (Records[Index].Frn == DirRef)
            DirUsn = Records[Index].Usn;
    }

    File = CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", FilePath, GetLastError());
    Returned = 0;
    ok(DeviceIoControl(File, FSCTL_READ_FILE_USN_DATA, NULL, 0, Buffer, READ_BUFFER_SIZE, &Returned, NULL),
       "FSCTL_READ_FILE_USN_DATA failed: %lu\n", GetLastError());
    if (Returned >= V2_NAME_OFFSET)
    {
        CopyRecord(&Copy, (const USN_RECORD_V2 *)Buffer);
        ok(Returned == Copy.Length, "Returned %lu bytes for a %lu byte record\n", Returned, Copy.Length);
        ok(Copy.Major == 2, "Default record version %u\n", Copy.Major);
        ok(Copy.Frn == FileRef, "File record reference %I64x\n", Copy.Frn);
        ok(Copy.Parent == DirRef, "File record parent %I64x\n", Copy.Parent);
        ok(Copy.Usn == FileUsn, "File record usn %I64d, last journal record %I64d\n", Copy.Usn, FileUsn);
        ok(Copy.Reason == 0 && Copy.TimeStamp.QuadPart == 0 && Copy.SourceInfo == 0 && Copy.SecurityId == 0,
           "File record reason %lx time %I64d source %lx security %lu\n", Copy.Reason, Copy.TimeStamp.QuadPart,
           Copy.SourceInfo, Copy.SecurityId);
        ok(Copy.Attributes == FILE_ATTRIBUTE_ARCHIVE, "File record attributes %lx\n", Copy.Attributes);
        ok(!wcscmp(Copy.Name, L"data.bin"), "File record name %ls\n", Copy.Name);
    }
    else
    {
        ok(FALSE, "FSCTL_READ_FILE_USN_DATA returned %lu bytes\n", Returned);
    }
    Versions.MinMajorVersion = 3;
    Versions.MaxMajorVersion = 3;
    Returned = 0;
    ok(DeviceIoControl(File, FSCTL_READ_FILE_USN_DATA, &Versions, sizeof(Versions), Buffer, READ_BUFFER_SIZE,
                       &Returned, NULL), "Version 3 FSCTL_READ_FILE_USN_DATA failed: %lu\n", GetLastError());
    if (Returned >= FIELD_OFFSET(USN_RECORD_V3, FileName))
    {
        const USN_RECORD_V3 *Record3 = (const USN_RECORD_V3 *)Buffer;
        ULONGLONG Low;

        CopyMemory(&Low, Record3->FileReferenceNumber.Identifier, sizeof(Low));
        ok(Record3->MajorVersion == 3 && Record3->MinorVersion == 0, "Version 3 record is %u.%u\n",
           Record3->MajorVersion, Record3->MinorVersion);
        ok(Low == FileRef, "Version 3 reference %I64x\n", Low);
        ok(Record3->FileNameOffset == FIELD_OFFSET(USN_RECORD_V3, FileName), "Version 3 name offset %u\n",
           Record3->FileNameOffset);
        ok(Record3->RecordLength == USN_ALIGN(FIELD_OFFSET(USN_RECORD_V3, FileName) + Record3->FileNameLength),
           "Version 3 length %lu\n", Record3->RecordLength);
        ok(Record3->Usn == FileUsn, "Version 3 usn %I64d\n", Record3->Usn);
    }
    Versions.MinMajorVersion = 2;
    Versions.MaxMajorVersion = 3;
    Returned = 0;
    ok(DeviceIoControl(File, FSCTL_READ_FILE_USN_DATA, &Versions, sizeof(Versions), Buffer, READ_BUFFER_SIZE,
                       &Returned, NULL), "Version 2..3 FSCTL_READ_FILE_USN_DATA failed: %lu\n", GetLastError());
    ok(Returned >= sizeof(USN_RECORD_COMMON_HEADER) && ((PUSN_RECORD_COMMON_HEADER)Buffer)->MajorVersion == 3,
       "Version 2..3 record is %u\n",
       Returned >= sizeof(USN_RECORD_COMMON_HEADER) ? ((PUSN_RECORD_COMMON_HEADER)Buffer)->MajorVersion : 0);
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(File, FSCTL_READ_FILE_USN_DATA, NULL, 0, Buffer, V2_NAME_OFFSET, &Returned, NULL);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Short file record read: %d, %lu, %lu bytes\n",
       Result, GetLastError(), Returned);
    CloseHandle(File);

    ok(QueryJournal(Volume, &After), "Query failed: %lu\n", GetLastError());
    ok(After.NextUsn == Data.NextUsn + (Count ? (ULONGLONG)(Records[Count - 1].Usn + Records[Count - 1].Length -
                                                            Data.NextUsn) : 0),
       "Reading a file record moved the journal to %I64d\n", After.NextUsn);

    FoundFile = FoundDir = FALSE;
    Enum.StartFileReferenceNumber = 0;
    Enum.LowUsn = 0;
    Enum.HighUsn = After.NextUsn;
    for (Calls = 0; Calls < 4096; Calls++)
    {
        Returned = 0;
        if (!DeviceIoControl(Volume, FSCTL_ENUM_USN_DATA, &Enum, sizeof(Enum), Buffer, READ_BUFFER_SIZE,
                             &Returned, NULL))
        {
            ok(GetLastError() == ERROR_HANDLE_EOF, "FSCTL_ENUM_USN_DATA ended with %lu\n", GetLastError());
            break;
        }
        ok(Returned >= sizeof(ULONGLONG), "Enumeration returned %lu bytes\n", Returned);
        if (Returned < sizeof(ULONGLONG))
            break;
        for (Offset = sizeof(ULONGLONG); Offset + V2_NAME_OFFSET <= Returned;)
        {
            CopyRecord(&Copy, (const USN_RECORD_V2 *)(Buffer + Offset));
            if (Copy.Length < V2_NAME_OFFSET)
                break;
            ok(wcscmp(Copy.Name, L"$UsnJrnl") && wcscmp(Copy.Name, L"$Quota") && wcscmp(Copy.Name, L"$ObjId") &&
               wcscmp(Copy.Name, L"$Reparse") && (Copy.Frn & 0xFFFFFFFFFFFFULL) >= 0x10,
               "Enumerated system file %I64x %ls\n", Copy.Frn, Copy.Name);
            if (Copy.Frn == FileRef)
            {
                FoundFile = TRUE;
                ok(Copy.Major == 2 && Copy.Usn == FileUsn && Copy.Parent == DirRef && Copy.Reason == 0 &&
                   Copy.TimeStamp.QuadPart == 0 && !wcscmp(Copy.Name, L"data.bin"),
                   "Enumerated file: version %u usn %I64d parent %I64x reason %lx time %I64d name %ls\n",
                   Copy.Major, Copy.Usn, Copy.Parent, Copy.Reason, Copy.TimeStamp.QuadPart, Copy.Name);
            }
            else if (Copy.Frn == DirRef)
            {
                FoundDir = TRUE;
                ok(Copy.Usn == DirUsn && Copy.Attributes == FILE_ATTRIBUTE_DIRECTORY,
                   "Enumerated directory: usn %I64d attributes %lx\n", Copy.Usn, Copy.Attributes);
            }
            Offset += Copy.Length;
        }
        Enum.StartFileReferenceNumber = *(PULONGLONG)Buffer;
    }
    ok(FoundFile, "The enumeration did not return the file\n");
    ok(FoundDir, "The enumeration did not return the directory\n");

    FoundFile = FALSE;
    Enum.StartFileReferenceNumber = 0;
    Enum.LowUsn = FileUsn + 1;
    Enum.HighUsn = After.NextUsn;
    for (Calls = 0; Calls < 4096; Calls++)
    {
        Returned = 0;
        if (!DeviceIoControl(Volume, FSCTL_ENUM_USN_DATA, &Enum, sizeof(Enum), Buffer, READ_BUFFER_SIZE,
                             &Returned, NULL) || Returned < sizeof(ULONGLONG))
            break;
        for (Offset = sizeof(ULONGLONG); Offset + V2_NAME_OFFSET <= Returned;)
        {
            CopyRecord(&Copy, (const USN_RECORD_V2 *)(Buffer + Offset));
            if (Copy.Length < V2_NAME_OFFSET)
                break;
            if (Copy.Frn == FileRef)
                FoundFile = TRUE;
            ok(Copy.Usn >= Enum.LowUsn, "Enumeration above %I64d returned usn %I64d\n", Enum.LowUsn, Copy.Usn);
            Offset += Copy.Length;
        }
        Enum.StartFileReferenceNumber = *(PULONGLONG)Buffer;
    }
    ok(!FoundFile, "The enumeration above the file's usn returned it\n");
    {
        MFT_ENUM_DATA_V1 Enum1;
        static const USHORT Ranges[][3] = { { 2, 2, 2 }, { 3, 3, 3 }, { 2, 3, 3 }, { 2, 4, 3 }, { 4, 4, 0 } };

        for (Index = 0; Index < ARRAYSIZE(Ranges); Index++)
        {
            ZeroMemory(&Enum1, sizeof(Enum1));
            Enum1.HighUsn = MAXLONGLONG;
            Enum1.MinMajorVersion = Ranges[Index][0];
            Enum1.MaxMajorVersion = Ranges[Index][1];
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(Volume, FSCTL_ENUM_USN_DATA, &Enum1, sizeof(Enum1), Buffer, READ_BUFFER_SIZE,
                                     &Returned, NULL);
            if (Ranges[Index][2] == 0)
            {
                ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "V1 enumeration %u..%u: %d, %lu\n",
                   Ranges[Index][0], Ranges[Index][1], Result, GetLastError());
                continue;
            }
            ok(Result && Returned >= sizeof(ULONGLONG) + sizeof(USN_RECORD_COMMON_HEADER) &&
               ((PUSN_RECORD_COMMON_HEADER)(Buffer + sizeof(ULONGLONG)))->MajorVersion == Ranges[Index][2],
               "V1 enumeration %u..%u: %d, %lu, %lu bytes, version %u\n", Ranges[Index][0], Ranges[Index][1], Result,
               GetLastError(), Returned, Returned >= sizeof(ULONGLONG) + sizeof(USN_RECORD_COMMON_HEADER) ?
                   ((PUSN_RECORD_COMMON_HEADER)(Buffer + sizeof(ULONGLONG)))->MajorVersion : 0);
        }
    }

    ok(DeleteFileW(FilePath), "DeleteFileW failed: %lu\n", GetLastError());
    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
    StopJournal(Volume, Data.UsnJournalID);
    HeapFree(GetProcessHeap(), 0, Buffer);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}

START_TEST(UsnJournalPage)
{
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH + LONG_NAME_CHARS];
    WCHAR LongName[LONG_NAME_CHARS + 1];
    USN_JOURNAL_DATA_V0 Data;
    PTEST_RECORD Records;
    ULONG Count, Index, Payload, Total, Crossings, Misplaced, FileIndex;
    USN End;
    HANDLE Volume, File;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    if (!Records || !StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }

    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusnpage-%lu", VolumeRoot, GetCurrentProcessId());
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    for (Index = 0; Index < LONG_NAME_CHARS; Index++)
        LongName[Index] = L'a' + Index % 26;
    LongName[LONG_NAME_CHARS] = UNICODE_NULL;
    for (FileIndex = 0; FileIndex < 12; FileIndex++)
    {
        LongName[0] = L'A' + FileIndex;
        StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\%ls", DirPath, LongName);
        File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(File != INVALID_HANDLE_VALUE, "Creating file %lu failed: %lu\n", FileIndex, GetLastError());
        CloseHandle(File);
    }

    ok(ReadJournal(Volume, Data.UsnJournalID, Data.NextUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS,
                   &Count, NULL, &Payload), "Reading the journal failed\n");
    Total = Crossings = Misplaced = 0;
    for (Index = 0; Index < Count; Index++)
    {
        Total += Records[Index].Length;
        if (Index + 1 == Count)
            break;
        End = Records[Index].Usn + Records[Index].Length;
        if ((ULONG)(End % USN_PAGE_SIZE) + Records[Index + 1].Length > USN_PAGE_SIZE)
        {
            Crossings++;
            if (Records[Index + 1].Usn != (End + USN_PAGE_SIZE - 1) / USN_PAGE_SIZE * USN_PAGE_SIZE)
                Misplaced++;
        }
        else if (Records[Index + 1].Usn != End)
        {
            Misplaced++;
        }
    }
    ok(Count >= 24, "Read %lu records\n", Count);
    ok(Crossings > 0, "No record reached a page end\n");
    ok(Misplaced == 0, "%lu records were not at their expected usn\n", Misplaced);
    ok(Payload == Total, "Reads returned %lu record bytes for %lu\n", Payload, Total);

    for (FileIndex = 0; FileIndex < 12; FileIndex++)
    {
        LongName[0] = L'A' + FileIndex;
        StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\%ls", DirPath, LongName);
        ok(DeleteFileW(FilePath), "Deleting file %lu failed: %lu\n", FileIndex, GetLastError());
    }
    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
    StopJournal(Volume, Data.UsnJournalID);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}

static
VOID
CheckCloseFilter(HANDLE Volume, HANDLE Query, PUCHAR Buffer, LPOVERLAPPED Overlapped)
{
    USN_JOURNAL_DATA_V0 Data;
    READ_USN_JOURNAL_DATA_V0 Read = {0};
    BY_HANDLE_FILE_INFORMATION Info;
    ULONGLONG Reference = 0;
    WCHAR Path[MAX_PATH];
    DWORD Returned, Wait;
    BOOL Result;
    HANDLE File;

    if (!QueryJournal(Query, &Data))
    {
        ok(FALSE, "Query before filtered read failed: %lu\n", GetLastError());
        return;
    }
    Read.StartUsn = Data.NextUsn;
    Read.UsnJournalID = Data.UsnJournalID;
    Read.ReasonMask = USN_REASON_FILE_CREATE | USN_REASON_CLOSE;
    Read.ReturnOnlyOnClose = TRUE;
    Read.BytesToWaitFor = 1;
    ResetEvent(Overlapped->hEvent);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, Overlapped);
    if (Result || GetLastError() != ERROR_IO_PENDING)
    {
        ok(FALSE, "Filtered read did not wait: %d, %lu\n", Result, GetLastError());
        return;
    }

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%lsusnclose-%lu.tmp", VolumeRoot, GetCurrentProcessId());
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        CancelIoEx(Volume, Overlapped);
        GetOverlappedResult(Volume, Overlapped, &Returned, TRUE);
        return;
    }
    Result = GetFileInformationByHandle(File, &Info);
    ok(Result, "Querying file reference failed: %lu\n", GetLastError());
    if (Result)
        Reference = ((ULONGLONG)Info.nFileIndexHigh << 32) | Info.nFileIndexLow;
    Wait = WaitForSingleObject(Overlapped->hEvent, 100);
    ok(Wait == WAIT_TIMEOUT, "Filtered read finished while the file was open: %lu\n", Wait);
    ok(CloseHandle(File), "Closing %ls failed: %lu\n", Path, GetLastError());
    Wait = WaitForSingleObject(Overlapped->hEvent, 30000);
    ok(Wait == WAIT_OBJECT_0, "Filtered read did not complete after close: %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        CancelIoEx(Volume, Overlapped);
    Returned = 0;
    Result = GetOverlappedResult(Volume, Overlapped, &Returned, TRUE);
    ok(Result && Returned > sizeof(USN) + V2_NAME_OFFSET,
       "Filtered read returned %d, %lu bytes, error %lu\n", Result, Returned, GetLastError());
    if (Result && Returned > sizeof(USN) + V2_NAME_OFFSET)
    {
        const USN_RECORD_V2 *Record = (const USN_RECORD_V2 *)(Buffer + sizeof(USN));

        ok(Record->MajorVersion == 2 && Record->RecordLength == Returned - sizeof(USN) &&
           Record->FileReferenceNumber == Reference && Record->Usn > Data.NextUsn &&
           Record->Reason == (USN_REASON_FILE_CREATE | USN_REASON_FILE_DELETE | USN_REASON_CLOSE),
           "Unexpected close record: %I64x %I64d %08lx\n", Record->FileReferenceNumber, Record->Usn, Record->Reason);
    }
}

/* Returns TRUE once it has deleted the journal itself */
static
BOOL
CheckWaitingReads(_In_ HANDLE Volume,
                  _In_ HANDLE Query,
                  _Inout_ PUSN_JOURNAL_DATA_V0 Data,
                  _Out_writes_bytes_(READ_BUFFER_SIZE) PUCHAR Buffer,
                  _Inout_ LPOVERLAPPED Overlapped)
{
    WCHAR FilePath[MAX_PATH];
    READ_USN_JOURNAL_DATA_V0 Read;
    ULONGLONG FileRef;
    DWORD Returned, Wait;
    HANDLE File;
    BOOL Result, Pending;

    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = Data->NextUsn;
    Read.ReasonMask = MAXDWORD;
    Read.BytesToWaitFor = 1;
    Read.UsnJournalID = Data->UsnJournalID;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, Overlapped);
    Pending = !Result && GetLastError() == ERROR_IO_PENDING;
    ok(Pending, "Waiting read: %d, %lu\n", Result, GetLastError());
    if (!Pending)
        return FALSE;
    SetLastError(0xdeadbeef);
    Result = GetOverlappedResult(Volume, Overlapped, &Returned, FALSE);
    ok(!Result && GetLastError() == ERROR_IO_INCOMPLETE, "Waiting read before a change: %d, %lu\n",
       Result, GetLastError());

    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%lsusnwait-%lu.txt", VolumeRoot, GetCurrentProcessId());
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FilePath, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        CancelIoEx(Volume, Overlapped);
        GetOverlappedResult(Volume, Overlapped, &Returned, TRUE);
        return FALSE;
    }
    CloseHandle(File);
    FileRef = GetPathReference(FilePath);
    /* The bound only keeps a broken implementation from hanging the test */
    Wait = WaitForSingleObject(Overlapped->hEvent, 30000);
    ok(Wait == WAIT_OBJECT_0, "The waiting read did not complete: %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        CancelIoEx(Volume, Overlapped);
    Returned = 0;
    Result = GetOverlappedResult(Volume, Overlapped, &Returned, TRUE);
    ok(Result, "Waiting read failed: %lu\n", GetLastError());
    ok(Returned > sizeof(USN) + V2_NAME_OFFSET, "Waiting read returned %lu bytes\n", Returned);
    if (Result && Returned > sizeof(USN) + V2_NAME_OFFSET)
    {
        const USN_RECORD_V2 *Record = (const USN_RECORD_V2 *)(Buffer + sizeof(USN));

        ok(Record->FileReferenceNumber == FileRef && Record->Reason == USN_REASON_FILE_CREATE,
           "Waiting read returned %I64x %08lx\n", Record->FileReferenceNumber, Record->Reason);
        ok(Record->Usn == Data->NextUsn, "Waiting read returned usn %I64d for %I64d\n",
           Record->Usn, Data->NextUsn);
    }

    CheckCloseFilter(Volume, Query, Buffer, Overlapped);
    ok(QueryJournal(Query, Data), "Query failed: %lu\n", GetLastError());
    ResetEvent(Overlapped->hEvent);
    Read.StartUsn = Data->NextUsn;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, Overlapped);
    ok(!Result && GetLastError() == ERROR_IO_PENDING, "Second waiting read: %d, %lu\n", Result, GetLastError());
    ok(CancelIoEx(Volume, Overlapped), "CancelIoEx failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = GetOverlappedResult(Volume, Overlapped, &Returned, TRUE);
    ok(!Result && GetLastError() == ERROR_OPERATION_ABORTED, "Cancelled read: %d, %lu\n", Result, GetLastError());

    Read.BytesToWaitFor = 0;
    ResetEvent(Overlapped->hEvent);
    Returned = 0;
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, Overlapped);
    if (!Result && GetLastError() == ERROR_IO_PENDING)
        Result = GetOverlappedResult(Volume, Overlapped, &Returned, TRUE);
    ok(Result && Returned == sizeof(USN) && *(USN *)Buffer == Read.StartUsn,
       "Read without waiting: %d, %lu bytes, next %I64d\n", Result, Returned, Result ? *(USN *)Buffer : -1);

    ok(DeleteFileW(FilePath), "DeleteFileW failed: %lu\n", GetLastError());
    ok(QueryJournal(Query, Data), "Query failed: %lu\n", GetLastError());
    ResetEvent(Overlapped->hEvent);
    Read.StartUsn = Data->NextUsn;
    Read.BytesToWaitFor = 1;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, Overlapped);
    ok(!Result && GetLastError() == ERROR_IO_PENDING, "Waiting read before delete: %d, %lu\n", Result,
       GetLastError());
    StopJournal(Query, Data->UsnJournalID);
    Wait = WaitForSingleObject(Overlapped->hEvent, 30000);
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = GetOverlappedResult(Volume, Overlapped, &Returned, FALSE);
    ok(Wait == WAIT_OBJECT_0 && !Result && GetLastError() == ERROR_JOURNAL_DELETE_IN_PROGRESS && Returned == 0,
       "Waiting read after delete: wait %lu, %d, %lu, %lu bytes\n", Wait, Result, GetLastError(), Returned);
    if (Wait != WAIT_OBJECT_0)
    {
        CancelIoEx(Volume, Overlapped);
        GetOverlappedResult(Volume, Overlapped, &Returned, TRUE);
    }
    return TRUE;
}

static
BOOL
ControlJournalVolume(HANDLE Volume, ULONG Code)
{
    OVERLAPPED Operation = {0};
    DWORD Returned, Wait;
    BOOL Result;

    Operation.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Operation.hEvent != NULL, "Control event failed: %lu\n", GetLastError());
    if (!Operation.hEvent)
        return FALSE;
    Result = DeviceIoControl(Volume, Code, NULL, 0, NULL, 0, &Returned, &Operation);
    if (!Result && GetLastError() == ERROR_IO_PENDING)
    {
        Wait = WaitForSingleObject(Operation.hEvent, 30000);
        ok(Wait == WAIT_OBJECT_0, "Volume control %08lx did not finish: %lu\n", Code, Wait);
        if (Wait != WAIT_OBJECT_0)
            CancelIoEx(Volume, &Operation);
        Result = GetOverlappedResult(Volume, &Operation, &Returned, TRUE);
    }
    ok(Result, "Volume control %08lx failed: %lu\n", Code, GetLastError());
    CloseHandle(Operation.hEvent);
    return Result;
}

static
VOID
CheckReadOnLock(HANDLE Volume, const USN_JOURNAL_DATA_V0 *Data, PUCHAR Buffer)
{
    READ_USN_JOURNAL_DATA_V0 Read = {0};
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Event;
    BOOL Locked;
    DWORD Wait;

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "Read event failed: %lu\n", GetLastError());
    if (!Event)
        return;
    Read.StartUsn = Data->NextUsn;
    Read.ReasonMask = USN_REASON_FILE_CREATE;
    Read.BytesToWaitFor = 1;
    Read.UsnJournalID = Data->UsnJournalID;
    Status = NtFsControlFile(Volume, Event, NULL, NULL, &Io, FSCTL_READ_USN_JOURNAL,
                             &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE);
    ok(Status == STATUS_PENDING, "Waiting for a journal entry returned %08lx\n", Status);
    if (Status == STATUS_PENDING)
    {
        Locked = ControlJournalVolume(Volume, FSCTL_LOCK_VOLUME);
        Wait = WaitForSingleObject(Event, Locked ? 5000 : 0);
        if (Locked)
        {
            ok(Wait == WAIT_OBJECT_0, "Journal read still pending after lock: %lu\n", Wait);
            if (Wait == WAIT_OBJECT_0)
            {
                ok(Io.Status == STATUS_VOLUME_DISMOUNTED && !Io.Information,
                   "Read at lock returned %08lx, %Iu bytes\n", Io.Status, (size_t)Io.Information);
            }
            ControlJournalVolume(Volume, FSCTL_UNLOCK_VOLUME);
        }
        if (Wait != WAIT_OBJECT_0)
        {
            CancelIoEx(Volume, NULL);
            WaitForSingleObject(Event, INFINITE);
        }
    }
    CloseHandle(Event);
}

START_TEST(UsnJournalLock)
{
    USN_JOURNAL_DATA_V0 Data, Current;
    HANDLE Volume, Query;
    PUCHAR Buffer;
    BOOL Result;

    if (!FindTestVolume())
        return;
    Query = OpenVolume(FALSE);
    if (Query == INVALID_HANDLE_VALUE)
        return;
    if (!StartJournal(Query, &Data))
    {
        CloseHandle(Query);
        return;
    }
    Volume = OpenVolume(TRUE);
    CloseHandle(Query);
    if (Volume != INVALID_HANDLE_VALUE)
    {
        Buffer = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)READ_BUFFER_SIZE);
        ok(Buffer != NULL, "Allocating the read buffer failed\n");
        if (Buffer)
        {
            CheckReadOnLock(Volume, &Data, Buffer);
            HeapFree(GetProcessHeap(), 0, Buffer);
        }
        CloseHandle(Volume);
    }
    Query = OpenVolume(FALSE);
    if (Query == INVALID_HANDLE_VALUE)
        return;
    Result = QueryJournal(Query, &Current);
    ok(Result, "Journal after lock failed: %lu\n", GetLastError());
    if (Result)
    {
        ok(Current.UsnJournalID == Data.UsnJournalID, "Journal ID changed from %I64u to %I64u\n",
           Data.UsnJournalID, Current.UsnJournalID);
        if (Current.UsnJournalID == Data.UsnJournalID)
            StopJournal(Query, Data.UsnJournalID);
    }
    CloseHandle(Query);
}

START_TEST(UsnJournalWait)
{
    USN_JOURNAL_DATA_V0 Data;
    OVERLAPPED Overlapped;
    PUCHAR Buffer;
    HANDLE Volume, Query;

    if (!FindTestVolume())
        return;
    Query = OpenVolume(FALSE);
    if (Query == INVALID_HANDLE_VALUE)
        return;
    Volume = OpenVolume(TRUE);
    Buffer = HeapAlloc(GetProcessHeap(), 0, READ_BUFFER_SIZE);
    if (Volume == INVALID_HANDLE_VALUE || !Buffer || !StartJournal(Query, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        if (Volume != INVALID_HANDLE_VALUE)
            CloseHandle(Volume);
        CloseHandle(Query);
        return;
    }

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Overlapped.hEvent != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (!Overlapped.hEvent || !CheckWaitingReads(Volume, Query, &Data, Buffer, &Overlapped))
        StopJournal(Query, Data.UsnJournalID);
    if (Overlapped.hEvent)
        CloseHandle(Overlapped.hEvent);
    HeapFree(GetProcessHeap(), 0, Buffer);
    CloseHandle(Volume);
    CloseHandle(Query);
}

static
VOID
ExpectSession(_In_ HANDLE Volume,
              _In_ ULONGLONG JournalId,
              _Inout_ USN *NextUsn,
              _In_ ULONGLONG Frn,
              _In_ PTEST_RECORD Records,
              _In_reads_(ExpectedCount) const ULONG *Expected,
              _In_ ULONG ExpectedCount,
              _In_ PCSTR What)
{
    ULONG Count;

    ok(ReadJournal(Volume, JournalId, *NextUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, NextUsn, NULL),
       "%s: reading the journal failed\n", What);
    ExpectReasons(Records, Count, Frn, Expected, ExpectedCount, What);
}

#define EXPECT_SESSION(What, ...) \
    do \
    { \
        static const ULONG Expected[] = { __VA_ARGS__ }; \
        ExpectSession(Volume, Data.UsnJournalID, &Next, FileRef, Records, Expected, ARRAYSIZE(Expected), What); \
    } while (0)

START_TEST(UsnJournalMetadata)
{
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH], StreamPath[MAX_PATH], NewPath[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data;
    PTEST_RECORD Records;
    ULONGLONG FileRef;
    USN Next;
    HANDLE Volume, File;
    DWORD Written, Returned;
    BOOL Result;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    if (!Records || !StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }
    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusnmeta-%lu", VolumeRoot, GetCurrentProcessId());
    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\meta.txt", DirPath);
    StringCchPrintfW(NewPath, ARRAYSIZE(NewPath), L"%ls\\moved.txt", DirPath);
    StringCchPrintfW(StreamPath, ARRAYSIZE(StreamPath), L"%ls:side", FilePath);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(WriteFile(File, "content", 7, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);
    FileRef = GetPathReference(FilePath);
    Next = Data.NextUsn;
    EXPECT_SESSION("Create", USN_REASON_FILE_CREATE, USN_REASON_FILE_CREATE | USN_REASON_DATA_EXTEND,
                   USN_REASON_CLOSE | USN_REASON_FILE_CREATE | USN_REASON_DATA_EXTEND);

    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    SetFilePointer(File, 5, NULL, FILE_BEGIN);
    ok(WriteFile(File, "XXXXX", 5, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);
    EXPECT_SESSION("Overwrite and extend", USN_REASON_DATA_OVERWRITE | USN_REASON_DATA_EXTEND,
                   USN_REASON_CLOSE | USN_REASON_DATA_OVERWRITE | USN_REASON_DATA_EXTEND);

    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CREATE_ALWAYS failed: %lu\n", GetLastError());
    CloseHandle(File);
    EXPECT_SESSION("Create always", USN_REASON_DATA_TRUNCATION, USN_REASON_CLOSE | USN_REASON_DATA_TRUNCATION);

    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(WriteFile(File, "content", 7, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "TRUNCATE_EXISTING failed: %lu\n", GetLastError());
    CloseHandle(File);
    EXPECT_SESSION("Write then truncate existing", USN_REASON_DATA_EXTEND, USN_REASON_CLOSE | USN_REASON_DATA_EXTEND,
                   USN_REASON_DATA_TRUNCATION, USN_REASON_CLOSE | USN_REASON_DATA_TRUNCATION);

    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CREATE_ALWAYS on the empty file failed: %lu\n", GetLastError());
    CloseHandle(File);
    EXPECT_SESSION("Create always on an empty file", USN_REASON_DATA_TRUNCATION,
                   USN_REASON_CLOSE | USN_REASON_DATA_TRUNCATION);

    {
        struct { FILE_FULL_EA_INFORMATION Ea; CHAR Rest[16]; } Buffer = { { 0 } };
        IO_STATUS_BLOCK Io;
        NTSTATUS Status;

        File = CreateFileW(FilePath, FILE_WRITE_EA | SYNCHRONIZE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        Buffer.Ea.EaNameLength = 4;
        Buffer.Ea.EaValueLength = 5;
        memcpy(Buffer.Ea.EaName, "TEST\0value", 10);
        Status = NtSetEaFile(File, &Io, &Buffer, FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + 10);
        ok(Status == STATUS_SUCCESS, "NtSetEaFile failed: %lx\n", Status);
        CloseHandle(File);
        EXPECT_SESSION("Extended attributes", USN_REASON_EA_CHANGE, USN_REASON_CLOSE | USN_REASON_EA_CHANGE);
    }
    {
        PSECURITY_DESCRIPTOR Descriptor;

        ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;FA;;;WD)", SDDL_REVISION_1, &Descriptor,
                                                                NULL), "SDDL failed: %lu\n", GetLastError());
        ok(SetFileSecurityW(FilePath, DACL_SECURITY_INFORMATION, Descriptor), "SetFileSecurityW failed: %lu\n",
           GetLastError());
        LocalFree(Descriptor);
        EXPECT_SESSION("Security", USN_REASON_SECURITY_CHANGE, USN_REASON_CLOSE | USN_REASON_SECURITY_CHANGE);
    }

    File = CreateFileW(FilePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(DeviceIoControl(File, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Returned, NULL), "FSCTL_SET_SPARSE failed: %lu\n",
       GetLastError());
    CloseHandle(File);
    EXPECT_SESSION("Sparse", USN_REASON_BASIC_INFO_CHANGE, USN_REASON_CLOSE | USN_REASON_BASIC_INFO_CHANGE);

    File = CreateFileW(FilePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    {
        USHORT Format = COMPRESSION_FORMAT_DEFAULT;

        Result = DeviceIoControl(File, FSCTL_SET_COMPRESSION, &Format, sizeof(Format), NULL, 0, &Returned, NULL);
        ok(Result, "FSCTL_SET_COMPRESSION failed: %lu\n", GetLastError());
    }
    CloseHandle(File);
    EXPECT_SESSION("Compression", USN_REASON_COMPRESSION_CHANGE, USN_REASON_CLOSE | USN_REASON_COMPRESSION_CHANGE);

    File = CreateFileW(FilePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    {
        FILE_OBJECTID_BUFFER ObjectId;

        ok(DeviceIoControl(File, FSCTL_CREATE_OR_GET_OBJECT_ID, NULL, 0, &ObjectId, sizeof(ObjectId), &Returned,
                           NULL), "FSCTL_CREATE_OR_GET_OBJECT_ID failed: %lu\n", GetLastError());
    }
    CloseHandle(File);
    EXPECT_SESSION("Object id", USN_REASON_OBJECT_ID_CHANGE, USN_REASON_CLOSE | USN_REASON_OBJECT_ID_CHANGE);

    File = CreateFileW(FilePath, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    {
        FILETIME Time = { 0x12345678, 0x01d00000 };

        ok(SetFileTime(File, NULL, NULL, &Time), "SetFileTime failed: %lu\n", GetLastError());
    }
    CloseHandle(File);
    EXPECT_SESSION("File time", USN_REASON_BASIC_INFO_CHANGE, USN_REASON_CLOSE | USN_REASON_BASIC_INFO_CHANGE);

    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    SetFilePointer(File, 0, NULL, FILE_END);
    ok(WriteFile(File, "more", 4, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    {
        USN CloseUsn = -1;
        USN_JOURNAL_DATA_V0 Now;

        Returned = 0;
        Result = DeviceIoControl(File, FSCTL_WRITE_USN_CLOSE_RECORD, NULL, 0, &CloseUsn, sizeof(CloseUsn), &Returned,
                                 NULL);
        ok(Result && Returned == sizeof(CloseUsn), "FSCTL_WRITE_USN_CLOSE_RECORD: %d, %lu, %lu bytes\n", Result,
           GetLastError(), Returned);
        ok(QueryJournal(Volume, &Now), "Query failed: %lu\n", GetLastError());
        ok(CloseUsn == Now.NextUsn - USN_ALIGN(V2_NAME_OFFSET + 8 * sizeof(WCHAR)),
           "The close record is at %I64d, the journal ends at %I64d\n", CloseUsn, Now.NextUsn);
    }
    ok(WriteFile(File, "more", 4, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);
    EXPECT_SESSION("Close record", USN_REASON_DATA_EXTEND, USN_REASON_CLOSE | USN_REASON_DATA_EXTEND,
                   USN_REASON_DATA_EXTEND, USN_REASON_CLOSE | USN_REASON_DATA_EXTEND);

    File = CreateFileW(StreamPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", StreamPath, GetLastError());
    CloseHandle(File);
    EXPECT_SESSION("Empty stream", USN_REASON_STREAM_CHANGE, USN_REASON_CLOSE | USN_REASON_STREAM_CHANGE);
    File = CreateFileW(StreamPath, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(WriteFile(File, "side", 4, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    ok(WriteFile(File, "side", 4, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    ok(WriteFile(File, "S", 1, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    SetFilePointer(File, 2, NULL, FILE_BEGIN);
    SetEndOfFile(File);
    CloseHandle(File);
    EXPECT_SESSION("Stream data", USN_REASON_NAMED_DATA_EXTEND,
                   USN_REASON_NAMED_DATA_EXTEND | USN_REASON_NAMED_DATA_OVERWRITE,
                   USN_REASON_NAMED_DATA_EXTEND | USN_REASON_NAMED_DATA_OVERWRITE | USN_REASON_NAMED_DATA_TRUNCATION,
                   USN_REASON_CLOSE | USN_REASON_NAMED_DATA_EXTEND | USN_REASON_NAMED_DATA_OVERWRITE |
                       USN_REASON_NAMED_DATA_TRUNCATION);
    File = CreateFileW(StreamPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Overwriting %ls failed: %lu\n", StreamPath, GetLastError());
    CloseHandle(File);
    EXPECT_SESSION("Stream overwrite", USN_REASON_NAMED_DATA_TRUNCATION,
                   USN_REASON_CLOSE | USN_REASON_NAMED_DATA_TRUNCATION);
    ok(DeleteFileW(StreamPath), "Deleting %ls failed: %lu\n", StreamPath, GetLastError());
    EXPECT_SESSION("Stream delete", USN_REASON_STREAM_CHANGE, USN_REASON_CLOSE | USN_REASON_STREAM_CHANGE);

    File = CreateFileW(FilePath, GENERIC_WRITE | DELETE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(WriteFile(File, "W", 1, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    {
        struct { FILE_RENAME_INFO Info; WCHAR Name[MAX_PATH]; } Rename = { { 0 } };

        Rename.Info.FileNameLength = (DWORD)(wcslen(NewPath) * sizeof(WCHAR));
        memcpy(Rename.Info.FileName, NewPath, Rename.Info.FileNameLength + sizeof(WCHAR));
        ok(SetFileInformationByHandle(File, FileRenameInfo, &Rename, sizeof(Rename)), "Rename failed: %lu\n",
           GetLastError());
    }
    ok(WriteFile(File, "W", 1, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);
    EXPECT_SESSION("Write rename write", USN_REASON_DATA_OVERWRITE,
                   USN_REASON_DATA_OVERWRITE | USN_REASON_RENAME_OLD_NAME,
                   USN_REASON_DATA_OVERWRITE | USN_REASON_RENAME_NEW_NAME,
                   USN_REASON_CLOSE | USN_REASON_DATA_OVERWRITE | USN_REASON_RENAME_NEW_NAME);

    File = CreateFileW(NewPath, GENERIC_WRITE | DELETE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(WriteFile(File, "W", 1, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    {
        FILE_DISPOSITION_INFO Disposition = { TRUE };

        ok(SetFileInformationByHandle(File, FileDispositionInfo, &Disposition, sizeof(Disposition)),
           "Disposition failed: %lu\n", GetLastError());
    }
    CloseHandle(File);
    EXPECT_SESSION("Write then delete", USN_REASON_DATA_OVERWRITE,
                   USN_REASON_CLOSE | USN_REASON_DATA_OVERWRITE | USN_REASON_FILE_DELETE);

    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
    StopJournal(Volume, Data.UsnJournalID);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}

/* Data changed through a mapped view and flushed is recorded as an overwrite */
START_TEST(UsnJournalMapped)
{
    static const ULONG Expected[] = { USN_REASON_DATA_OVERWRITE, USN_REASON_DATA_OVERWRITE | USN_REASON_CLOSE };
    WCHAR FilePath[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data;
    UCHAR Block[4096];
    PTEST_RECORD Records;
    ULONGLONG FileRef;
    HANDLE Volume, File, Mapping;
    PUCHAR View;
    DWORD Written;
    ULONG Count;
    USN Start;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    if (!Records || !StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }

    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%lsusnmap-%lu.bin", VolumeRoot, GetCurrentProcessId());
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        FillMemory(Block, sizeof(Block), 'a');
        ok(WriteFile(File, Block, sizeof(Block), &Written, NULL) && Written == sizeof(Block),
           "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
        FileRef = GetPathReference(FilePath);
        ok(QueryJournal(Volume, &Data), "Query failed: %lu\n", GetLastError());
        Start = Data.NextUsn;

        File = CreateFileW(FilePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", FilePath, GetLastError());
        Mapping = File != INVALID_HANDLE_VALUE ? CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL) : NULL;
        ok(Mapping != NULL, "CreateFileMappingW failed: %lu\n", GetLastError());
        View = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, 0) : NULL;
        ok(View != NULL, "MapViewOfFile failed: %lu\n", GetLastError());
        if (View)
        {
            View[0] = 'b';
            ok(FlushViewOfFile(View, 0), "FlushViewOfFile failed: %lu\n", GetLastError());
            if (ReadJournal(Volume, Data.UsnJournalID, Start, MAXDWORD, 0, Records, MAX_TEST_RECORDS, &Count, NULL,
                            NULL))
            {
                ExpectReasons(Records, Count, FileRef, Expected, 1, "Flushed change through a mapped view");
            }
            ok(UnmapViewOfFile(View), "UnmapViewOfFile failed: %lu\n", GetLastError());
        }
        if (Mapping)
            CloseHandle(Mapping);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);

        if (ReadJournal(Volume, Data.UsnJournalID, Start, MAXDWORD, 0, Records, MAX_TEST_RECORDS, &Count, NULL, NULL))
            ExpectReasons(Records, Count, FileRef, Expected, ARRAYSIZE(Expected), "Change through a mapped view");
        ok(DeleteFileW(FilePath), "DeleteFileW failed: %lu\n", GetLastError());
    }

    StopJournal(Volume, Data.UsnJournalID);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}
