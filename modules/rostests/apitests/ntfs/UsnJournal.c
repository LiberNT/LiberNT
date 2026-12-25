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

static
BOOL
RemountVolume(VOID)
{
    DWORD Returned;
    HANDLE Volume;
    BOOL Done;

    Volume = CreateFileW(VolumePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = DeviceIoControl(Volume, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &Returned, NULL) &&
           DeviceIoControl(Volume, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Returned, NULL);
    CloseHandle(Volume);
    return Done;
}

static
BOOL
ReadFileUsn(_In_ HANDLE File, _Out_ PTEST_RECORD Record)
{
    UCHAR Buffer[1024];
    DWORD Returned = 0;

    ZeroMemory(Record, sizeof(*Record));
    if (!DeviceIoControl(File, FSCTL_READ_FILE_USN_DATA, NULL, 0, Buffer, sizeof(Buffer), &Returned, NULL) ||
        Returned < V2_NAME_OFFSET)
    {
        return FALSE;
    }
    CopyRecord(Record, (const USN_RECORD_V2 *)Buffer);
    return TRUE;
}

static
BOOL
ReadFileRecordSiUsn(_In_ HANDLE Volume, _In_ ULONGLONG FileReference, _Out_ USN *Usn)
{
    NTFS_FILE_RECORD_INPUT_BUFFER Input;
    UCHAR Buffer[sizeof(NTFS_FILE_RECORD_OUTPUT_BUFFER) + 1024];
    PNTFS_FILE_RECORD_OUTPUT_BUFFER Output = (PNTFS_FILE_RECORD_OUTPUT_BUFFER)Buffer;
    DWORD Returned = 0;
    USHORT Offset;

    ZeroMemory(Usn, sizeof(*Usn));
    Input.FileReferenceNumber.QuadPart = FileReference;
    if (!DeviceIoControl(Volume, FSCTL_GET_NTFS_FILE_RECORD, &Input, sizeof(Input), Buffer, sizeof(Buffer),
                         &Returned, NULL) ||
        Output->FileRecordLength < 0x40)
        return FALSE;
    Offset = *(PUSHORT)(Output->FileRecordBuffer + 0x14);
    while (Offset + 8 <= Output->FileRecordLength)
    {
        ULONG Type = *(PULONG)(Output->FileRecordBuffer + Offset);
        ULONG Length = *(PULONG)(Output->FileRecordBuffer + Offset + 4);

        if (Type == 0xFFFFFFFF || Length < 8 || Offset + Length > Output->FileRecordLength)
            break;
        if (Type == 0x10)
        {
            PUCHAR Attr = Output->FileRecordBuffer + Offset;

            if (Attr[8] == 0 && *(PULONG)(Attr + 0x10) >= 0x48)
            {
                CopyMemory(Usn, Attr + *(PUSHORT)(Attr + 0x14) + 0x40, sizeof(*Usn));
                return TRUE;
            }
            return FALSE;
        }
        Offset = (USHORT)(Offset + Length);
    }
    return FALSE;
}

static
BOOL
FileRecordHasName(_In_ HANDLE Volume, _In_ ULONGLONG FileReference, _In_ PCWSTR ExpectedName,
                  _Out_opt_ PUSHORT Links)
{
    NTFS_FILE_RECORD_INPUT_BUFFER Input;
    UCHAR Buffer[sizeof(NTFS_FILE_RECORD_OUTPUT_BUFFER) + 1024];
    PNTFS_FILE_RECORD_OUTPUT_BUFFER Output = (PNTFS_FILE_RECORD_OUTPUT_BUFFER)Buffer;
    DWORD Returned = 0;
    USHORT Offset;
    PUCHAR Record;
    ULONG ExpectedChars = (ULONG)wcslen(ExpectedName);

    if (Links)
        *Links = 0;
    Input.FileReferenceNumber.QuadPart = FileReference;
    if (!DeviceIoControl(Volume, FSCTL_GET_NTFS_FILE_RECORD, &Input, sizeof(Input), Buffer, sizeof(Buffer),
                         &Returned, NULL))
    {
        return FALSE;
    }
    Record = Output->FileRecordBuffer;
    if (Links)
        *Links = *(PUSHORT)(Record + 0x12);
    Offset = *(PUSHORT)(Record + 0x14);
    while (Offset + 8 <= Output->FileRecordLength)
    {
        ULONG Type = *(PULONG)(Record + Offset);
        ULONG Length = *(PULONG)(Record + Offset + 4);
        PUCHAR Attr = Record + Offset;

        if (Type == 0xFFFFFFFF || Length < 8 || Offset + Length > Output->FileRecordLength)
            break;
        if (Type == 0x30 && Attr[8] == 0)
        {
            PUCHAR Value = Attr + *(PUSHORT)(Attr + 0x14);
            ULONG Chars = Value[0x40];

            if (Chars == ExpectedChars &&
                RtlCompareMemory(Value + 0x42, ExpectedName, Chars * sizeof(WCHAR)) == Chars * sizeof(WCHAR))
            {
                return TRUE;
            }
        }
        Offset = (USHORT)(Offset + Length);
    }
    return FALSE;
}

static
BOOL
SameRecord(_In_ const TEST_RECORD *Left, _In_ const TEST_RECORD *Right)
{
    return Left->Length == Right->Length && Left->Major == Right->Major && Left->Minor == Right->Minor &&
           Left->Frn == Right->Frn && Left->Parent == Right->Parent && Left->Usn == Right->Usn &&
           Left->TimeStamp.QuadPart == Right->TimeStamp.QuadPart && Left->Reason == Right->Reason &&
           Left->SourceInfo == Right->SourceInfo && Left->SecurityId == Right->SecurityId &&
           Left->Attributes == Right->Attributes && Left->NameLength == Right->NameLength &&
           Left->NameOffset == Right->NameOffset && !wcscmp(Left->Name, Right->Name);
}

static
VOID
CheckChangeRecord(_In_opt_ const TEST_RECORD *Record,
                  _In_ ULONGLONG Parent,
                  _In_ PCWSTR Name,
                  _In_ ULONG Attributes,
                  _In_ PCSTR What)
{
    ULONG NameBytes = (ULONG)wcslen(Name) * sizeof(WCHAR);

    ok(Record != NULL, "%s: no record\n", What);
    if (!Record)
        return;
    ok(Record->Major == 2 && Record->Minor == 0, "%s: version %u.%u\n", What, Record->Major, Record->Minor);
    ok(Record->Length == USN_ALIGN(V2_NAME_OFFSET + NameBytes), "%s: length %lu for %lu name bytes\n", What,
       Record->Length, NameBytes);
    ok(Record->NameOffset == V2_NAME_OFFSET, "%s: name offset %u\n", What, Record->NameOffset);
    ok(Record->NameLength == NameBytes, "%s: name length %u, expected %lu\n", What, Record->NameLength, NameBytes);
    ok(!wcscmp(Record->Name, Name), "%s: name %ls, expected %ls\n", What, Record->Name, Name);
    ok(Record->Parent == Parent, "%s: parent %I64x, expected %I64x\n", What, Record->Parent, Parent);
    ok(Record->Attributes == Attributes, "%s: attributes %lx, expected %lx\n", What, Record->Attributes, Attributes);
    ok(Record->SecurityId == 0, "%s: security id %lu\n", What, Record->SecurityId);
    ok(Record->Usn % sizeof(ULONGLONG) == 0, "%s: usn %I64d not aligned\n", What, Record->Usn);
    ok(Record->TimeStamp.QuadPart > 0, "%s: time stamp %I64d\n", What, Record->TimeStamp.QuadPart);
}

static
BOOL
EnableManageVolumePrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    HANDLE Token;
    BOOL Ok;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Ok = LookupPrivilegeValueA(NULL, SE_MANAGE_VOLUME_NAME, &Privileges.Privileges[0].Luid) &&
         AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Ok;
}

static
VOID
MakeTestFile(_In_ PCWSTR Path, _In_ PCSTR Data, _In_ DWORD Length)
{
    HANDLE File;
    DWORD Written;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, Data, Length, &Written, NULL) && Written == Length, "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);
}

static
HANDLE
OpenTestFile(_In_ PCWSTR Path)
{
    HANDLE File;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", Path, GetLastError());
    return File;
}

static
BOOL
SendMarkHandle(_In_ HANDLE File,
               _In_ DWORD SourceInfo,
               _In_ HANDLE VolumeHandle,
               _In_ DWORD HandleInfo,
               _In_ ULONG Size)
{
    MARK_HANDLE_INFO Info;
    DWORD Returned = 0;

    ZeroMemory(&Info, sizeof(Info));
    Info.UsnSourceInfo = SourceInfo;
    Info.VolumeHandle = VolumeHandle;
    Info.HandleInfo = HandleInfo;
    return DeviceIoControl(File, FSCTL_MARK_HANDLE, &Info, Size, NULL, 0, &Returned, NULL);
}

static
ULONG
ParseRecords(_In_reads_(Length) const UCHAR *Data,
             _In_ ULONG Length,
             _Out_writes_(MaxRecords) PTEST_RECORD Records,
             _In_ ULONG MaxRecords)
{
    ULONG Offset;
    ULONG Count = 0;

    for (Offset = sizeof(USN); Offset + V2_NAME_OFFSET <= Length;)
    {
        const USN_RECORD_V2 *Record = (const USN_RECORD_V2 *)(Data + Offset);

        if (Record->RecordLength < V2_NAME_OFFSET || Offset + Record->RecordLength > Length)
            break;
        if (Count < MaxRecords)
            CopyRecord(&Records[Count++], Record);
        Offset += Record->RecordLength;
    }
    return Count;
}

static
VOID
ExpectFileRecords(_In_ HANDLE Volume,
                  _In_ ULONGLONG JournalId,
                  _Inout_ USN *Next,
                  _In_ PTEST_RECORD Records,
                  _In_ ULONGLONG FileRef,
                  _In_ ULONGLONG DirRef,
                  _In_ PCWSTR Name,
                  _In_reads_(ReasonCount) const ULONG *Reasons,
                  _In_ ULONG ReasonCount,
                  _In_ ULONG SourceInfo,
                  _In_ PCSTR What)
{
    USN After;
    ULONG Count, Index, Found = 0;

    ok(ReadJournal(Volume, JournalId, *Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "%s: reading the records failed\n", What);
    ExpectReasons(Records, Count, FileRef, Reasons, ReasonCount, What);
    for (Index = 0; Index < Count; Index++)
    {
        if (Records[Index].Frn != FileRef)
            continue;
        Found++;
        ok(Records[Index].SourceInfo == SourceInfo && Records[Index].Parent == DirRef &&
           !wcscmp(Records[Index].Name, Name) && Records[Index].Attributes == FILE_ATTRIBUTE_ARCHIVE,
           "%s: record %lu source %lx parent %I64x attributes %lx name %ls\n", What, Index,
           Records[Index].SourceInfo, Records[Index].Parent, Records[Index].Attributes, Records[Index].Name);
    }
    ok(Found == ReasonCount, "%s: found %lu of %lu records\n", What, Found, ReasonCount);
    *Next = After;
}

static
BOOL
SetFileAllocation(_In_ HANDLE File, _In_ LONGLONG Bytes)
{
    FILE_ALLOCATION_INFO Allocation;

    Allocation.AllocationSize.QuadPart = Bytes;
    return SetFileInformationByHandle(File, FileAllocationInfo, &Allocation, sizeof(Allocation));
}

static
ULONGLONG
FileHandleReference(_In_ HANDLE File)
{
    BY_HANDLE_FILE_INFORMATION Information;

    if (!GetFileInformationByHandle(File, &Information))
    {
        ok(FALSE, "GetFileInformationByHandle failed: %lu\n", GetLastError());
        return 0;
    }
    return ((ULONGLONG)Information.nFileIndexHigh << 32) | Information.nFileIndexLow;
}

static
BOOL
EnumContainsFile(_In_ HANDLE Volume,
                 _In_ USN LowUsn,
                 _In_ USN HighUsn,
                 _In_ ULONGLONG Frn,
                 _Out_opt_ PTEST_RECORD Found)
{
    MFT_ENUM_DATA_V0 Enum;
    PUCHAR Buffer;
    DWORD Returned;
    ULONG Offset;
    BOOL Result = FALSE;

    Buffer = HeapAlloc(GetProcessHeap(), 0, READ_BUFFER_SIZE);
    if (!Buffer)
        return FALSE;
    ZeroMemory(&Enum, sizeof(Enum));
    Enum.LowUsn = LowUsn;
    Enum.HighUsn = HighUsn;
    for (;;)
    {
        Returned = 0;
        if (!DeviceIoControl(Volume, FSCTL_ENUM_USN_DATA, &Enum, sizeof(Enum), Buffer, READ_BUFFER_SIZE, &Returned,
                             NULL))
        {
            if (GetLastError() != ERROR_HANDLE_EOF)
                ok(FALSE, "FSCTL_ENUM_USN_DATA from %I64x failed: %lu\n", Enum.StartFileReferenceNumber,
                   GetLastError());
            break;
        }
        ok(Returned >= sizeof(ULONGLONG), "FSCTL_ENUM_USN_DATA returned %lu bytes\n", Returned);
        if (Returned < sizeof(ULONGLONG))
            break;
        for (Offset = sizeof(ULONGLONG); Offset + V2_NAME_OFFSET <= Returned;)
        {
            TEST_RECORD Copy;

            CopyRecord(&Copy, (const USN_RECORD_V2 *)(Buffer + Offset));
            if (Copy.Length < V2_NAME_OFFSET)
                break;
            if (Copy.Frn == Frn)
            {
                if (Found)
                    *Found = Copy;
                Result = TRUE;
            }
            Offset += Copy.Length;
        }
        if (Result)
            break;
        Enum.StartFileReferenceNumber = *(PULONGLONG)Buffer;
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    return Result;
}

static
VOID
ExpectUsnVolumeFlag(_In_ HANDLE Volume, _In_ PCSTR What)
{
    UCHAR Buffer[sizeof(FILE_FS_ATTRIBUTE_INFORMATION) + 32 * sizeof(WCHAR)];
    PFILE_FS_ATTRIBUTE_INFORMATION Attribute = (PFILE_FS_ATTRIBUTE_INFORMATION)Buffer;
    IO_STATUS_BLOCK IoStatus;
    DWORD Flags = 0;
    NTSTATUS Status;

    ok(GetVolumeInformationW(VolumeRoot, NULL, 0, NULL, NULL, &Flags, NULL, 0),
       "%s: GetVolumeInformationW failed: %lu\n", What, GetLastError());
    ok(Flags & FILE_SUPPORTS_USN_JOURNAL, "%s: GetVolumeInformationW flags %08lx lack FILE_SUPPORTS_USN_JOURNAL\n",
       What, Flags);
    ZeroMemory(Buffer, sizeof(Buffer));
    ZeroMemory(&IoStatus, sizeof(IoStatus));
    Status = NtQueryVolumeInformationFile(Volume, &IoStatus, Buffer, sizeof(Buffer), FileFsAttributeInformation);
    ok(Status == STATUS_SUCCESS, "%s: FileFsAttributeInformation failed: %lx\n", What, Status);
    if (Status == STATUS_SUCCESS)
    {
        ok(Attribute->FileSystemAttributes & FILE_SUPPORTS_USN_JOURNAL,
           "%s: FileFsAttributeInformation attributes %08lx lack FILE_SUPPORTS_USN_JOURNAL\n", What,
           Attribute->FileSystemAttributes);
    }
}

static
BOOL
ReopenAfterRemount(_Out_ HANDLE *Volume, _In_ PCSTR What)
{
    WCHAR FileSystem[MAX_PATH + 1];

    if (!RemountVolume())
    {
        skip("%s: the test volume could not be dismounted: %lu\n", What, GetLastError());
        *Volume = OpenVolume(FALSE);
        return FALSE;
    }
    ok(GetVolumeInformationW(VolumeRoot, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)),
       "%s: GetVolumeInformationW after the remount failed: %lu\n", What, GetLastError());
    *Volume = OpenVolume(FALSE);
    return *Volume != INVALID_HANDLE_VALUE;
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
    ExpectUsnVolumeFlag(Volume, "Without a journal");
    {
        static const DWORD ProbeLengths[] = { 8, 40, 55, 56, 59, 60, 63, 80 };
        ULONG Probe;

        for (Probe = 0; Probe < ARRAYSIZE(ProbeLengths); Probe++)
        {
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(Volume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, Buffer, ProbeLengths[Probe],
                                     &Returned, NULL);
            if (ProbeLengths[Probe] < sizeof(USN_JOURNAL_DATA_V0))
                ok(!Result && GetLastError() == ERROR_INVALID_USER_BUFFER,
                   "Query without a journal into %lu bytes: %d, %lu\n", ProbeLengths[Probe], Result,
                   GetLastError());
            else
                ok(!Result && GetLastError() == ERROR_JOURNAL_NOT_ACTIVE,
                   "Query without a journal into %lu bytes: %d, %lu\n", ProbeLengths[Probe], Result,
                   GetLastError());
        }
    }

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
    ExpectUsnVolumeFlag(Volume, "After creating a journal");

    Returned = 0;
    ok(DeviceIoControl(Volume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, &Data, sizeof(Data), &Returned, NULL),
       "FSCTL_QUERY_USN_JOURNAL failed: %lu\n", GetLastError());
    ok(Returned == sizeof(Data), "Query returned %lu bytes\n", Returned);
    ok((LONGLONG)Data.UsnJournalID >= Before.QuadPart && (LONGLONG)Data.UsnJournalID <= After.QuadPart,
       "Journal id %I64x outside %I64x..%I64x\n", Data.UsnJournalID, Before.QuadPart, After.QuadPart);
    ok(Data.FirstUsn == 0, "FirstUsn %I64d\n", Data.FirstUsn);
    ok(Data.LowestValidUsn == 0, "LowestValidUsn %I64d\n", Data.LowestValidUsn);
    ok(Data.NextUsn >= 0 && Data.NextUsn % sizeof(ULONGLONG) == 0, "NextUsn %I64d\n", Data.NextUsn);
    ok(Data.MaxUsn == 0x7fffffffffff0000LL, "MaxUsn %I64x\n", Data.MaxUsn);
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
    {
        static const struct
        {
            DWORD Length;
            DWORD Returned;
        } QueryProbes[] =
        {
            { 56, 56 },
            { 59, 56 },
            { 60, 60 },
            { 63, 60 },
            { 64, 64 },
            { 79, 64 },
            { 80, 80 },
            { 100, 80 },
        };
        ULONG Probe;

        for (Probe = 0; Probe < ARRAYSIZE(QueryProbes); Probe++)
        {
            ZeroMemory(Buffer, sizeof(Buffer));
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(Volume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, Buffer, QueryProbes[Probe].Length,
                                     &Returned, NULL);
            ok(Result && Returned == QueryProbes[Probe].Returned,
               "Query into %lu bytes: %d, %lu, %lu bytes\n", QueryProbes[Probe].Length, Result, GetLastError(),
               Returned);
            if (!Result || Returned < sizeof(USN_JOURNAL_DATA_V0))
                continue;
            ok(!memcmp(Buffer, &Data, sizeof(USN_JOURNAL_DATA_V0)),
               "Query into %lu bytes changed the V0 fields\n", QueryProbes[Probe].Length);
            if (QueryProbes[Probe].Length >=
                    FIELD_OFFSET(USN_JOURNAL_DATA_V1, MaxSupportedMajorVersion) + sizeof(USHORT) &&
                Returned >= FIELD_OFFSET(USN_JOURNAL_DATA_V1, MaxSupportedMajorVersion) + sizeof(USHORT))
            {
                USN_JOURNAL_DATA_V1 V1;
                ULONG V1Size = FIELD_OFFSET(USN_JOURNAL_DATA_V1, MaxSupportedMajorVersion) + sizeof(USHORT);

                ZeroMemory(&V1, sizeof(V1));
                CopyMemory(&V1, Buffer, min(sizeof(V1), Returned));
                ok(V1.MinSupportedMajorVersion == 2 && V1.MaxSupportedMajorVersion == 4,
                   "Query into %lu bytes gave V1 versions %u..%u\n", QueryProbes[Probe].Length,
                   V1.MinSupportedMajorVersion, V1.MaxSupportedMajorVersion);
                ok(!memcmp(&V1, &Data1, V1Size),
                   "Query into %lu bytes changed the V1 fields\n", QueryProbes[Probe].Length);
            }
            if (Returned >= sizeof(USN_JOURNAL_DATA_V2))
                ok(!memcmp(Buffer, &Data2, sizeof(USN_JOURNAL_DATA_V2)),
                   "Query into %lu bytes changed the V2 fields\n", QueryProbes[Probe].Length);
        }
    }
    {
        static const DWORD Lengths[] = { 56, 59, 60, 63 };
        ULONG LengthIndex;

        for (LengthIndex = 0; LengthIndex < ARRAYSIZE(Lengths); LengthIndex++)
        {
            USN_JOURNAL_DATA_V1 Zeroed;
            ULONG Expected = Lengths[LengthIndex] < 60 ? 56 : 60;

            ZeroMemory(&Zeroed, sizeof(Zeroed));
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(Volume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, &Zeroed, Lengths[LengthIndex],
                                     &Returned, NULL);
            ok(Result && Returned == Expected, "Query into zeroed %lu bytes: %d, %lu, %lu bytes\n",
               Lengths[LengthIndex], Result, GetLastError(), Returned);
            if (!Result || Returned < sizeof(USN_JOURNAL_DATA_V0))
                continue;
            ok(!memcmp(&Zeroed, &Data, sizeof(USN_JOURNAL_DATA_V0)),
               "Query into zeroed %lu bytes changed the V0 fields\n", Lengths[LengthIndex]);
            if (Expected == 60)
                ok(Returned == 60 && Zeroed.MinSupportedMajorVersion == 2 && Zeroed.MaxSupportedMajorVersion == 4,
                   "Query into zeroed %lu bytes returned %lu, versions %u..%u\n", Lengths[LengthIndex], Returned,
                   Zeroed.MinSupportedMajorVersion, Zeroed.MaxSupportedMajorVersion);
        }
    }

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
    ExpectUsnVolumeFlag(Volume, "After deleting a journal");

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
    ExpectUsnVolumeFlag(Volume, "After stopping the journal");
    for (Index = 0; Index < ENUM_FILES; Index++)
    {
        StringCchPrintfW(EnumFile, ARRAYSIZE(EnumFile), L"%ls\\enumeration-file-%02lu.txt", EnumDir, Index);
        ok(DeleteFileW(EnumFile), "Deleting %ls failed: %lu\n", EnumFile, GetLastError());
    }
    ok(RemoveDirectoryW(EnumDir), "RemoveDirectoryW failed: %lu\n", GetLastError());
    CloseHandle(Volume);
}

START_TEST(UsnJournalPersist)
{
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH], AfterPath[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data, Before, Check, After, Expected;
    PTEST_RECORD Records, Remounted;
    TEST_RECORD FileBefore, FileAfter, EnumRecord;
    READ_USN_JOURNAL_DATA_V0 Read;
    ULONGLONG DirRef, FileRef, AfterRef, Maximum, Delta, ActiveId = 0;
    USN FileUsn = -1, NextUsn, RemountNext;
    ULONG Count, RemountCount, Index, Payload, RemountPayload, Total;
    UCHAR Small[256];
    DWORD Written, Returned;
    HANDLE Volume, File;
    BOOL Result;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    Remounted = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Remounted));
    if (!Records || !Remounted || !StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Remounted);
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }
    ActiveId = Data.UsnJournalID;
    DirPath[0] = FilePath[0] = AfterPath[0] = UNICODE_NULL;

    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusnpersist-%lu", VolumeRoot, GetCurrentProcessId());
    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\persist.txt", DirPath);
    StringCchPrintfW(AfterPath, ARRAYSIZE(AfterPath), L"%ls\\after.txt", DirPath);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    DirRef = GetPathReference(DirPath);
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, "persist", 7, &Written, NULL) && Written == 7, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    FileRef = GetPathReference(FilePath);

    ok(QueryJournal(Volume, &Before), "Query before the remount failed: %lu\n", GetLastError());
    ok(ReadJournal(Volume, Data.UsnJournalID, Data.NextUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count,
                   &NextUsn, &Payload), "Reading before the remount failed\n");
    ok(NextUsn == Before.NextUsn, "The read ended at %I64d, the journal is at %I64d\n", NextUsn, Before.NextUsn);
    Total = 0;
    for (Index = 0; Index < Count; Index++)
    {
        Total += Records[Index].Length;
        if (Records[Index].Frn == FileRef)
            FileUsn = Records[Index].Usn;
    }
    ok(Count > 0 && FileUsn >= 0, "Read %lu records, file usn %I64d\n", Count, FileUsn);
    ok(Payload == Total, "Reads returned %lu record bytes for %lu\n", Payload, Total);

    File = CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(ReadFileUsn(File, &FileBefore), "FSCTL_READ_FILE_USN_DATA failed: %lu\n", GetLastError());
        CloseHandle(File);
        ok(FileBefore.Usn == FileUsn && FileBefore.Frn == FileRef && FileBefore.Parent == DirRef &&
           FileBefore.Attributes == FILE_ATTRIBUTE_ARCHIVE && !wcscmp(FileBefore.Name, L"persist.txt"),
           "File record before the remount: usn %I64d frn %I64x parent %I64x attrs %lx name %ls\n", FileBefore.Usn,
           FileBefore.Frn, FileBefore.Parent, FileBefore.Attributes, FileBefore.Name);
    }
    ok(QueryJournal(Volume, &Check), "Query after the file read failed: %lu\n", GetLastError());
    ok(Check.NextUsn == Before.NextUsn, "Reading a file record moved the journal from %I64d to %I64d\n",
       Before.NextUsn, Check.NextUsn);

    CloseHandle(Volume);
    if (!ReopenAfterRemount(&Volume, "First remount"))
        goto Finish;
    ExpectUsnVolumeFlag(Volume, "After a remount");
    ok(QueryJournal(Volume, &After), "Query after the remount failed: %lu\n", GetLastError());
    ok(After.UsnJournalID == Before.UsnJournalID, "Journal id changed from %I64x to %I64x across a remount\n",
       Before.UsnJournalID, After.UsnJournalID);
    ok(After.FirstUsn == Before.FirstUsn, "FirstUsn changed from %I64d to %I64d across a remount\n", Before.FirstUsn,
       After.FirstUsn);
    ok(After.NextUsn >= Before.NextUsn, "NextUsn shrank from %I64d to %I64d across a remount\n", Before.NextUsn,
       After.NextUsn);
    ok(After.LowestValidUsn == Before.LowestValidUsn,
       "LowestValidUsn changed from %I64d to %I64d across a remount\n", Before.LowestValidUsn, After.LowestValidUsn);
    ok(After.MaxUsn == Before.MaxUsn, "MaxUsn changed from %I64x to %I64x across a remount\n", Before.MaxUsn,
       After.MaxUsn);
    ok(After.MaximumSize == Before.MaximumSize, "MaximumSize changed from %I64u to %I64u across a remount\n",
       Before.MaximumSize, After.MaximumSize);
    ok(After.AllocationDelta == Before.AllocationDelta,
       "AllocationDelta changed from %I64u to %I64u across a remount\n", Before.AllocationDelta, After.AllocationDelta);

    ok(ReadJournal(Volume, After.UsnJournalID, Data.NextUsn, MAXDWORD, FALSE, Remounted, MAX_TEST_RECORDS,
                   &RemountCount, &RemountNext, &RemountPayload), "Reading after the remount failed\n");
    ok(RemountCount >= Count, "The remount dropped records from %lu to %lu\n", Count, RemountCount);
    ok(RemountNext == After.NextUsn, "The remounted read ended at %I64d, the journal is at %I64d\n", RemountNext,
       After.NextUsn);
    ok(RemountPayload >= Payload, "The remounted read returned %lu record bytes for %lu\n", RemountPayload, Payload);
    for (Index = 0; Index < min(Count, RemountCount); Index++)
    {
        ok(SameRecord(&Records[Index], &Remounted[Index]),
           "Record %lu changed across the remount: usn %I64d/%I64d frn %I64x/%I64x reason %08lx/%08lx name %ls/%ls\n",
           Index, Records[Index].Usn, Remounted[Index].Usn, Records[Index].Frn, Remounted[Index].Frn,
           Records[Index].Reason, Remounted[Index].Reason, Records[Index].Name, Remounted[Index].Name);
    }
    for (Index = Count; Index < RemountCount; Index++)
    {
        ok(Remounted[Index].Usn >= Before.NextUsn,
           "The remount added record %lu at usn %I64d below NextUsn %I64d\n", Index, Remounted[Index].Usn,
           Before.NextUsn);
    }

    File = CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls after the remount failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(ReadFileUsn(File, &FileAfter), "FSCTL_READ_FILE_USN_DATA after the remount failed: %lu\n", GetLastError());
        CloseHandle(File);
        ok(FileAfter.Usn == FileUsn && FileAfter.Frn == FileRef && FileAfter.Parent == DirRef &&
           FileAfter.Attributes == FILE_ATTRIBUTE_ARCHIVE && !wcscmp(FileAfter.Name, L"persist.txt"),
           "File record after the remount: usn %I64d frn %I64x parent %I64x attrs %lx name %ls\n", FileAfter.Usn,
           FileAfter.Frn, FileAfter.Parent, FileAfter.Attributes, FileAfter.Name);
        ok(FileAfter.Usn == FileBefore.Usn && FileAfter.Frn == FileBefore.Frn && FileAfter.Parent == FileBefore.Parent &&
           FileAfter.Attributes == FileBefore.Attributes && !wcscmp(FileAfter.Name, FileBefore.Name),
           "File record changed across the remount: usn %I64d frn %I64x parent %I64x attrs %lx name %ls\n",
           FileAfter.Usn, FileAfter.Frn, FileAfter.Parent, FileAfter.Attributes, FileAfter.Name);
    }
    ZeroMemory(&EnumRecord, sizeof(EnumRecord));
    ok(EnumContainsFile(Volume, 0, After.NextUsn, FileRef, &EnumRecord),
       "FSCTL_ENUM_USN_DATA does not return the file after the remount\n");
    ok(EnumRecord.Usn == FileUsn && EnumRecord.Frn == FileRef && EnumRecord.Parent == DirRef &&
       !wcscmp(EnumRecord.Name, L"persist.txt"),
       "Enumerated file after the remount: usn %I64d frn %I64x parent %I64x name %ls\n", EnumRecord.Usn,
       EnumRecord.Frn, EnumRecord.Parent, EnumRecord.Name);
    ok(!EnumContainsFile(Volume, FileUsn + 1, After.NextUsn, FileRef, NULL),
       "FSCTL_ENUM_USN_DATA above the file usn returned it\n");

    File = CreateFileW(AfterPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", AfterPath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, "after", 5, &Written, NULL) && Written == 5, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    AfterRef = GetPathReference(AfterPath);
    ok(ReadJournal(Volume, After.UsnJournalID, Before.NextUsn, MAXDWORD, FALSE, Remounted, MAX_TEST_RECORDS,
                   &RemountCount, &RemountNext, NULL), "Reading the records after the remount failed\n");
    ok(RemountCount > 0 && Remounted[0].Usn == Before.NextUsn, "New records start at %I64d, expected %I64d\n",
       RemountCount ? Remounted[0].Usn : -1, Before.NextUsn);
    ok(FindRecord(Remounted, RemountCount, AfterRef, USN_REASON_FILE_CREATE) != NULL,
       "The new file has no creation record after the remount\n");
    ok(QueryJournal(Volume, &Check), "Query after the new file failed: %lu\n", GetLastError());
    ok(Check.UsnJournalID == After.UsnJournalID && Check.NextUsn > Before.NextUsn,
       "The journal after the new file is %I64x at %I64d\n", Check.UsnJournalID, Check.NextUsn);

    ok(CreateJournal(Volume, 4 * 1024 * 1024, 1024 * 1024), "Resizing the journal failed: %lu\n", GetLastError());
    ExpectedJournalSize(4 * 1024 * 1024, 1024 * 1024, &Maximum, &Delta);
    ok(QueryJournal(Volume, &After), "Query after resizing the journal failed: %lu\n", GetLastError());
    ok(After.UsnJournalID == Before.UsnJournalID, "Resizing the journal changed its id to %I64x\n",
       After.UsnJournalID);
    ok(After.MaximumSize == Maximum && After.AllocationDelta == Delta,
       "Resized journal has %I64u/%I64u, expected %I64u/%I64u\n", After.MaximumSize, After.AllocationDelta, Maximum,
       Delta);
    ok(After.NextUsn == Check.NextUsn && After.FirstUsn == Check.FirstUsn,
       "Resizing the journal moved its ends from %I64d..%I64d to %I64d..%I64d\n", Check.FirstUsn, Check.NextUsn,
       After.FirstUsn, After.NextUsn);
    CloseHandle(Volume);
    if (!ReopenAfterRemount(&Volume, "Second remount"))
        goto Finish;
    ExpectUsnVolumeFlag(Volume, "After resizing and a remount");
    ok(QueryJournal(Volume, &Expected), "Query after resizing and the remount failed: %lu\n", GetLastError());
    ok(Expected.UsnJournalID == After.UsnJournalID && Expected.MaximumSize == After.MaximumSize &&
       Expected.AllocationDelta == After.AllocationDelta && Expected.FirstUsn == After.FirstUsn,
       "Resized journal did not survive the remount: id %I64x size %I64u/%I64u first %I64d, expected id %I64x size %I64u/%I64u first %I64d\n",
       Expected.UsnJournalID, Expected.MaximumSize, Expected.AllocationDelta, Expected.FirstUsn, After.UsnJournalID,
       After.MaximumSize, After.AllocationDelta, After.FirstUsn);
    ok(Expected.NextUsn >= After.NextUsn, "The resize remount shrank NextUsn from %I64d to %I64d\n", After.NextUsn,
       Expected.NextUsn);

    ok(DeleteJournal(Volume, Expected.UsnJournalID, USN_DELETE_FLAG_DELETE | USN_DELETE_FLAG_NOTIFY),
       "FSCTL_DELETE_USN_JOURNAL failed: %lu\n", GetLastError());
    ActiveId = 0;
    SetLastError(0xdeadbeef);
    Result = QueryJournal(Volume, &After);
    ok(!Result && GetLastError() == ERROR_JOURNAL_NOT_ACTIVE, "Query after delete: %d, %lu\n", Result, GetLastError());
    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = Expected.NextUsn;
    Read.ReasonMask = MAXDWORD;
    Read.UsnJournalID = Expected.UsnJournalID;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small), &Returned,
                             NULL);
    ok(!Result && GetLastError() == ERROR_JOURNAL_NOT_ACTIVE, "Read after delete: %d, %lu\n", Result, GetLastError());
    CloseHandle(Volume);
    if (!ReopenAfterRemount(&Volume, "Third remount"))
        goto Finish;
    ExpectUsnVolumeFlag(Volume, "After deleting the journal and a remount");
    SetLastError(0xdeadbeef);
    Result = QueryJournal(Volume, &After);
    ok(!Result && GetLastError() == ERROR_JOURNAL_NOT_ACTIVE,
       "The journal came back after delete and a remount: %d, %lu\n", Result, GetLastError());
    ZeroMemory(&Read, sizeof(Read));
    Read.ReasonMask = MAXDWORD;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small), &Returned,
                             NULL);
    ok(!Result && GetLastError() == ERROR_JOURNAL_NOT_ACTIVE,
       "Read after delete and a remount: %d, %lu\n", Result, GetLastError());
    ZeroMemory(&EnumRecord, sizeof(EnumRecord));
    ok(EnumContainsFile(Volume, 0, Before.NextUsn, FileRef, &EnumRecord),
       "FSCTL_ENUM_USN_DATA does not return the file after delete and a remount\n");
    ok(EnumRecord.Usn == 0 && EnumRecord.Frn == FileRef && !wcscmp(EnumRecord.Name, L"persist.txt"),
       "Deleting the journal left the file usn at %I64d (frn %I64x name %ls)\n", EnumRecord.Usn,
       EnumRecord.Frn, EnumRecord.Name);
    ok(EnumContainsFile(Volume, 0, Before.NextUsn, AfterRef, NULL),
       "FSCTL_ENUM_USN_DATA lost the second file after delete and a remount\n");
    ok(CreateJournal(Volume, 1024 * 1024, 64 * 1024), "Create after the remount failed: %lu\n", GetLastError());
    ok(QueryJournal(Volume, &After), "Query after the new create failed: %lu\n", GetLastError());
    ActiveId = After.UsnJournalID;
    ok(After.UsnJournalID != Expected.UsnJournalID, "The new journal kept id %I64x\n", After.UsnJournalID);
    ok(After.FirstUsn == 0 && After.NextUsn == 0 && After.LowestValidUsn == 0,
       "New journal first %I64d next %I64d lowest %I64d\n", After.FirstUsn, After.NextUsn, After.LowestValidUsn);
    CloseHandle(Volume);
    if (!ReopenAfterRemount(&Volume, "Fourth remount"))
        goto Finish;
    ok(QueryJournal(Volume, &Expected), "Query after recreating and the remount failed: %lu\n", GetLastError());
    ok(Expected.UsnJournalID == After.UsnJournalID && Expected.FirstUsn == 0 && Expected.LowestValidUsn == 0 &&
       Expected.MaximumSize == After.MaximumSize && Expected.AllocationDelta == After.AllocationDelta,
       "The recreated journal did not survive the remount: id %I64x first %I64d lowest %I64d size %I64u/%I64u\n",
       Expected.UsnJournalID, Expected.FirstUsn, Expected.LowestValidUsn, Expected.MaximumSize,
       Expected.AllocationDelta);
    ZeroMemory(&EnumRecord, sizeof(EnumRecord));
    ok(EnumContainsFile(Volume, 0, After.NextUsn, FileRef, &EnumRecord),
       "FSCTL_ENUM_USN_DATA does not return the file under the new journal\n");
    ok(EnumRecord.Usn == 0 && EnumRecord.Frn == FileRef && !wcscmp(EnumRecord.Name, L"persist.txt"),
       "The new journal gave the old file usn %I64d (frn %I64x name %ls)\n", EnumRecord.Usn, EnumRecord.Frn,
       EnumRecord.Name);
    StopJournal(Volume, Expected.UsnJournalID);
    ActiveId = 0;

Finish:
    if (Volume != INVALID_HANDLE_VALUE)
    {
        if (ActiveId)
            StopJournal(Volume, ActiveId);
        if (AfterPath[0])
            DeleteFileW(AfterPath);
        if (FilePath[0])
            DeleteFileW(FilePath);
        if (DirPath[0])
            RemoveDirectoryW(DirPath);
        CloseHandle(Volume);
    }
    HeapFree(GetProcessHeap(), 0, Remounted);
    HeapFree(GetProcessHeap(), 0, Records);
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

START_TEST(UsnJournalMappedWriter)
{
    static const ULONG Overwrite[] = { USN_REASON_DATA_OVERWRITE };
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH], SecondPath[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data;
    PTEST_RECORD Records;
    ULONGLONG DirRef, FileRef, SecondRef;
    USN Start, After;
    ULONG Count;
    HANDLE Volume, File, Mapping;
    PUCHAR View, Buffer;
    DWORD Written;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    Buffer = HeapAlloc(GetProcessHeap(), 0, 4096);
    if (!Records || !Buffer || !StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }
    FillMemory(Buffer, 4096, 'A');

    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusnmapw-%lu", VolumeRoot, GetCurrentProcessId());
    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\mapw.bin", DirPath);
    StringCchPrintfW(SecondPath, ARRAYSIZE(SecondPath), L"%ls\\mapw2.bin", DirPath);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    DirRef = GetPathReference(DirPath);
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, Buffer, 4096, &Written, NULL) && Written == 4096, "WriteFile failed: %lu\n",
           GetLastError());
        CloseHandle(File);
    }
    FileRef = GetPathReference(FilePath);
    ok(QueryJournal(Volume, &Data), "Query before the mapped writeback failed: %lu\n", GetLastError());
    Start = Data.NextUsn;
    After = Start;

    File = CreateFileW(FilePath, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", FilePath, GetLastError());
    Mapping = File != INVALID_HANDLE_VALUE ? CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL) : NULL;
    ok(Mapping != NULL, "CreateFileMappingW failed: %lu\n", GetLastError());
    View = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ok(View != NULL, "MapViewOfFile failed: %lu\n", GetLastError());
    if (View)
    {
        View[0] = 'b';
        ok(UnmapViewOfFile(View), "UnmapViewOfFile failed: %lu\n", GetLastError());
    }
    if (Mapping)
        CloseHandle(Mapping);
    ok(ReadJournal(Volume, Data.UsnJournalID, Start, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading after unmapping the mapped view failed\n");
    ok(Count == 0 && After == Start, "Unmapping a dirty view wrote %lu records and advanced to %I64d\n", Count,
       After);
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(FlushFileBuffers(File), "FlushFileBuffers after unmapping failed: %lu\n", GetLastError());
        ok(ReadJournal(Volume, Data.UsnJournalID, Start, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After,
                       NULL), "Reading the mapped writeback failed\n");
        ExpectReasons(Records, Count, FileRef, Overwrite, ARRAYSIZE(Overwrite), "Mapped writeback after unmap");
        CheckChangeRecord(FindRecord(Records, Count, FileRef, USN_REASON_DATA_OVERWRITE), DirRef, L"mapw.bin",
                          FILE_ATTRIBUTE_ARCHIVE, "Mapped writeback after unmap record");
        ok(After > Start, "The mapped writeback did not advance the journal from %I64d\n", Start);
        CloseHandle(File);
    }
    ok(DeleteFileW(FilePath), "Deleting %ls failed: %lu\n", FilePath, GetLastError());

    File = CreateFileW(SecondPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", SecondPath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, Buffer, 4096, &Written, NULL) && Written == 4096, "WriteFile failed: %lu\n",
           GetLastError());
        CloseHandle(File);
    }
    SecondRef = GetPathReference(SecondPath);
    ok(QueryJournal(Volume, &Data), "Query before the mapped flush failed: %lu\n", GetLastError());
    Start = Data.NextUsn;
    After = Start;
    File = CreateFileW(SecondPath, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", SecondPath, GetLastError());
    Mapping = File != INVALID_HANDLE_VALUE ? CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL) : NULL;
    ok(Mapping != NULL, "CreateFileMappingW failed: %lu\n", GetLastError());
    View = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ok(View != NULL, "MapViewOfFile failed: %lu\n", GetLastError());
    if (View)
    {
        View[0] = 'b';
        if (File != INVALID_HANDLE_VALUE)
        {
            ok(FlushFileBuffers(File), "FlushFileBuffers with a mapped view failed: %lu\n", GetLastError());
            ok(ReadJournal(Volume, Data.UsnJournalID, Start, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count,
                           &After, NULL), "Reading the mapped flush failed\n");
            ExpectReasons(Records, Count, SecondRef, Overwrite, ARRAYSIZE(Overwrite), "Mapped flush while mapped");
            CheckChangeRecord(FindRecord(Records, Count, SecondRef, USN_REASON_DATA_OVERWRITE), DirRef, L"mapw2.bin",
                              FILE_ATTRIBUTE_ARCHIVE, "Mapped flush record");
            Start = After;
        }
        ok(UnmapViewOfFile(View), "UnmapViewOfFile failed: %lu\n", GetLastError());
        ok(ReadJournal(Volume, Data.UsnJournalID, Start, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count,
                       &After, NULL), "Reading after unmapping the flushed view failed\n");
        ok(Count == 0 && After == Start, "Unmapping the flushed view wrote %lu records\n", Count);
    }
    if (Mapping)
        CloseHandle(Mapping);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    ok(DeleteFileW(SecondPath), "Deleting %ls failed: %lu\n", SecondPath, GetLastError());
    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
    StopJournal(Volume, Data.UsnJournalID);
    skip("Mapped page writeback without an explicit flush runs asynchronously in the modified page writer; the "
         "records it produces are not asserted without waiting for it\n");
    HeapFree(GetProcessHeap(), 0, Buffer);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}

START_TEST(UsnJournalTrim)
{
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH], LoopPath[MAX_PATH], LoopName[MAX_PATH], Tail[233];
    USN_JOURNAL_DATA_V0 Data, Before, After;
    PTEST_RECORD Records;
    READ_USN_JOURNAL_DATA_V0 Read;
    UCHAR Small[256];
    TEST_RECORD Copy, EnumCopy;
    ULONGLONG FirstFileRef = 0, Maximum, Delta, ActiveId = 0;
    USN ReadNext;
    ULONG Count, Index, Files = 0, Failures = 0, Returned, TailLength;
    DWORD Written;
    HANDLE Volume, File;
    BOOL Result;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    if (!Records)
    {
        CloseHandle(Volume);
        return;
    }
    if (!StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }
    ActiveId = Data.UsnJournalID;
    ZeroMemory(&Copy, sizeof(Copy));
    ZeroMemory(&EnumCopy, sizeof(EnumCopy));
    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusntrim-%lu", VolumeRoot, GetCurrentProcessId());
    TailLength = MAX_PATH - (ULONG)wcslen(DirPath) - 1 - 6 - 1;
    if (TailLength > 232)
        TailLength = 232;
    for (Index = 0; Index < TailLength; Index++)
        Tail[Index] = (WCHAR)(L'a' + Index % 26);
    Tail[TailLength] = UNICODE_NULL;
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());

    ok(CreateJournal(Volume, 1024 * 1024, 256 * 1024), "Creating the small journal failed: %lu\n", GetLastError());
    ExpectedJournalSize(1024 * 1024, 256 * 1024, &Maximum, &Delta);
    ok(QueryJournal(Volume, &Data), "Query after creating the small journal failed: %lu\n", GetLastError());
    ok(Data.MaximumSize == Maximum && Data.AllocationDelta == Delta,
       "The small journal has %I64u/%I64u, expected %I64u/%I64u\n", Data.MaximumSize, Data.AllocationDelta,
       Maximum, Delta);
    ActiveId = Data.UsnJournalID;

    ok(StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\first-%ls", DirPath, Tail) == S_OK,
       "Building the first trim file path failed\n");
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        ok(FALSE, "Creating the first trim file failed: %lu\n", GetLastError());
        Failures++;
    }
    else
    {
        if (!WriteFile(File, "trim", 4, &Written, NULL) || Written != 4)
        {
            ok(FALSE, "Writing the first trim file failed: %lu, %lu bytes\n", GetLastError(), Written);
            Failures++;
        }
        CloseHandle(File);
        FirstFileRef = GetPathReference(FilePath);
    }
    ok(StringCchPrintfW(LoopName, ARRAYSIZE(LoopName), L"loop-%ls", Tail) == S_OK,
       "Building the trim loop name failed\n");
    ok(StringCchPrintfW(LoopPath, ARRAYSIZE(LoopPath), L"%ls\\%ls", DirPath, LoopName) == S_OK,
       "Building the trim loop path failed: %lu\n", GetLastError());
    for (Index = 0; Index < 2000; Index++)
    {
        File = CreateFileW(LoopPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE)
        {
            ok(FALSE, "Creating the trim loop file %ls (length %lu, directory length %lu, FirstFileRef=%I64x) "
               "failed at iteration %lu: %lu\n", LoopPath, (ULONG)wcslen(LoopPath), (ULONG)wcslen(DirPath),
               FirstFileRef, Index, GetLastError());
            Failures++;
            break;
        }
        if (!WriteFile(File, "trim", 4, &Written, NULL) || Written != 4)
        {
            ok(FALSE, "Writing the trim loop file failed at iteration %lu: %lu, %lu bytes\n", Index,
               GetLastError(), Written);
            Failures++;
        }
        CloseHandle(File);
        if (!DeleteFileW(LoopPath))
        {
            ok(FALSE, "Deleting the trim loop file failed at iteration %lu: %lu\n", Index, GetLastError());
            Failures++;
            break;
        }
        Files++;
        if ((Index & 31) == 31 && QueryJournal(Volume, &Data) && Data.NextUsn >= 3 * Maximum)
            break;
    }
    ok(Failures == 0, "%lu trim failures after %lu iterations, journal next %I64d\n", Failures, Files,
       Data.NextUsn);
    ok(QueryJournal(Volume, &Before), "Query after writing the trim files failed: %lu\n", GetLastError());
    ok(Before.NextUsn >= 3 * Maximum,
       "The journal reached only %I64d bytes after %lu iterations, expected %I64u\n", Before.NextUsn, Files,
       3 * Maximum);
    ok(Before.UsnJournalID == Data.UsnJournalID, "Writing the trim files changed the journal id\n");
    if (Before.FirstUsn == 0)
    {
        ULONG Waited;

        /*
         * Windows trims the journal from its idle background work after a
         * few seconds; LiberNT advances FirstUsn synchronously above.
         * Poll for the background trim so both implementations run the
         * full persistence and consistency checks below.
         */
        for (Waited = 0; Waited < 12000 && Before.FirstUsn == 0; Waited += 50)
        {
            Sleep(50);
            if (!QueryJournal(Volume, &Before))
                break;
        }
    }
    if (Before.FirstUsn == 0)
    {
        skip("Windows trims the journal only in the background when idle; the trim state is verified by the library "
             "host test and oracle\n");
        goto Finish;
    }

    CloseHandle(Volume);
    if (!ReopenAfterRemount(&Volume, "Trim"))
        goto Finish;
    if (!QueryJournal(Volume, &After))
    {
        ok(FALSE, "Query after the trim remount failed: %lu\n", GetLastError());
        goto Finish;
    }
    ok(After.UsnJournalID == Before.UsnJournalID, "The remount changed the journal id from %I64x to %I64x\n",
       Before.UsnJournalID, After.UsnJournalID);
    ok(After.MaximumSize == Before.MaximumSize && After.AllocationDelta == Before.AllocationDelta,
       "The remount changed the journal size %I64u/%I64u to %I64u/%I64u\n", Before.MaximumSize,
       Before.AllocationDelta, After.MaximumSize, After.AllocationDelta);
    ok(After.NextUsn >= Before.NextUsn, "The remount shrank the journal from %I64d to %I64d\n", Before.NextUsn,
       After.NextUsn);
    ok(After.FirstUsn == Before.FirstUsn, "The remount changed FirstUsn from %I64d to %I64d\n", Before.FirstUsn,
       After.FirstUsn);
    ok(After.FirstUsn > 0, "The journal was not trimmed: first %I64d next %I64d max %I64u delta %I64u\n",
       After.FirstUsn, After.NextUsn, After.MaximumSize, After.AllocationDelta);
    ok(After.FirstUsn <= After.NextUsn, "FirstUsn %I64d is past NextUsn %I64d\n", After.FirstUsn, After.NextUsn);
    ok(After.FirstUsn % After.AllocationDelta == 0,
       "FirstUsn %I64d is not a multiple of AllocationDelta %I64u\n", After.FirstUsn, After.AllocationDelta);
    ok(After.FirstUsn % USN_PAGE_SIZE == 0, "FirstUsn %I64d is not page aligned\n", After.FirstUsn);
    ok(After.LowestValidUsn == 0, "Trim changed LowestValidUsn to %I64d\n", After.LowestValidUsn);
    {
        USN ExpectedBefore = (USN)(((Before.NextUsn - Before.MaximumSize) / (USN)Before.AllocationDelta) *
                                   (USN)Before.AllocationDelta);
        USN ExpectedAfter = (USN)(((After.NextUsn - After.MaximumSize) / (USN)After.AllocationDelta) *
                                  (USN)After.AllocationDelta);

        ok(After.FirstUsn == ExpectedBefore || After.FirstUsn == ExpectedAfter,
           "FirstUsn %I64d, expected %I64d for NextUsn %I64d or %I64d after the remount (max %I64u, delta %I64u)\n",
           After.FirstUsn, ExpectedBefore, Before.NextUsn, ExpectedAfter, After.MaximumSize, After.AllocationDelta);
        ok(After.NextUsn - After.FirstUsn >= After.MaximumSize,
           "The trimmed journal spans %I64d bytes, less than the %I64u maximum\n", After.NextUsn - After.FirstUsn,
           After.MaximumSize);
    }

    Count = 0;
    ReadNext = 0;
    ok(ReadJournal(Volume, After.UsnJournalID, 0, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &ReadNext,
                   NULL), "Reading the trimmed journal from zero failed\n");
    ok(Count > 0 && Records[0].Usn == After.FirstUsn,
       "Reading from zero started at %I64d after %lu records, expected FirstUsn %I64d\n",
       Count ? Records[0].Usn : -1, Count, After.FirstUsn);
    ok(ReadNext > After.FirstUsn, "Reading from zero resumed at %I64d\n", ReadNext);
    Count = 0;
    ReadNext = 0;
    ok(ReadJournal(Volume, After.UsnJournalID, After.FirstUsn, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count,
                   &ReadNext, NULL), "Reading the trimmed journal from FirstUsn failed\n");
    ok(Count > 0 && Records[0].Usn == After.FirstUsn,
       "Reading from FirstUsn started at %I64d after %lu records, expected %I64d\n",
       Count ? Records[0].Usn : -1, Count, After.FirstUsn);

    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = After.FirstUsn - 8;
    Read.ReasonMask = MAXDWORD;
    Read.UsnJournalID = After.UsnJournalID;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small), &Returned,
                             NULL);
    ok(!Result && GetLastError() == ERROR_JOURNAL_ENTRY_DELETED, "Reading before FirstUsn: %d, %lu\n", Result,
       GetLastError());
    Read.StartUsn = After.FirstUsn + 8;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small), &Returned,
                             NULL);
    ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "Reading inside the first record: %d, %lu\n", Result,
       GetLastError());
    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = After.NextUsn + 8;
    Read.ReasonMask = MAXDWORD;
    Read.UsnJournalID = After.UsnJournalID;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small), &Returned,
                             NULL);
    ok(Result && Returned == sizeof(USN) && *(USN *)Small == Read.StartUsn,
       "Reading past the end of the trimmed journal: %d, %lu bytes, next %I64d\n", Result, Returned,
       Returned >= sizeof(USN) ? *(USN *)Small : -1);

    File = CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening the first trim file failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(&Copy, sizeof(Copy));
        ok(ReadFileUsn(File, &Copy), "FSCTL_READ_FILE_USN_DATA on the first trim file failed: %lu\n", GetLastError());
        CloseHandle(File);
        ok(Copy.Usn > 0 && Copy.Usn < After.FirstUsn && Copy.Frn == FirstFileRef,
           "The first trim file usn is %I64d (frn %I64x) for FirstUsn %I64d\n", Copy.Usn, Copy.Frn, After.FirstUsn);
    }
    ZeroMemory(&EnumCopy, sizeof(EnumCopy));
    ok(EnumContainsFile(Volume, 0, MAXLONGLONG, FirstFileRef, &EnumCopy),
       "FSCTL_ENUM_USN_DATA does not return the first trim file\n");
    ok(EnumCopy.Usn == Copy.Usn && EnumCopy.Frn == FirstFileRef,
       "The enumerated first trim file usn is %I64d, the file reports %I64d\n", EnumCopy.Usn, Copy.Usn);

    StopJournal(Volume, After.UsnJournalID);
    ActiveId = 0;

Finish:
    if (DirPath[0])
    {
        if (FilePath[0])
            DeleteFileW(FilePath);
        if (LoopPath[0])
            DeleteFileW(LoopPath);
        RemoveDirectoryW(DirPath);
    }
    if (Volume != INVALID_HANDLE_VALUE)
    {
        if (ActiveId)
            StopJournal(Volume, ActiveId);
        CloseHandle(Volume);
    }
    HeapFree(GetProcessHeap(), 0, Records);
}

START_TEST(UsnJournalAllocation)
{
    static const ULONG Truncated[] = { USN_REASON_DATA_TRUNCATION };
    static const ULONG TruncatedClose[] = { USN_REASON_DATA_TRUNCATION | USN_REASON_CLOSE };
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH], SecondPath[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data;
    FILE_STANDARD_INFO Standard;
    PTEST_RECORD Records;
    ULONGLONG DirRef, FileRef, SecondRef;
    USN Next, After;
    ULONG Count;
    PUCHAR Buffer;
    HANDLE Volume, File, First, Second;
    DWORD Written;

    if (!FindTestVolume())
        return;
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    Buffer = HeapAlloc(GetProcessHeap(), 0, 8192);
    if (!Records || !Buffer || !StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }
    FillMemory(Buffer, 8192, 'A');

    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusnalloc-%lu", VolumeRoot, GetCurrentProcessId());
    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\alloc.bin", DirPath);
    StringCchPrintfW(SecondPath, ARRAYSIZE(SecondPath), L"%ls\\alloc2.bin", DirPath);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    DirRef = GetPathReference(DirPath);
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, Buffer, 8192, &Written, NULL) && Written == 8192, "WriteFile failed: %lu\n",
           GetLastError());
        CloseHandle(File);
    }
    FileRef = GetPathReference(FilePath);
    ok(QueryJournal(Volume, &Data), "Query before shrinking the allocation failed: %lu\n", GetLastError());
    Next = Data.NextUsn;

    File = CreateFileW(FilePath, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(SetFileAllocation(File, 4096), "Setting the allocation size to 4096 failed: %lu\n", GetLastError());
        ok(GetFileInformationByHandleEx(File, FileStandardInfo, &Standard, sizeof(Standard)),
           "FileStandardInfo failed: %lu\n", GetLastError());
        ok(Standard.EndOfFile.QuadPart == 4096 && Standard.AllocationSize.QuadPart == 4096,
           "An allocation size below EOF left EOF %I64d and allocation %I64d\n", Standard.EndOfFile.QuadPart,
           Standard.AllocationSize.QuadPart);
        ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After,
                       NULL), "Reading the allocation truncation failed\n");
        ExpectReasons(Records, Count, FileRef, Truncated, ARRAYSIZE(Truncated), "Allocation size below EOF");
        CheckChangeRecord(FindRecord(Records, Count, FileRef, USN_REASON_DATA_TRUNCATION), DirRef, L"alloc.bin",
                          FILE_ATTRIBUTE_ARCHIVE, "Allocation truncation record");
        Next = After;
        CloseHandle(File);
    }
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading the close record after the allocation truncation failed\n");
    ExpectReasons(Records, Count, FileRef, TruncatedClose, ARRAYSIZE(TruncatedClose),
                  "Close after allocation truncation");
    CheckChangeRecord(FindRecord(Records, Count, FileRef, USN_REASON_DATA_TRUNCATION | USN_REASON_CLOSE), DirRef,
                      L"alloc.bin", FILE_ATTRIBUTE_ARCHIVE, "Allocation truncation close record");
    Next = After;

    File = CreateFileW(FilePath, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(SetFileAllocation(File, 0), "Setting the allocation size to 0 failed: %lu\n", GetLastError());
        ok(GetFileInformationByHandleEx(File, FileStandardInfo, &Standard, sizeof(Standard)),
           "FileStandardInfo failed: %lu\n", GetLastError());
        ok(Standard.EndOfFile.QuadPart == 0 && Standard.AllocationSize.QuadPart == 0,
           "An allocation size of zero left EOF %I64d and allocation %I64d\n", Standard.EndOfFile.QuadPart,
           Standard.AllocationSize.QuadPart);
        ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After,
                       NULL), "Reading the zero allocation truncation failed\n");
        ExpectReasons(Records, Count, FileRef, Truncated, ARRAYSIZE(Truncated), "Allocation size zero");
        CheckChangeRecord(FindRecord(Records, Count, FileRef, USN_REASON_DATA_TRUNCATION), DirRef, L"alloc.bin",
                          FILE_ATTRIBUTE_ARCHIVE, "Zero allocation truncation record");
        Next = After;
        CloseHandle(File);
    }
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading the close record after the zero allocation failed\n");
    ExpectReasons(Records, Count, FileRef, TruncatedClose, ARRAYSIZE(TruncatedClose), "Close after zero allocation");
    CheckChangeRecord(FindRecord(Records, Count, FileRef, USN_REASON_DATA_TRUNCATION | USN_REASON_CLOSE), DirRef,
                      L"alloc.bin", FILE_ATTRIBUTE_ARCHIVE, "Zero allocation close record");
    Next = After;

    File = CreateFileW(SecondPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", SecondPath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, Buffer, 8192, &Written, NULL) && Written == 8192, "WriteFile failed: %lu\n",
           GetLastError());
        CloseHandle(File);
    }
    SecondRef = GetPathReference(SecondPath);
    ok(QueryJournal(Volume, &Data), "Query before the shared truncation failed: %lu\n", GetLastError());
    Next = Data.NextUsn;
    First = CreateFileW(SecondPath, GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    Second = CreateFileW(SecondPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, 0, NULL);
    ok(First != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE,
       "Opening %ls twice failed: %lu\n", SecondPath, GetLastError());
    if (First != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE)
    {
        ok(SetFileAllocation(First, 4096), "Shrinking a shared file failed: %lu\n", GetLastError());
        ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After,
                       NULL), "Reading the shared truncation failed\n");
        ExpectReasons(Records, Count, SecondRef, Truncated, ARRAYSIZE(Truncated), "Shared allocation truncation");
        CheckChangeRecord(FindRecord(Records, Count, SecondRef, USN_REASON_DATA_TRUNCATION), DirRef, L"alloc2.bin",
                          FILE_ATTRIBUTE_ARCHIVE, "Shared allocation truncation record");
        Next = After;
        CloseHandle(First);
        ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After,
                       NULL), "Reading after closing the first handle failed\n");
        ok(Count == 0 && After == Next, "Closing a handle that is not the last wrote %lu records and advanced to %I64d\n",
           Count, After);
        CloseHandle(Second);
        ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After,
                       NULL), "Reading the shared close record failed\n");
        ExpectReasons(Records, Count, SecondRef, TruncatedClose, ARRAYSIZE(TruncatedClose),
                      "Shared allocation truncation close");
        CheckChangeRecord(FindRecord(Records, Count, SecondRef, USN_REASON_DATA_TRUNCATION | USN_REASON_CLOSE),
                          DirRef, L"alloc2.bin", FILE_ATTRIBUTE_ARCHIVE, "Shared allocation close record");
        Next = After;
    }
    else
    {
        if (First != INVALID_HANDLE_VALUE)
            CloseHandle(First);
        if (Second != INVALID_HANDLE_VALUE)
            CloseHandle(Second);
    }

    ok(DeleteFileW(SecondPath), "Deleting %ls failed: %lu\n", SecondPath, GetLastError());
    ok(DeleteFileW(FilePath), "Deleting %ls failed: %lu\n", FilePath, GetLastError());
    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
    StopJournal(Volume, Data.UsnJournalID);
    HeapFree(GetProcessHeap(), 0, Buffer);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}

START_TEST(UsnJournalStreamRename)
{
    static const ULONG Renamed[] = { USN_REASON_STREAM_CHANGE };
    static const ULONG RenamedClose[] = { USN_REASON_STREAM_CHANGE | USN_REASON_CLOSE };
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH], OldStream[MAX_PATH], NewStream[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data;
    PTEST_RECORD Records;
    ULONGLONG DirRef, FileRef;
    USN Next, After;
    ULONG Count;
    struct
    {
        FILE_RENAME_INFO Info;
        WCHAR Name[32];
    } Rename;
    HANDLE Volume, File;
    DWORD Written, Read;
    CHAR Content[8];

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

    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusnsr-%lu", VolumeRoot, GetCurrentProcessId());
    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\S.txt", DirPath);
    StringCchPrintfW(OldStream, ARRAYSIZE(OldStream), L"%ls:ads1", FilePath);
    StringCchPrintfW(NewStream, ARRAYSIZE(NewStream), L"%ls:renamed", FilePath);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    DirRef = GetPathReference(DirPath);
    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, "base", 4, &Written, NULL) && Written == 4, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    FileRef = GetPathReference(FilePath);
    File = CreateFileW(OldStream, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", OldStream, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, "one", 3, &Written, NULL) && Written == 3, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    ok(QueryJournal(Volume, &Data), "Query before the stream rename failed: %lu\n", GetLastError());
    Next = Data.NextUsn;

    File = CreateFileW(OldStream, GENERIC_READ | GENERIC_WRITE | DELETE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", OldStream, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(&Rename, sizeof(Rename));
        Rename.Info.ReplaceIfExists = FALSE;
        Rename.Info.RootDirectory = NULL;
        Rename.Info.FileNameLength = 8 * sizeof(WCHAR);
        CopyMemory(Rename.Info.FileName, L":renamed", 8 * sizeof(WCHAR));
        ok(SetFileInformationByHandle(File, FileRenameInfo, &Rename, sizeof(Rename)),
           "Renaming the stream failed: %lu\n", GetLastError());
    }
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading the stream rename failed\n");
    ExpectReasons(Records, Count, FileRef, Renamed, ARRAYSIZE(Renamed), "Stream rename");
    CheckChangeRecord(FindRecord(Records, Count, FileRef, USN_REASON_STREAM_CHANGE), DirRef, L"S.txt",
                      FILE_ATTRIBUTE_ARCHIVE, "Stream rename record");
    Next = After;
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading the stream rename close record failed\n");
    ExpectReasons(Records, Count, FileRef, RenamedClose, ARRAYSIZE(RenamedClose), "Stream rename close");
    CheckChangeRecord(FindRecord(Records, Count, FileRef, USN_REASON_STREAM_CHANGE | USN_REASON_CLOSE), DirRef,
                      L"S.txt", FILE_ATTRIBUTE_ARCHIVE, "Stream rename close record");
    Next = After;

    File = CreateFileW(OldStream, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND,
       "The old stream still opens: %p, error %lu\n", File, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    File = CreateFileW(NewStream, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening the renamed stream failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(Content, sizeof(Content));
        ok(ReadFile(File, Content, sizeof(Content), &Read, NULL) && Read == 3 && !memcmp(Content, "one", 3),
           "The renamed stream holds %lu bytes \"%.3s\"\n", Read, Content);
        CloseHandle(File);
    }
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading after checking the renamed stream failed\n");
    ok(Count == 0 && After == Next, "Checking the renamed stream wrote %lu records\n", Count);

    ok(DeleteFileW(FilePath), "Deleting %ls failed: %lu\n", FilePath, GetLastError());
    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
    StopJournal(Volume, Data.UsnJournalID);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}

START_TEST(UsnJournalMarkHandle)
{
    static const ULONG Session[] = { USN_REASON_DATA_OVERWRITE, USN_REASON_DATA_OVERWRITE | USN_REASON_CLOSE };
    static const ULONG OneOverwrite[] = { USN_REASON_DATA_OVERWRITE };
    static const ULONG AccumRest[] = { USN_REASON_DATA_OVERWRITE | USN_REASON_DATA_EXTEND,
                                       USN_REASON_DATA_OVERWRITE | USN_REASON_DATA_EXTEND | USN_REASON_CLOSE };
    static const ULONG MultiExtend[] = { USN_REASON_DATA_OVERWRITE | USN_REASON_DATA_EXTEND };
    static const ULONG MultiClose[] = { USN_REASON_DATA_OVERWRITE | USN_REASON_DATA_EXTEND | USN_REASON_CLOSE };
    static const DWORD Sources[] = { USN_SOURCE_DATA_MANAGEMENT, USN_SOURCE_AUXILIARY_DATA,
                                     USN_SOURCE_REPLICATION_MANAGEMENT, USN_SOURCE_CLIENT_REPLICATION_MANAGEMENT,
                                     USN_SOURCE_DATA_MANAGEMENT | USN_SOURCE_AUXILIARY_DATA };
    static const DWORD InvalidSources[] = { 0x10, 0xFFFFFFFF };
    static const ULONG InputLengths[] = { 0, 4, 8, 16, 24, 32, 39 };
    WCHAR DirPath[MAX_PATH], MarkPath[MAX_PATH], AccumPath[MAX_PATH], ClearPath[MAX_PATH], MultiPath[MAX_PATH];
    WCHAR UnprivPath[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data;
    PTEST_RECORD Records;
    TEST_RECORD NormalRecords[16], UnprivRecords[16];
    READ_USN_JOURNAL_DATA_V0 Read;
    ULONGLONG DirRef, MarkRef, AccumRef, ClearRef, MultiRef, UnprivRef;
    USN Start, Next, NormalNext, UnprivNext, After;
    ULONG Count, NormalCount, UnprivCount, NormalReturned, UnprivReturned, Returned, Index, Which;
    UCHAR Small[256], Input[64];
    PUCHAR Buffer, UnprivBuffer;
    HANDLE Volume, File, Second;
    DWORD Written;
    BOOL Result;

    if (!FindTestVolume())
        return;
    ok(EnableManageVolumePrivilege(), "Enabling SeManageVolumePrivilege failed: %lu\n", GetLastError());
    Volume = OpenVolume(FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Records = HeapAlloc(GetProcessHeap(), 0, MAX_TEST_RECORDS * sizeof(*Records));
    Buffer = HeapAlloc(GetProcessHeap(), 0, READ_BUFFER_SIZE);
    UnprivBuffer = HeapAlloc(GetProcessHeap(), 0, READ_BUFFER_SIZE);
    if (!Records || !Buffer || !UnprivBuffer || !StartJournal(Volume, &Data))
    {
        HeapFree(GetProcessHeap(), 0, UnprivBuffer);
        HeapFree(GetProcessHeap(), 0, Buffer);
        HeapFree(GetProcessHeap(), 0, Records);
        CloseHandle(Volume);
        return;
    }

    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusnmark-%lu", VolumeRoot, GetCurrentProcessId());
    StringCchPrintfW(MarkPath, ARRAYSIZE(MarkPath), L"%ls\\mark.txt", DirPath);
    StringCchPrintfW(AccumPath, ARRAYSIZE(AccumPath), L"%ls\\accum.txt", DirPath);
    StringCchPrintfW(ClearPath, ARRAYSIZE(ClearPath), L"%ls\\clear.txt", DirPath);
    StringCchPrintfW(MultiPath, ARRAYSIZE(MultiPath), L"%ls\\multi.txt", DirPath);
    StringCchPrintfW(UnprivPath, ARRAYSIZE(UnprivPath), L"%ls\\unpriv.txt", DirPath);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    DirRef = GetPathReference(DirPath);
    MakeTestFile(MarkPath, "base", 4);
    MakeTestFile(AccumPath, "a", 1);
    MakeTestFile(ClearPath, "c", 1);
    MakeTestFile(MultiPath, "m", 1);
    MarkRef = GetPathReference(MarkPath);
    AccumRef = GetPathReference(AccumPath);
    ClearRef = GetPathReference(ClearPath);
    MultiRef = GetPathReference(MultiPath);
    ok(QueryJournal(Volume, &Data), "Query before the mark tests failed: %lu\n", GetLastError());
    Next = Data.NextUsn;

    /* Volume handles without read data/EA access must reject every USN FSCTL. */
    {
        static const ACCESS_MASK NoReadMasks[] = {
            FILE_READ_ATTRIBUTES,
            SYNCHRONIZE | FILE_READ_ATTRIBUTES,
        };

        for (Index = 0; Index < ARRAYSIZE(NoReadMasks); Index++)
        {
            HANDLE AttrVolume = CreateFileW(VolumePath, NoReadMasks[Index],
                                            FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);

            ok(AttrVolume != INVALID_HANDLE_VALUE,
               "Opening the volume with access %lx failed: %lu\n", NoReadMasks[Index], GetLastError());
            if (AttrVolume == INVALID_HANDLE_VALUE)
                continue;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(AttrVolume, FSCTL_QUERY_USN_JOURNAL, NULL, 0, Small, sizeof(Small),
                                     &Returned, NULL);
            ok(!Result && GetLastError() == ERROR_INVALID_FUNCTION,
               "QUERY on an attribute-only volume handle returned %d, %lu\n", Result, GetLastError());
            ZeroMemory(&Read, sizeof(Read));
            Read.ReasonMask = MAXDWORD;
            Read.UsnJournalID = Data.UsnJournalID;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(AttrVolume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small),
                                     &Returned, NULL);
            ok(!Result && GetLastError() == ERROR_INVALID_FUNCTION,
               "READ on an attribute-only volume handle returned %d, %lu\n", Result, GetLastError());
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(AttrVolume, FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &Read, sizeof(Read), Small,
                                     sizeof(Small), &Returned, NULL);
            ok(!Result && GetLastError() == ERROR_INVALID_FUNCTION,
               "UNPRIV on an attribute-only volume handle returned %d, %lu\n", Result, GetLastError());
            {
                MFT_ENUM_DATA_V0 AttrEnum;

                ZeroMemory(&AttrEnum, sizeof(AttrEnum));
                AttrEnum.HighUsn = MAXLONGLONG;
                SetLastError(0xdeadbeef);
                Result = DeviceIoControl(AttrVolume, FSCTL_ENUM_USN_DATA, &AttrEnum, sizeof(AttrEnum), Small,
                                         sizeof(Small), &Returned, NULL);
                ok(!Result && GetLastError() == ERROR_INVALID_FUNCTION,
                   "ENUM on an attribute-only volume handle returned %d, %lu\n", Result, GetLastError());
            }
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(AttrVolume, FSCTL_READ_FILE_USN_DATA, NULL, 0, Small, sizeof(Small), &Returned,
                                     NULL);
            ok(!Result && GetLastError() == ERROR_INVALID_FUNCTION,
               "FILEUSN on an attribute-only volume handle returned %d, %lu\n", Result, GetLastError());
            CloseHandle(AttrVolume);
        }
    }

    /* Admin requestors may read and enumerate through a file handle, and source 8 needs no volume handle. */
    File = OpenTestFile(MarkPath);
    if (File != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(&Read, sizeof(Read));
        Read.ReasonMask = MAXDWORD;
        Read.UsnJournalID = Data.UsnJournalID;
        ok(DeviceIoControl(File, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE, &Returned,
                           NULL),
           "READ through a file handle failed: %lu\n", GetLastError());
        ok(DeviceIoControl(File, FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &Read, sizeof(Read), Buffer,
                           READ_BUFFER_SIZE, &Returned, NULL),
           "UNPRIV through a file handle failed: %lu\n", GetLastError());
        {
            MFT_ENUM_DATA_V0 FileEnum;

            ZeroMemory(&FileEnum, sizeof(FileEnum));
            FileEnum.HighUsn = MAXLONGLONG;
            ok(DeviceIoControl(File, FSCTL_ENUM_USN_DATA, &FileEnum, sizeof(FileEnum), Buffer,
                               READ_BUFFER_SIZE, &Returned, NULL),
               "ENUM through a file handle failed: %lu\n", GetLastError());
        }
        ok(SendMarkHandle(File, USN_SOURCE_CLIENT_REPLICATION_MANAGEMENT, NULL, 0, sizeof(MARK_HANDLE_INFO)),
           "Marking source 8 without a volume handle failed: %lu\n", GetLastError());
        ok(SendMarkHandle(File, USN_SOURCE_CLIENT_REPLICATION_MANAGEMENT, (HANDLE)(ULONG_PTR)0x1234, 0,
                          sizeof(MARK_HANDLE_INFO)),
           "Marking source 8 with a bogus volume handle failed: %lu\n", GetLastError());
        CloseHandle(File);
    }

    for (Index = 0; Index < ARRAYSIZE(Sources); Index++)
    {
        File = OpenTestFile(MarkPath);
        if (File != INVALID_HANDLE_VALUE)
        {
            ok(SendMarkHandle(File, Sources[Index], Volume, 0, sizeof(MARK_HANDLE_INFO)),
               "Marking a handle with source %lx failed: %lu\n", Sources[Index], GetLastError());
            ok(WriteFile(File, "W", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
            CloseHandle(File);
        }
        ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, MarkRef, DirRef, L"mark.txt", Session,
                          ARRAYSIZE(Session), Sources[Index], "Marked handle");
    }
    File = OpenTestFile(MarkPath);
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, "U", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, MarkRef, DirRef, L"mark.txt", Session,
                      ARRAYSIZE(Session), 0, "Reopened unmarked handle");

    for (Index = 0; Index < ARRAYSIZE(InvalidSources); Index++)
    {
        File = OpenTestFile(MarkPath);
        if (File != INVALID_HANDLE_VALUE)
        {
            SetLastError(0xdeadbeef);
            Result = SendMarkHandle(File, InvalidSources[Index], Volume, 0, sizeof(MARK_HANDLE_INFO));
            ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER,
               "Marking with source %lx returned %d, %lu\n", InvalidSources[Index], Result, GetLastError());
            ok(WriteFile(File, "X", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
            CloseHandle(File);
        }
        ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, MarkRef, DirRef, L"mark.txt", Session,
                          ARRAYSIZE(Session), 0, "Invalid source");
    }

    File = OpenTestFile(MarkPath);
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(SendMarkHandle(File, 0, Volume, MARK_HANDLE_PROTECT_CLUSTERS, sizeof(MARK_HANDLE_INFO)),
           "Marking a handle with protected clusters failed: %lu\n", GetLastError());
        ok(WriteFile(File, "P", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, MarkRef, DirRef, L"mark.txt", Session,
                      ARRAYSIZE(Session), 0, "Protected clusters");

    File = OpenTestFile(MarkPath);
    if (File != INVALID_HANDLE_VALUE)
    {
        SetLastError(0xdeadbeef);
        Result = SendMarkHandle(File, 0, Volume, 0xFFFFFFFF, sizeof(MARK_HANDLE_INFO));
        ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER,
           "Marking with invalid handle flags returned %d, %lu\n", Result, GetLastError());
        ok(SendMarkHandle(File, USN_SOURCE_DATA_MANAGEMENT, Volume, 0x2000, sizeof(MARK_HANDLE_INFO)),
           "Marking with paging source info failed: %lu\n", GetLastError());
        ok(WriteFile(File, "Q", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, MarkRef, DirRef, L"mark.txt", Session,
                      ARRAYSIZE(Session), USN_SOURCE_DATA_MANAGEMENT, "Paging source info");

    File = OpenTestFile(MarkPath);
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(SendMarkHandle(File, USN_SOURCE_DATA_MANAGEMENT, NULL, 0, sizeof(MARK_HANDLE_INFO)),
           "Marking without a volume handle failed: %lu\n", GetLastError());
        ok(WriteFile(File, "N", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, MarkRef, DirRef, L"mark.txt", Session,
                      ARRAYSIZE(Session), USN_SOURCE_DATA_MANAGEMENT, "No volume handle");

    SetLastError(0xdeadbeef);
    Result = SendMarkHandle(Volume, USN_SOURCE_DATA_MANAGEMENT, Volume, 0, sizeof(MARK_HANDLE_INFO));
    ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "Marking the volume handle returned %d, %lu\n", Result,
       GetLastError());

    File = OpenTestFile(MarkPath);
    if (File != INVALID_HANDLE_VALUE)
    {
        SetLastError(0xdeadbeef);
        Result = SendMarkHandle(File, USN_SOURCE_DATA_MANAGEMENT, Volume, 0, 16);
        ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Marking with 16 input bytes returned %d, %lu\n",
           Result, GetLastError());
        SetLastError(0xdeadbeef);
        Result = SendMarkHandle(File, USN_SOURCE_DATA_MANAGEMENT, Volume, 0, 23);
        ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Marking with 23 input bytes returned %d, %lu\n",
           Result, GetLastError());
        CloseHandle(File);
    }

    ok(QueryJournal(Volume, &Data), "Query before the accumulated source test failed: %lu\n", GetLastError());
    Next = Data.NextUsn;
    File = OpenTestFile(AccumPath);
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(File, "1", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, AccumRef, DirRef, L"accum.txt", OneOverwrite,
                          ARRAYSIZE(OneOverwrite), 0, "Write before mark");
        ok(SendMarkHandle(File, USN_SOURCE_DATA_MANAGEMENT, Volume, 0, sizeof(MARK_HANDLE_INFO)),
           "Marking after a write failed: %lu\n", GetLastError());
        ok(WriteFile(File, "2", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, AccumRef, DirRef, L"accum.txt", AccumRest,
                      ARRAYSIZE(AccumRest), 0, "Mark after a write");

    ok(QueryJournal(Volume, &Data), "Query before the cleared source test failed: %lu\n", GetLastError());
    Next = Data.NextUsn;
    File = OpenTestFile(ClearPath);
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(SendMarkHandle(File, USN_SOURCE_DATA_MANAGEMENT, Volume, 0, sizeof(MARK_HANDLE_INFO)),
           "Marking before the clear test failed: %lu\n", GetLastError());
        ok(WriteFile(File, "1", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, ClearRef, DirRef, L"clear.txt", OneOverwrite,
                          ARRAYSIZE(OneOverwrite), USN_SOURCE_DATA_MANAGEMENT, "Write after mark");
        ok(SendMarkHandle(File, 0, NULL, 0, sizeof(MARK_HANDLE_INFO)), "Clearing the mark failed: %lu\n",
           GetLastError());
        ok(WriteFile(File, "2", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }
    ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, ClearRef, DirRef, L"clear.txt", AccumRest,
                      ARRAYSIZE(AccumRest), USN_SOURCE_DATA_MANAGEMENT, "Write after clearing the mark");

    ok(QueryJournal(Volume, &Data), "Query before the shared source test failed: %lu\n", GetLastError());
    Next = Data.NextUsn;
    File = OpenTestFile(MultiPath);
    Second = OpenTestFile(MultiPath);
    if (File != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE)
    {
        ok(SendMarkHandle(File, USN_SOURCE_DATA_MANAGEMENT, Volume, 0, sizeof(MARK_HANDLE_INFO)),
           "Marking the first handle failed: %lu\n", GetLastError());
        ok(WriteFile(Second, "A", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, MultiRef, DirRef, L"multi.txt", OneOverwrite,
                          ARRAYSIZE(OneOverwrite), 0, "Write through an unmarked handle");
        ok(WriteFile(File, "B", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After,
                       NULL), "Reading after the repeated write failed\n");
        ok(Count == 0 && After == Next, "A repeated overwrite wrote %lu records and advanced to %I64d\n", Count, After);
        CloseHandle(Second);
        ok(WriteFile(File, "C", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, MultiRef, DirRef, L"multi.txt", MultiExtend,
                          ARRAYSIZE(MultiExtend), 0, "Extend through the marked handle");
        CloseHandle(File);
        ExpectFileRecords(Volume, Data.UsnJournalID, &Next, Records, MultiRef, DirRef, L"multi.txt", MultiClose,
                          ARRAYSIZE(MultiClose), 0, "Close after the shared write");
    }
    else
    {
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        if (Second != INVALID_HANDLE_VALUE)
            CloseHandle(Second);
    }

    ok(QueryJournal(Volume, &Data), "Query before the unprivileged read tests failed: %lu\n", GetLastError());
    Next = Data.NextUsn;
    Start = Next;
    MakeTestFile(UnprivPath, "content", 7);
    UnprivRef = GetPathReference(UnprivPath);
    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = Start;
    Read.ReasonMask = MAXDWORD;
    Read.UsnJournalID = Data.UsnJournalID;
    NormalReturned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &NormalReturned, NULL);
    ok(Result && NormalReturned > sizeof(USN) + V2_NAME_OFFSET, "Normal read returned %d, %lu bytes: %lu\n", Result,
       NormalReturned, GetLastError());
    UnprivReturned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &Read, sizeof(Read), UnprivBuffer,
                             READ_BUFFER_SIZE, &UnprivReturned, NULL);
    ok(Result && UnprivReturned > sizeof(USN) + V2_NAME_OFFSET,
       "Unprivileged read returned %d, %lu bytes: %lu\n", Result, UnprivReturned, GetLastError());
    if (Result)
    {
        NormalNext = *(USN *)Buffer;
        UnprivNext = *(USN *)UnprivBuffer;
        ok(NormalNext == UnprivNext, "The normal read resumes at %I64d, the unprivileged at %I64d\n", NormalNext,
           UnprivNext);
        NormalCount = ParseRecords(Buffer, NormalReturned, NormalRecords, ARRAYSIZE(NormalRecords));
        UnprivCount = ParseRecords(UnprivBuffer, UnprivReturned, UnprivRecords, ARRAYSIZE(UnprivRecords));
        ok(NormalCount == UnprivCount && NormalCount > 0,
           "The normal read returned %lu records, the unprivileged %lu\n", NormalCount, UnprivCount);
        for (Index = 0; Index < min(NormalCount, UnprivCount); Index++)
        {
            ok(UnprivRecords[Index].Length == USN_ALIGN(V2_NAME_OFFSET) &&
               UnprivRecords[Index].NameLength == 0 && UnprivRecords[Index].NameOffset == V2_NAME_OFFSET,
               "Unprivileged record %lu has length %lu, name length %u and name offset %u\n", Index,
               UnprivRecords[Index].Length, UnprivRecords[Index].NameLength, UnprivRecords[Index].NameOffset);
            ok(UnprivRecords[Index].Usn == NormalRecords[Index].Usn &&
               UnprivRecords[Index].Frn == NormalRecords[Index].Frn &&
               UnprivRecords[Index].Parent == NormalRecords[Index].Parent &&
               UnprivRecords[Index].Reason == NormalRecords[Index].Reason &&
               UnprivRecords[Index].SourceInfo == NormalRecords[Index].SourceInfo &&
               UnprivRecords[Index].SecurityId == NormalRecords[Index].SecurityId &&
               UnprivRecords[Index].Attributes == NormalRecords[Index].Attributes &&
               UnprivRecords[Index].TimeStamp.QuadPart == NormalRecords[Index].TimeStamp.QuadPart,
               "Unprivileged record %lu differs: usn %I64d frn %I64x parent %I64x reason %08lx source %lx security %lu attributes %lx time %I64d\n",
               Index, UnprivRecords[Index].Usn, UnprivRecords[Index].Frn, UnprivRecords[Index].Parent,
               UnprivRecords[Index].Reason, UnprivRecords[Index].SourceInfo, UnprivRecords[Index].SecurityId,
               UnprivRecords[Index].Attributes, UnprivRecords[Index].TimeStamp.QuadPart);
        }
        ok(NormalCount > 0 && NormalRecords[0].Frn == UnprivRef && NormalRecords[0].NameLength == 10 * sizeof(WCHAR) &&
           !wcscmp(NormalRecords[0].Name, L"unpriv.txt"),
           "Normal first record: frn %I64x name length %u name %ls\n",
           NormalRecords[0].Frn, NormalRecords[0].NameLength, NormalRecords[0].Name);
        ok(UnprivCount > 0 && UnprivRecords[0].Frn == UnprivRef && UnprivRecords[0].Name[0] == UNICODE_NULL,
           "Unprivileged first record: frn %I64x name %ls\n", UnprivRecords[0].Frn, UnprivRecords[0].Name);
        Next = NormalNext;
    }

    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = Next;
    Read.ReasonMask = MAXDWORD;
    Read.UsnJournalID = Data.UsnJournalID;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small),
                             &Returned, NULL);
    ok(Result && Returned == sizeof(USN) && *(USN *)Small == Next,
       "An unprivileged read without waiting returned %d, %lu bytes, next %I64d\n", Result, Returned,
       Returned >= sizeof(USN) ? *(USN *)Small : -1);

    Read.UsnJournalID = Data.UsnJournalID + 1;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small),
                             &Returned, NULL);
    ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "Unprivileged read with another journal id: %d, %lu\n",
       Result, GetLastError());
    Read.UsnJournalID = Data.UsnJournalID;
    Read.StartUsn = 1;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small),
                             &Returned, NULL);
    ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "Unprivileged read from the middle of a record: %d, %lu\n",
       Result, GetLastError());
    Read.StartUsn = Next;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &Read, sizeof(Read), Small, 7, &Returned,
                             NULL);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Unprivileged read into 7 bytes: %d, %lu\n", Result,
       GetLastError());
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &Read, sizeof(Read), Small, 8, &Returned,
                             NULL);
    ok(Result && Returned == sizeof(USN) && *(USN *)Small == Next,
       "Unprivileged read into 8 bytes: %d, %lu bytes, next %I64d\n", Result, Returned,
       Returned >= sizeof(USN) ? *(USN *)Small : -1);
    Read.StartUsn = 0x100000001LL;
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Volume, FSCTL_READ_UNPRIVILEGED_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small),
                             &Returned, NULL);
    ok(Result && Returned == sizeof(USN) && *(USN *)Small == Read.StartUsn,
       "Unprivileged read past the end: %d, %lu bytes, next %I64d\n", Result, Returned,
       Returned >= sizeof(USN) ? *(USN *)Small : -1);

    for (Index = 0; Index < ARRAYSIZE(InputLengths); Index++)
    {
        ZeroMemory(&Read, sizeof(Read));
        Read.StartUsn = Next;
        Read.ReasonMask = MAXDWORD;
        Read.UsnJournalID = Data.UsnJournalID;
        ZeroMemory(Input, sizeof(Input));
        CopyMemory(Input, &Read, sizeof(Read));
        for (Which = 0; Which < 2; Which++)
        {
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(Volume,
                                     Which ? FSCTL_READ_UNPRIVILEGED_USN_JOURNAL : FSCTL_READ_USN_JOURNAL, Input,
                                     InputLengths[Index], Small, sizeof(Small), &Returned, NULL);
            ok(!Result && GetLastError() == ERROR_INVALID_USER_BUFFER,
               "%s read with %lu input bytes: %d, %lu, %lu bytes\n",
               Which ? "Unprivileged" : "Normal", InputLengths[Index], Result, GetLastError(), Returned);
        }
    }

    ok(DeleteFileW(UnprivPath), "Deleting %ls failed: %lu\n", UnprivPath, GetLastError());
    ok(DeleteFileW(MultiPath), "Deleting %ls failed: %lu\n", MultiPath, GetLastError());
    ok(DeleteFileW(ClearPath), "Deleting %ls failed: %lu\n", ClearPath, GetLastError());
    ok(DeleteFileW(AccumPath), "Deleting %ls failed: %lu\n", AccumPath, GetLastError());
    ok(DeleteFileW(MarkPath), "Deleting %ls failed: %lu\n", MarkPath, GetLastError());
    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
    StopJournal(Volume, Data.UsnJournalID);
    HeapFree(GetProcessHeap(), 0, UnprivBuffer);
    HeapFree(GetProcessHeap(), 0, Buffer);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}

START_TEST(UsnJournalReplace)
{
    static const ULONG ReplacedTarget[] = { USN_REASON_FILE_DELETE | USN_REASON_CLOSE };
    static const ULONG ReplacedLink[] = { USN_REASON_HARD_LINK_CHANGE | USN_REASON_CLOSE };
    static const ULONG RenameOldNew[] = { USN_REASON_RENAME_OLD_NAME, USN_REASON_RENAME_NEW_NAME };
    static const ULONG RenameClose[] = { USN_REASON_RENAME_NEW_NAME | USN_REASON_CLOSE };
    WCHAR DirPath[MAX_PATH], APath[MAX_PATH], BPath[MAX_PATH], A2Path[MAX_PATH], B2Path[MAX_PATH];
    WCHAR B2LinkPath[MAX_PATH], A3Path[MAX_PATH], B3Path[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data;
    PTEST_RECORD Records;
    ULONGLONG DirRef, ARef, BRef, A2Ref, B2Ref, A3Ref, B3Ref;
    USN Next, After, B2TargetUsn = 0;
    ULONG Count;
    USN RemovedSiUsn;
    struct
    {
        FILE_RENAME_INFO Info;
        WCHAR Name[MAX_PATH];
    } Rename;
    struct
    {
        FILE_LINK_INFORMATION Info;
        WCHAR Name[32];
    } Link;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    HANDLE Volume, Dir, File;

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

    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusnrep-%lu", VolumeRoot, GetCurrentProcessId());
    StringCchPrintfW(APath, ARRAYSIZE(APath), L"%ls\\A.txt", DirPath);
    StringCchPrintfW(BPath, ARRAYSIZE(BPath), L"%ls\\B.txt", DirPath);
    StringCchPrintfW(A2Path, ARRAYSIZE(A2Path), L"%ls\\A2.txt", DirPath);
    StringCchPrintfW(B2Path, ARRAYSIZE(B2Path), L"%ls\\B2.txt", DirPath);
    StringCchPrintfW(B2LinkPath, ARRAYSIZE(B2LinkPath), L"%ls\\B2link.txt", DirPath);
    StringCchPrintfW(A3Path, ARRAYSIZE(A3Path), L"%ls\\A3.txt", DirPath);
    StringCchPrintfW(B3Path, ARRAYSIZE(B3Path), L"%ls\\B3.txt", DirPath);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    DirRef = GetPathReference(DirPath);
    MakeTestFile(APath, "aaa", 3);
    MakeTestFile(BPath, "bbb", 3);
    MakeTestFile(A2Path, "a2", 2);
    MakeTestFile(B2Path, "b2", 2);
    MakeTestFile(A3Path, "a3", 2);
    MakeTestFile(B3Path, "b3", 2);
    ARef = GetPathReference(APath);
    BRef = GetPathReference(BPath);
    A2Ref = GetPathReference(A2Path);
    B2Ref = GetPathReference(B2Path);
    A3Ref = GetPathReference(A3Path);
    B3Ref = GetPathReference(B3Path);
    ok(CreateHardLinkW(B2LinkPath, B2Path, NULL), "CreateHardLinkW failed: %lu\n", GetLastError());
    ok(GetPathReference(B2LinkPath) == B2Ref, "The second link of B2.txt has another reference\n");
    ok(QueryJournal(Volume, &Data), "Query before the replace tests failed: %lu\n", GetLastError());
    Next = Data.NextUsn;

    ZeroMemory(&Rename, sizeof(Rename));
    Rename.Info.ReplaceIfExists = TRUE;
    Rename.Info.RootDirectory = NULL;
    Rename.Info.FileNameLength = (ULONG)(wcslen(BPath) * sizeof(WCHAR));
    CopyMemory(Rename.Info.FileName, BPath, Rename.Info.FileNameLength);
    File = CreateFileW(APath, GENERIC_READ | GENERIC_WRITE | DELETE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", APath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(SetFileInformationByHandle(File, FileRenameInfo, &Rename, sizeof(Rename)),
           "Renaming %ls over %ls failed: %lu\n", APath, BPath, GetLastError());
    }
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading the rename replace failed\n");
    {
        const TEST_RECORD *TargetRecord = FindRecord(Records, Count, BRef, USN_REASON_FILE_DELETE | USN_REASON_CLOSE);
        const TEST_RECORD *OldRecord = FindRecord(Records, Count, ARef, USN_REASON_RENAME_OLD_NAME);
        const TEST_RECORD *NewRecord = FindRecord(Records, Count, ARef, USN_REASON_RENAME_NEW_NAME);

        ExpectReasons(Records, Count, BRef, ReplacedTarget, ARRAYSIZE(ReplacedTarget), "Replaced target");
        ExpectReasons(Records, Count, ARef, RenameOldNew, ARRAYSIZE(RenameOldNew), "Rename replace source");
        CheckChangeRecord(TargetRecord, DirRef, L"B.txt", FILE_ATTRIBUTE_ARCHIVE, "Replaced target delete record");
        CheckChangeRecord(OldRecord, DirRef, L"A.txt", FILE_ATTRIBUTE_ARCHIVE, "Rename replace old record");
        CheckChangeRecord(NewRecord, DirRef, L"B.txt", FILE_ATTRIBUTE_ARCHIVE, "Rename replace new record");
        ok(TargetRecord && OldRecord && NewRecord && TargetRecord < OldRecord && OldRecord < NewRecord,
           "The rename replace wrote its records out of order\n");
    }
    Next = After;
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading the rename replace close record failed\n");
    ExpectReasons(Records, Count, ARef, RenameClose, ARRAYSIZE(RenameClose), "Rename replace close");
    CheckChangeRecord(FindRecord(Records, Count, ARef, USN_REASON_RENAME_NEW_NAME | USN_REASON_CLOSE), DirRef,
                      L"B.txt", FILE_ATTRIBUTE_ARCHIVE, "Rename replace close record");
    Next = After;
    File = CreateFileW(APath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND,
       "The replaced-over source name %ls still opens: %p, error %lu\n", APath, File, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    File = CreateFileW(BPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls after the replace failed: %lu\n", BPath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(FileHandleReference(File) == ARef, "The target name now holds %I64x, expected %I64x\n",
           FileHandleReference(File), ARef);
        CloseHandle(File);
    }

    ok(QueryJournal(Volume, &Data), "Query before the multi-link replace test failed: %lu\n", GetLastError());
    Next = Data.NextUsn;
    ZeroMemory(&Rename, sizeof(Rename));
    Rename.Info.ReplaceIfExists = TRUE;
    Rename.Info.RootDirectory = NULL;
    Rename.Info.FileNameLength = (ULONG)(wcslen(B2Path) * sizeof(WCHAR));
    CopyMemory(Rename.Info.FileName, B2Path, Rename.Info.FileNameLength);
    File = CreateFileW(A2Path, GENERIC_READ | GENERIC_WRITE | DELETE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", A2Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(SetFileInformationByHandle(File, FileRenameInfo, &Rename, sizeof(Rename)),
           "Renaming %ls over the multiply linked %ls failed: %lu\n", A2Path, B2Path, GetLastError());
    }
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading the multiply linked replace failed\n");
    ExpectReasons(Records, Count, B2Ref, ReplacedLink, ARRAYSIZE(ReplacedLink), "Multiply linked target");
    ExpectReasons(Records, Count, A2Ref, RenameOldNew, ARRAYSIZE(RenameOldNew), "Rename over a multiply linked target");
    {
        const TEST_RECORD *RemovedRecord =
            FindRecord(Records, Count, B2Ref, USN_REASON_HARD_LINK_CHANGE | USN_REASON_CLOSE);

        CheckChangeRecord(RemovedRecord, DirRef, L"B2.txt", FILE_ATTRIBUTE_ARCHIVE, "Removed link record");
        if (RemovedRecord)
            B2TargetUsn = RemovedRecord->Usn;
    }
    CheckChangeRecord(FindRecord(Records, Count, A2Ref, USN_REASON_RENAME_OLD_NAME), DirRef, L"A2.txt",
                      FILE_ATTRIBUTE_ARCHIVE, "Multiply linked old record");
    CheckChangeRecord(FindRecord(Records, Count, A2Ref, USN_REASON_RENAME_NEW_NAME), DirRef, L"B2.txt",
                      FILE_ATTRIBUTE_ARCHIVE, "Multiply linked new record");
    Next = After;
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading the multiply linked close record failed\n");
    ExpectReasons(Records, Count, A2Ref, RenameClose, ARRAYSIZE(RenameClose), "Multiply linked close");
    CheckChangeRecord(FindRecord(Records, Count, A2Ref, USN_REASON_RENAME_NEW_NAME | USN_REASON_CLOSE), DirRef,
                      L"B2.txt", FILE_ATTRIBUTE_ARCHIVE, "Multiply linked close record");
    Next = After;
    ok(GetPathReference(B2LinkPath) == B2Ref, "The remaining link of B2.txt changed its reference\n");
    File = CreateFileW(B2Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls after the replace failed: %lu\n", B2Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(FileHandleReference(File) == A2Ref, "The multi-link target name now holds %I64x, expected %I64x\n",
           FileHandleReference(File), A2Ref);
        CloseHandle(File);
    }

    ok(QueryJournal(Volume, &Data), "Query before the link replace test failed: %lu\n", GetLastError());
    Next = Data.NextUsn;
    Dir = CreateFileW(DirPath, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Dir != INVALID_HANDLE_VALUE, "Opening the directory %ls failed: %lu\n", DirPath, GetLastError());
    File = CreateFileW(A3Path, GENERIC_READ | GENERIC_WRITE | DELETE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", A3Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE && Dir != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(&Link, sizeof(Link));
        Link.Info.ReplaceIfExists = TRUE;
        Link.Info.RootDirectory = Dir;
        Link.Info.FileNameLength = 6 * sizeof(WCHAR);
        CopyMemory(Link.Info.FileName, L"B3.txt", Link.Info.FileNameLength);
        Status = NtSetInformationFile(File, &IoStatus, &Link.Info,
                                      FIELD_OFFSET(FILE_LINK_INFORMATION, FileName) + Link.Info.FileNameLength,
                                      FileLinkInformation);
        ok(NT_SUCCESS(Status), "Replacing the hard link target %ls failed: 0x%08lx\n", B3Path, Status);
    }
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading the hard link replace failed\n");
    ExpectReasons(Records, Count, B3Ref, ReplacedTarget, ARRAYSIZE(ReplacedTarget), "Hard link replaced target");
    ExpectReasons(Records, Count, A3Ref, ReplacedLink, ARRAYSIZE(ReplacedLink), "Hard link replace source");
    CheckChangeRecord(FindRecord(Records, Count, B3Ref, USN_REASON_FILE_DELETE | USN_REASON_CLOSE), DirRef,
                      L"B3.txt", FILE_ATTRIBUTE_ARCHIVE, "Hard link replaced target record");
    CheckChangeRecord(FindRecord(Records, Count, A3Ref, USN_REASON_HARD_LINK_CHANGE | USN_REASON_CLOSE), DirRef,
                      L"B3.txt", FILE_ATTRIBUTE_ARCHIVE, "Hard link replace source record");
    Next = After;
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    ok(ReadJournal(Volume, Data.UsnJournalID, Next, MAXDWORD, FALSE, Records, MAX_TEST_RECORDS, &Count, &After, NULL),
       "Reading after closing the hard link source handle failed\n");
    ok(Count == 0 && After == Next, "Closing the hard link source handle wrote %lu records and advanced to %I64d\n",
       Count, After);
    if (Dir != INVALID_HANDLE_VALUE)
        CloseHandle(Dir);
    ok(GetPathReference(A3Path) == A3Ref, "The original name of the hard link source changed its reference\n");
    ok(GetPathReference(B3Path) == A3Ref, "The new hard link name holds a reference other than %I64x\n", A3Ref);

    ok(ReadFileRecordSiUsn(Volume, B2Ref, &RemovedSiUsn),
       "Reading the standard information of %ls failed: %lu\n", B2LinkPath, GetLastError());
    ok(RemovedSiUsn == B2TargetUsn,
       "The removed link target stores USN %I64d, expected %I64d\n", RemovedSiUsn, B2TargetUsn);

    /*
     * Dirty pages are written back through file objects that may outlive
     * their handles.  Flushing the volume must not let such a write restore
     * the name list cached before a rename or a hard link change.
     */
    ok(FlushFileBuffers(Volume), "Flushing the volume before the remount failed: %lu\n", GetLastError());
    CloseHandle(Volume);
    Volume = INVALID_HANDLE_VALUE;
    if (ReopenAfterRemount(&Volume, "After the rename and hard link replace"))
    {
        USHORT Links = 0;
        USN PersistedSi = 0;

        ok(GetFileAttributesW(DirPath) != INVALID_FILE_ATTRIBUTES,
           "The directory is missing after the remount: %lu\n", GetLastError());
        ok(GetPathReference(BPath) == ARef, "B.txt does not resolve to %I64x after the remount\n", ARef);
        ok(GetPathReference(B2Path) == A2Ref, "B2.txt does not resolve to %I64x after the remount\n", A2Ref);
        ok(GetPathReference(B2LinkPath) == B2Ref,
           "B2link.txt does not resolve to %I64x after the remount\n", B2Ref);
        ok(GetPathReference(A3Path) == A3Ref, "A3.txt does not resolve to %I64x after the remount\n", A3Ref);
        ok(GetPathReference(B3Path) == A3Ref, "B3.txt does not resolve to %I64x after the remount\n", A3Ref);
        ok(GetFileAttributesW(APath) == INVALID_FILE_ATTRIBUTES,
           "The old source name %ls still exists after the remount\n", APath);
        ok(GetFileAttributesW(A2Path) == INVALID_FILE_ATTRIBUTES,
           "The old source name %ls still exists after the remount\n", A2Path);
        ok(FileRecordHasName(Volume, ARef, L"B.txt", &Links) && Links == 1,
           "The renamed record %I64x lost B.txt after the remount (links=%u)\n", ARef, Links);
        ok(!FileRecordHasName(Volume, ARef, L"A.txt", NULL),
           "The renamed record %I64x still has the old name A.txt\n", ARef);
        ok(FileRecordHasName(Volume, A2Ref, L"B2.txt", &Links) && Links == 1,
           "The renamed record %I64x lost B2.txt after the remount (links=%u)\n", A2Ref, Links);
        ok(FileRecordHasName(Volume, B2Ref, L"B2link.txt", &Links) && Links == 1,
           "The remaining link record %I64x lost B2link.txt after the remount (links=%u)\n", B2Ref, Links);
        ok(!FileRecordHasName(Volume, B2Ref, L"B2.txt", NULL),
           "The remaining link record %I64x still has the removed name B2.txt\n", B2Ref);
        ok(FileRecordHasName(Volume, A3Ref, L"A3.txt", &Links) && Links == 2,
           "The hard link source record %I64x lost A3.txt or its link count after the remount (links=%u)\n",
           A3Ref, Links);
        ok(FileRecordHasName(Volume, A3Ref, L"B3.txt", NULL),
           "The hard link source record %I64x lost B3.txt after the remount\n", A3Ref);
        ok(ReadFileRecordSiUsn(Volume, B2Ref, &PersistedSi),
           "Reading the persisted standard information of B2link.txt failed: %lu\n", GetLastError());
        ok(PersistedSi == B2TargetUsn,
           "The remaining link target stores persisted USN %I64d, expected %I64d\n", PersistedSi, B2TargetUsn);
    }

    ok(DeleteFileW(B3Path), "Deleting %ls failed: %lu\n", B3Path, GetLastError());
    ok(DeleteFileW(A3Path), "Deleting %ls failed: %lu\n", A3Path, GetLastError());
    ok(DeleteFileW(B2LinkPath), "Deleting %ls failed: %lu\n", B2LinkPath, GetLastError());
    ok(DeleteFileW(B2Path), "Deleting %ls failed: %lu\n", B2Path, GetLastError());
    ok(DeleteFileW(BPath), "Deleting %ls failed: %lu\n", BPath, GetLastError());
    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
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
    {
        READ_USN_JOURNAL_DATA_V0 Read;
        UCHAR Small[512];
        DWORD Returned;
        BOOL Result, GapFound = FALSE;
        USN GapEnd = 0, GapNext = 0;
        TEST_RECORD Copy;

        for (Index = 0; Index + 1 < Count; Index++)
        {
            End = Records[Index].Usn + Records[Index].Length;
            if (Records[Index + 1].Usn > End)
            {
                GapEnd = End;
                GapNext = Records[Index + 1].Usn;
                GapFound = TRUE;
                break;
            }
        }
        ok(GapFound, "No page gap was found between records\n");
        if (GapFound)
        {
            ZeroMemory(&Read, sizeof(Read));
            Read.StartUsn = GapEnd;
            Read.ReasonMask = MAXDWORD;
            Read.UsnJournalID = Data.UsnJournalID;
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small),
                                     &Returned, NULL);
            ok(Result && Returned >= sizeof(USN) + V2_NAME_OFFSET,
               "Reading from the record end %I64d before a page gap: %d, %lu, %lu bytes\n", GapEnd, Result,
               GetLastError(), Returned);
            if (Result && Returned >= sizeof(USN) + V2_NAME_OFFSET)
            {
                CopyRecord(&Copy, (const USN_RECORD_V2 *)(Small + sizeof(USN)));
                ok(Copy.Usn == GapNext, "Reading from the gap end %I64d started at %I64d, expected %I64d\n", GapEnd,
                   Copy.Usn, GapNext);
            }
            Read.StartUsn = GapEnd + sizeof(ULONGLONG);
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = DeviceIoControl(Volume, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Small, sizeof(Small),
                                     &Returned, NULL);
            ok(!Result && GetLastError() == ERROR_INVALID_PARAMETER,
               "Reading from inside a page gap at %I64d: %d, %lu\n", Read.StartUsn, Result, GetLastError());
        }
    }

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

typedef struct _USN_SYNC_READ
{
    HANDLE Volume;
    READ_USN_JOURNAL_DATA_V0 Read;
    PUCHAR Buffer;
    ULONG BufferSize;
    HANDLE Done;
    BOOL Result;
    DWORD Error;
    ULONG Returned;
} USN_SYNC_READ, *PUSN_SYNC_READ;

static
DWORD
WINAPI
UsnSyncReadThread(_In_ PVOID Parameter)
{
    PUSN_SYNC_READ Job = Parameter;
    DWORD Returned = 0;

    SetLastError(0xdeadbeef);
    Job->Result = DeviceIoControl(Job->Volume, FSCTL_READ_USN_JOURNAL, &Job->Read, sizeof(Job->Read), Job->Buffer,
                                  Job->BufferSize, &Returned, NULL);
    Job->Error = GetLastError();
    Job->Returned = Returned;
    SetEvent(Job->Done);
    return 0;
}

static
BOOL
StartSyncRead(_Out_ PUSN_SYNC_READ Job,
              _In_ HANDLE Volume,
              _In_ USN StartUsn,
              _In_ ULONGLONG Timeout,
              _In_ ULONGLONG BytesToWaitFor,
              _In_ ULONGLONG JournalId,
              _In_ PUCHAR Buffer,
              _In_ ULONG BufferSize,
              _Out_ PHANDLE Thread)
{
    ZeroMemory(Job, sizeof(*Job));
    Job->Volume = Volume;
    Job->Read.StartUsn = StartUsn;
    Job->Read.ReasonMask = MAXDWORD;
    Job->Read.Timeout = Timeout;
    Job->Read.BytesToWaitFor = BytesToWaitFor;
    Job->Read.UsnJournalID = JournalId;
    Job->Buffer = Buffer;
    Job->BufferSize = BufferSize;
    Job->Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Job->Done)
        return FALSE;
    *Thread = CreateThread(NULL, 0, UsnSyncReadThread, Job, 0, NULL);
    if (!*Thread)
    {
        CloseHandle(Job->Done);
        return FALSE;
    }
    return TRUE;
}

static
BOOL
FinishSyncRead(_Inout_ PUSN_SYNC_READ Job, _In_ HANDLE Thread, _In_ DWORD Watchdog)
{
    DWORD Wait = WaitForSingleObject(Job->Done, Watchdog);
    BOOL Completed = (Wait == WAIT_OBJECT_0);

    if (!Completed)
        CancelIoEx(Job->Volume, NULL);
    if (WaitForSingleObject(Thread, 5000) != WAIT_OBJECT_0)
        return FALSE;
    CloseHandle(Thread);
    CloseHandle(Job->Done);
    return Completed;
}

static
USN
ExpectedRecordUsn(_In_ USN Start, _In_ ULONG Length)
{
    if ((Start & (USN_PAGE_SIZE - 1)) + Length > USN_PAGE_SIZE)
        return (Start | (USN_PAGE_SIZE - 1)) + 1;
    return Start;
}

static
BOOL
PadJournalPage(_In_ HANDLE Query,
               _In_ PCWSTR DirPath,
               _In_ ULONG Needed,
               _Inout_ USN *NextUsn,
               _Inout_ ULONG *Counter)
{
    WCHAR Path[MAX_PATH];
    USN_JOURNAL_DATA_V0 Data;
    HANDLE File;

    while (((*NextUsn & (USN_PAGE_SIZE - 1)) + Needed) > USN_PAGE_SIZE)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\pad%lu.txt", DirPath, (*Counter)++);
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE)
            return FALSE;
        CloseHandle(File);
        if (!QueryJournal(Query, &Data))
            return FALSE;
        *NextUsn = Data.NextUsn;
    }
    return TRUE;
}

START_TEST(UsnJournalTimeout)
{
    WCHAR DirPath[MAX_PATH], FilePath[MAX_PATH], LongPath[MAX_PATH], SecondPath[MAX_PATH];
    WCHAR LongName[LONG_NAME_CHARS + 1], SecondName[LONG_NAME_CHARS + 1];
    USN_JOURNAL_DATA_V0 Data, Mark, Before;
    READ_USN_JOURNAL_DATA_V0 Read;
    USN_SYNC_READ Job;
    ULONG LongLength;
    ULONGLONG DirRef = 0, FileRef = 0, LongRef = 0, SecondRef = 0;
    USN Start;
    ULONG Index, Returned, PadCount = 0, PadIndex;
    HANDLE Query, Overlapped, File = INVALID_HANDLE_VALUE, First = INVALID_HANDLE_VALUE;
    HANDLE Second = INVALID_HANDLE_VALUE, Thread = NULL;
    OVERLAPPED Io;
    PUCHAR Buffer;
    BOOL Result, Pending, Done;

    if (!FindTestVolume())
        return;
    Query = OpenVolume(FALSE);
    if (Query == INVALID_HANDLE_VALUE)
        return;
    Overlapped = OpenVolume(TRUE);
    Buffer = HeapAlloc(GetProcessHeap(), 0, READ_BUFFER_SIZE);
    if (Overlapped == INVALID_HANDLE_VALUE || !Buffer || !StartJournal(Query, &Data))
    {
        if (Overlapped != INVALID_HANDLE_VALUE)
            CloseHandle(Overlapped);
        CloseHandle(Query);
        return;
    }
    ZeroMemory(&Io, sizeof(Io));
    Io.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Io.hEvent != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (!Io.hEvent)
    {
        StopJournal(Query, Data.UsnJournalID);
        HeapFree(GetProcessHeap(), 0, Buffer);
        CloseHandle(Overlapped);
        CloseHandle(Query);
        return;
    }

    StringCchPrintfW(DirPath, ARRAYSIZE(DirPath), L"%lsusntimeout-%lu", VolumeRoot, GetCurrentProcessId());
    StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\t.txt", DirPath);
    ok(CreateDirectoryW(DirPath, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());
    DirRef = GetPathReference(DirPath);
    for (Index = 0; Index < LONG_NAME_CHARS; Index++)
        LongName[Index] = L'a' + Index % 26;
    LongName[0] = L'A';
    LongName[LONG_NAME_CHARS] = UNICODE_NULL;
    wcscpy(SecondName, LongName);
    SecondName[0] = L'B';
    LongLength = USN_ALIGN(V2_NAME_OFFSET + LONG_NAME_CHARS * sizeof(WCHAR));

    ok(QueryJournal(Query, &Mark), "Query before the waiting reads failed: %lu\n", GetLastError());
    Start = Mark.NextUsn;

    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = Start;
    Read.ReasonMask = MAXDWORD;
    Read.BytesToWaitFor = 0;
    Read.Timeout = 5;
    Read.UsnJournalID = Data.UsnJournalID;
    Returned = 0;
    Result = DeviceIoControl(Query, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE, &Returned,
                             NULL);
    ok(Result && Returned == sizeof(USN) && *(USN *)Buffer == Start,
       "A read without waiting and with a timeout returned %d, %lu bytes, next %I64d, expected %I64d\n", Result,
       Returned, Returned >= sizeof(USN) ? *(USN *)Buffer : -1, Start);
    Read.Timeout = 0;
    Returned = 0;
    Result = DeviceIoControl(Query, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE, &Returned,
                             NULL);
    ok(Result && Returned == sizeof(USN) && *(USN *)Buffer == Start,
       "A read without waiting returned %d, %lu bytes, next %I64d, expected %I64d\n", Result, Returned,
       Returned >= sizeof(USN) ? *(USN *)Buffer : -1, Start);

    Read.Timeout = 5;
    Read.BytesToWaitFor = 0;
    ResetEvent(Io.hEvent);
    Returned = 0;
    Result = DeviceIoControl(Overlapped, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, &Io);
    if (!Result && GetLastError() == ERROR_IO_PENDING)
        Result = GetOverlappedResult(Overlapped, &Io, &Returned, TRUE);
    ok(Result && Returned == sizeof(USN) && *(USN *)Buffer == Start,
       "An overlapped read without waiting and with a timeout returned %d, %lu bytes, next %I64d, expected %I64d\n",
       Result, Returned, Returned >= sizeof(USN) ? *(USN *)Buffer : -1, Start);

    File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        DWORD Written;

        ok(WriteFile(File, "x", 1, &Written, NULL) && Written == 1, "WriteFile failed: %lu\n", GetLastError());
        FileRef = FileHandleReference(File);
        CloseHandle(File);
    }
    ok(QueryJournal(Query, &Before), "Query before the existing record read failed: %lu\n", GetLastError());
    ok(Before.NextUsn > Start && Before.NextUsn - Start < 100000, "The existing record span is %I64d bytes\n",
       Before.NextUsn - Start);
    ok(StartSyncRead(&Job, Query, Start, 0, 100000, Data.UsnJournalID, Buffer, READ_BUFFER_SIZE, &Thread),
       "Starting the existing record read failed: %lu\n", GetLastError());
    Done = FinishSyncRead(&Job, Thread, 5000);
    ok(Done && Job.Result,
       "A read over existing records waited for BytesToWaitFor: done %d, result %d, error %lu, returned %lu\n", Done,
       Job.Result, Job.Error, Job.Returned);
    if (Done && Job.Result)
    {
        TEST_RECORD Copy;
        BOOL Found = FALSE;

        ok(Job.Returned == sizeof(USN) + (Before.NextUsn - Start),
           "The existing record read returned %lu bytes, expected %lu\n", Job.Returned,
           (ULONG)(sizeof(USN) + Before.NextUsn - Start));
        ok(Job.Returned >= sizeof(USN) && *(USN *)Job.Buffer == Before.NextUsn,
           "The existing record read resumes at %I64d, expected %I64d\n",
           Job.Returned >= sizeof(USN) ? *(USN *)Job.Buffer : -1, Before.NextUsn);
        for (Index = sizeof(USN); Index + V2_NAME_OFFSET <= Job.Returned;)
        {
            CopyRecord(&Copy, (const USN_RECORD_V2 *)(Job.Buffer + Index));
            if (Copy.Length < V2_NAME_OFFSET)
                break;
            if (Copy.Frn == FileRef && Copy.Reason == USN_REASON_FILE_CREATE)
                Found = TRUE;
            Index += Copy.Length;
        }
        ok(Found, "The existing record read did not return the file creation record\n");
    }
    ok(DeleteFileW(FilePath), "Deleting %ls failed: %lu\n", FilePath, GetLastError());

    ok(QueryJournal(Query, &Mark), "Query before the timed read failed: %lu\n", GetLastError());
    Start = Mark.NextUsn;
    ok(PadJournalPage(Query, DirPath, LongLength, &Start, &PadCount),
       "Padding the journal page for the timed read failed: %lu\n", GetLastError());
    StringCchPrintfW(LongPath, ARRAYSIZE(LongPath), L"%ls\\%ls", DirPath, LongName);
    ok(StartSyncRead(&Job, Query, Start, 1, 1000, Data.UsnJournalID, Buffer, READ_BUFFER_SIZE, &Thread),
       "Starting the timed read failed: %lu\n", GetLastError());
    File = CreateFileW(LongPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", LongPath, GetLastError());
    LongRef = File != INVALID_HANDLE_VALUE ? FileHandleReference(File) : 0;
    Done = FinishSyncRead(&Job, Thread, 5000);
    ok(Done && Job.Result,
       "A timed read did not return a single matching record below BytesToWaitFor: done %d, result %d, error %lu, returned %lu\n",
       Done, Job.Result, Job.Error, Job.Returned);
    if (Done && Job.Result)
    {
        USN RecordUsn = ExpectedRecordUsn(Start, LongLength);

        ok(Job.Returned == sizeof(USN) + LongLength, "The timed read returned %lu bytes, expected %lu\n",
           Job.Returned, (ULONG)(sizeof(USN) + LongLength));
        ok(Job.Returned >= sizeof(USN) && *(USN *)Job.Buffer == RecordUsn + LongLength,
           "The timed read resumes at %I64d, expected %I64d\n",
           Job.Returned >= sizeof(USN) ? *(USN *)Job.Buffer : -1, RecordUsn + LongLength);
        if (Job.Returned >= sizeof(USN) + V2_NAME_OFFSET)
        {
            TEST_RECORD Copy;

            CopyRecord(&Copy, (const USN_RECORD_V2 *)(Job.Buffer + sizeof(USN)));
            ok(Copy.Usn == RecordUsn && Copy.Frn == LongRef && Copy.Parent == DirRef &&
               Copy.Reason == USN_REASON_FILE_CREATE && Copy.Attributes == FILE_ATTRIBUTE_ARCHIVE &&
               Copy.Length == LongLength && !wcscmp(Copy.Name, LongName),
               "Timed read record: usn %I64d frn %I64x parent %I64x reason %08lx attrs %lx len %lu name %ls\n",
               Copy.Usn, Copy.Frn, Copy.Parent, Copy.Reason, Copy.Attributes, Copy.Length, Copy.Name);
        }
    }
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    ok(DeleteFileW(LongPath), "Deleting %ls failed: %lu\n", LongPath, GetLastError());

    ok(QueryJournal(Query, &Mark), "Query before the threshold read failed: %lu\n", GetLastError());
    Start = Mark.NextUsn;
    StringCchPrintfW(SecondPath, ARRAYSIZE(SecondPath), L"%ls\\%ls", DirPath, SecondName);
    ok(PadJournalPage(Query, DirPath, 2 * LongLength, &Start, &PadCount),
       "Padding the journal page for the threshold read failed: %lu\n", GetLastError());
    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = Start;
    Read.ReasonMask = MAXDWORD;
    Read.BytesToWaitFor = LongLength + 1;
    Read.UsnJournalID = Data.UsnJournalID;
    ResetEvent(Io.hEvent);
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Overlapped, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, &Io);
    Pending = !Result && GetLastError() == ERROR_IO_PENDING;
    ok(Pending, "Starting the threshold read: %d, %lu\n", Result, GetLastError());
    if (Pending)
    {
        First = CreateFileW(LongPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(First != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", LongPath, GetLastError());
        LongRef = First != INVALID_HANDLE_VALUE ? FileHandleReference(First) : 0;
        SetLastError(0xdeadbeef);
        Result = GetOverlappedResult(Overlapped, &Io, &Returned, FALSE);
        ok(!Result && GetLastError() == ERROR_IO_INCOMPLETE,
           "The threshold read completed after one record: %d, %lu, %lu bytes\n", Result, GetLastError(),
           Returned);
        Second = CreateFileW(SecondPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(Second != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", SecondPath, GetLastError());
        SecondRef = Second != INVALID_HANDLE_VALUE ? FileHandleReference(Second) : 0;
        SetLastError(0xdeadbeef);
        Result = GetOverlappedResult(Overlapped, &Io, &Returned, TRUE);
        ok(Result, "The threshold read failed: %lu, %lu bytes\n", GetLastError(), Returned);
        if (Result)
        {
            USN FirstUsn = ExpectedRecordUsn(Start, LongLength);
            USN SecondUsn = ExpectedRecordUsn(FirstUsn + LongLength, LongLength);

            ok(Returned == sizeof(USN) + 2 * LongLength, "The threshold read returned %lu bytes, expected %lu\n",
               Returned, (ULONG)(sizeof(USN) + 2 * LongLength));
            ok(Returned >= sizeof(USN) && *(USN *)Buffer == SecondUsn + LongLength,
               "The threshold read resumes at %I64d, expected %I64d\n",
               Returned >= sizeof(USN) ? *(USN *)Buffer : -1, SecondUsn + LongLength);
            if (Returned >= sizeof(USN) + 2 * LongLength)
            {
                TEST_RECORD Copy;

                CopyRecord(&Copy, (const USN_RECORD_V2 *)(Buffer + sizeof(USN)));
                ok(Copy.Usn == FirstUsn && Copy.Frn == LongRef && Copy.Reason == USN_REASON_FILE_CREATE &&
                   !wcscmp(Copy.Name, LongName),
                   "First threshold record: usn %I64d frn %I64x reason %08lx name %ls\n", Copy.Usn, Copy.Frn,
                   Copy.Reason, Copy.Name);
                CopyRecord(&Copy, (const USN_RECORD_V2 *)(Buffer + sizeof(USN) + LongLength));
                ok(Copy.Usn == SecondUsn && Copy.Frn == SecondRef && Copy.Reason == USN_REASON_FILE_CREATE &&
                   !wcscmp(Copy.Name, SecondName),
                   "Second threshold record: usn %I64d frn %I64x reason %08lx name %ls\n", Copy.Usn, Copy.Frn,
                   Copy.Reason, Copy.Name);
            }
        }
    }
    if (First != INVALID_HANDLE_VALUE)
        CloseHandle(First);
    if (Second != INVALID_HANDLE_VALUE)
        CloseHandle(Second);
    ok(DeleteFileW(LongPath), "Deleting %ls failed: %lu\n", LongPath, GetLastError());
    ok(DeleteFileW(SecondPath), "Deleting %ls failed: %lu\n", SecondPath, GetLastError());

    ok(QueryJournal(Query, &Mark), "Query before the overlapped threshold read failed: %lu\n", GetLastError());
    Start = Mark.NextUsn;
    ok(PadJournalPage(Query, DirPath, LongLength, &Start, &PadCount),
       "Padding the journal page for the overlapped read failed: %lu\n", GetLastError());
    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = Start;
    Read.ReasonMask = MAXDWORD;
    Read.Timeout = 2;
    Read.BytesToWaitFor = 1000;
    Read.UsnJournalID = Data.UsnJournalID;
    ResetEvent(Io.hEvent);
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Overlapped, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, &Io);
    Pending = !Result && GetLastError() == ERROR_IO_PENDING;
    ok(Pending, "A waiting overlapped read with a timeout: %d, %lu\n", Result, GetLastError());
    if (Pending)
    {
        File = CreateFileW(LongPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", LongPath, GetLastError());
        Returned = 0;
        SetLastError(0xdeadbeef);
        Done = GetOverlappedResult(Overlapped, &Io, &Returned, FALSE);
        ok(!Done && GetLastError() == ERROR_IO_INCOMPLETE,
           "An overlapped read before BytesToWaitFor: %d, %lu, %lu bytes\n", Done, GetLastError(), Returned);
        if (!Done)
        {
            SetLastError(0xdeadbeef);
            ok(CancelIoEx(Overlapped, &Io), "CancelIoEx failed: %lu\n", GetLastError());
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = GetOverlappedResult(Overlapped, &Io, &Returned, TRUE);
            ok(!Result && GetLastError() == ERROR_OPERATION_ABORTED && Returned == 0,
               "Cancelling the waiting read: %d, %lu, %lu bytes\n", Result, GetLastError(), Returned);
        }
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        ok(DeleteFileW(LongPath), "Deleting %ls failed: %lu\n", LongPath, GetLastError());
    }

    ok(QueryJournal(Query, &Mark), "Query before the filtered read failed: %lu\n", GetLastError());
    Start = Mark.NextUsn;
    ok(PadJournalPage(Query, DirPath, 2 * USN_ALIGN(V2_NAME_OFFSET + 8 * sizeof(WCHAR)), &Start, &PadCount),
       "Padding the journal page for the filtered read failed: %lu\n", GetLastError());
    ZeroMemory(&Read, sizeof(Read));
    Read.StartUsn = Start;
    Read.ReasonMask = USN_REASON_RENAME_NEW_NAME;
    Read.Timeout = 1;
    Read.BytesToWaitFor = 1;
    Read.UsnJournalID = Data.UsnJournalID;
    ResetEvent(Io.hEvent);
    Returned = 0;
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(Overlapped, FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, READ_BUFFER_SIZE,
                             &Returned, &Io);
    Pending = !Result && GetLastError() == ERROR_IO_PENDING;
    ok(Pending, "A filtered overlapped read: %d, %lu\n", Result, GetLastError());
    if (Pending)
    {
        File = CreateFileW(FilePath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FilePath, GetLastError());
        Returned = 0;
        SetLastError(0xdeadbeef);
        Done = GetOverlappedResult(Overlapped, &Io, &Returned, FALSE);
        ok(!Done && GetLastError() == ERROR_IO_INCOMPLETE,
           "A read filtered to no matching records completed: %d, %lu, %lu bytes\n", Done, GetLastError(),
           Returned);
        if (!Done)
        {
            SetLastError(0xdeadbeef);
            ok(CancelIoEx(Overlapped, &Io), "CancelIoEx failed: %lu\n", GetLastError());
            Returned = 0;
            SetLastError(0xdeadbeef);
            Result = GetOverlappedResult(Overlapped, &Io, &Returned, TRUE);
            ok(!Result && GetLastError() == ERROR_OPERATION_ABORTED && Returned == 0,
               "Cancelling the filtered read: %d, %lu, %lu bytes\n", Result, GetLastError(), Returned);
        }
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        ok(DeleteFileW(FilePath), "Deleting %ls failed: %lu\n", FilePath, GetLastError());
    }

    for (PadIndex = 0; PadIndex < PadCount; PadIndex++)
    {
        StringCchPrintfW(FilePath, ARRAYSIZE(FilePath), L"%ls\\pad%lu.txt", DirPath, PadIndex);
        DeleteFileW(FilePath);
    }
    ok(RemoveDirectoryW(DirPath), "RemoveDirectoryW failed: %lu\n", GetLastError());
    StopJournal(Query, Data.UsnJournalID);
    CloseHandle(Io.hEvent);
    HeapFree(GetProcessHeap(), 0, Buffer);
    CloseHandle(Overlapped);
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
    File = CreateFileW(FilePath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        USN CloseUsn = -1;
        USN_JOURNAL_DATA_V0 Now;

        Returned = 0;
        Result = DeviceIoControl(File, FSCTL_WRITE_USN_CLOSE_RECORD, NULL, 0, &CloseUsn, sizeof(CloseUsn), &Returned,
                                 NULL);
        ok(Result && Returned == sizeof(CloseUsn), "Empty FSCTL_WRITE_USN_CLOSE_RECORD: %d, %lu, %lu bytes\n",
           Result, GetLastError(), Returned);
        ok(QueryJournal(Volume, &Now), "Query failed: %lu\n", GetLastError());
        ok(CloseUsn == Now.NextUsn - USN_ALIGN(V2_NAME_OFFSET + 8 * sizeof(WCHAR)),
           "The empty close record is at %I64d, the journal ends at %I64d\n", CloseUsn, Now.NextUsn);
        CloseHandle(File);
    }
    EXPECT_SESSION("Empty close record", USN_REASON_CLOSE);
    {
        HANDLE Second;
        USN CloseUsn = -1;

        File = CreateFileW(FilePath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, 0, NULL);
        Second = CreateFileW(FilePath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                             OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE,
           "Opening %ls twice failed: %lu\n", FilePath, GetLastError());
        if (File != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE)
        {
            SetFilePointer(File, 0, NULL, FILE_END);
            ok(WriteFile(File, "H", 1, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
            Returned = 0;
            Result = DeviceIoControl(File, FSCTL_WRITE_USN_CLOSE_RECORD, NULL, 0, &CloseUsn, sizeof(CloseUsn),
                                     &Returned, NULL);
            ok(Result && Returned == sizeof(CloseUsn),
               "Shared FSCTL_WRITE_USN_CLOSE_RECORD: %d, %lu, %lu bytes\n", Result, GetLastError(), Returned);
        }
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        if (Second != INVALID_HANDLE_VALUE)
            CloseHandle(Second);
    }
    EXPECT_SESSION("Close record with another handle open", USN_REASON_DATA_EXTEND,
                   USN_REASON_CLOSE | USN_REASON_DATA_EXTEND);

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
    ULONG Count, Attempt;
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
        {
            /*
             * Windows may report the close-side mapped write a few tens of
             * milliseconds after the handle closes; LiberNT reports it
             * synchronously.  Poll briefly instead of assuming either timing.
             */
            for (Attempt = 0; Attempt < 100 && Count < ARRAYSIZE(Expected); Attempt++)
            {
                Sleep(10);
                if (!ReadJournal(Volume, Data.UsnJournalID, Start, MAXDWORD, 0, Records, MAX_TEST_RECORDS, &Count,
                                 NULL, NULL))
                    break;
            }
            ExpectReasons(Records, Count, FileRef, Expected, ARRAYSIZE(Expected), "Change through a mapped view");
        }
        ok(DeleteFileW(FilePath), "DeleteFileW failed: %lu\n", GetLastError());
    }

    StopJournal(Volume, Data.UsnJournalID);
    HeapFree(GetProcessHeap(), 0, Records);
    CloseHandle(Volume);
}
