/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the file system controls of files, directories and volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <strsafe.h>
#include <winioctl.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>
#include "controlcases.h"

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define FULL_ACCESS (FILE_GENERIC_READ | FILE_GENERIC_WRITE)

typedef struct { LONGLONG Start, Length; } FILE_PART;

static WCHAR Volume[] = L"?:\\";
static HANDLE Handles[CONTROL_HANDLES];
static __declspec(align(16)) BYTE Input[CONTROL_BUFFER_LENGTH], Output[CONTROL_BUFFER_LENGTH];

static
BOOL
FindTestVolume(VOID)
{
    WCHAR Label[MAX_PATH + 1], FileSystem[MAX_PATH + 1];

    for (Volume[0] = L'C'; Volume[0] <= L'Z'; Volume[0]++)
    {
        if (GetVolumeInformationW(Volume, Label, ARRAYSIZE(Label), NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) &&
            !wcscmp(Label, TEST_VOLUME_LABEL) && !wcscmp(FileSystem, L"NTFS"))
        {
            return TRUE;
        }
    }
    skip("No NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
    return FALSE;
}

static
NTSTATUS
Send(_In_ HANDLE File, _In_ ULONG Code, _In_opt_ PVOID In, _In_ ULONG InLength, _Out_opt_ PVOID Out, _In_ ULONG OutLength,
     _Out_opt_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK Io = { { 0 } };
    NTSTATUS Status = NtFsControlFile(File, NULL, NULL, NULL, &Io, Code, In, InLength, Out, OutLength);

    if (Information)
        *Information = Io.Information;
    return Status;
}

static
HANDLE
Open(_In_ PCWSTR Name, _In_ ULONG Access)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%lsFileControls\\%ls", Volume, Name);
    File = CreateFileW(Path, Access | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_ALWAYS,
                       FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Cannot open %ls: %lu\n", Path, GetLastError());
    return File;
}

static
HANDLE
OpenVolume(VOID)
{
    WCHAR Path[] = L"\\\\.\\?:";
    HANDLE File;

    Path[4] = Volume[0];
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Cannot open the volume: %lu\n", GetLastError());
    return File;
}

static
VOID
Write(_In_ HANDLE File, _In_ LONGLONG Offset, _In_ ULONG Length)
{
    static BYTE Data[0x10000];
    LARGE_INTEGER Position;
    DWORD Written;

    Position.QuadPart = Offset;
    memset(Data, 'd', sizeof(Data));
    ok(SetFilePointerEx(File, Position, NULL, FILE_BEGIN) && WriteFile(File, Data, Length, &Written, NULL) && Written == Length,
       "Cannot write %lu bytes at %I64d: %lu\n", Length, Offset, GetLastError());
}

static
PCWSTR
TestName(_In_ PCWSTR Name)
{
    static WCHAR Paths[4][MAX_PATH];
    static ULONG Next;
    PWSTR Path = Paths[Next++ % ARRAYSIZE(Paths)];

    StringCchPrintfW(Path, MAX_PATH, L"%lsFileControls\\%ls", Volume, Name);
    return Path;
}

static
VOID
OpenAll(VOID)
{
    CreateDirectoryW(TestName(L""), NULL);
    CreateDirectoryW(TestName(L"directory"), NULL);
    CreateDirectoryW(TestName(L"junction"), NULL);
    Handles[CONTROL_FILE] = Open(L"file", FULL_ACCESS);
    Write(Handles[CONTROL_FILE], 0, 8192);
    Handles[CONTROL_READ] = Open(L"read", FULL_ACCESS);
    Write(Handles[CONTROL_READ], 0, 8192);
    CloseHandle(Handles[CONTROL_READ]);
    Handles[CONTROL_READ] = Open(L"read", FILE_READ_DATA);
    Handles[CONTROL_APPEND] = Open(L"append", FILE_APPEND_DATA);
    Handles[CONTROL_ATTRIBUTES] = Open(L"attributes", FILE_WRITE_ATTRIBUTES);
    Handles[CONTROL_STREAM] = Open(L"stream:s", FULL_ACCESS);
    Write(Handles[CONTROL_STREAM], 0, 8192);
    Handles[CONTROL_DIRECTORY] = Open(L"directory", FULL_ACCESS);
    Handles[CONTROL_JUNCTION] = Open(L"junction", FULL_ACCESS);
    Handles[CONTROL_VOLUME] = OpenVolume();
    ok_ntstatus(Send(Handles[CONTROL_JUNCTION], FSCTL_SET_REPARSE_POINT, (PVOID)ControlJunction, sizeof(ControlJunction), NULL, 0,
                     NULL), STATUS_SUCCESS);
}

static
VOID
CloseAll(VOID)
{
    static PCWSTR const Files[] = { L"file", L"read", L"append", L"attributes", L"stream" };
    ULONG Index;

    for (Index = 0; Index < CONTROL_HANDLES; Index++)
        CloseHandle(Handles[Index]);
    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
        ok(DeleteFileW(TestName(Files[Index])), "Cannot delete %ls: %lu\n", Files[Index], GetLastError());
    ok(RemoveDirectoryW(TestName(L"directory")), "Cannot delete the directory: %lu\n", GetLastError());
    ok(RemoveDirectoryW(TestName(L"junction")), "Cannot delete the junction: %lu\n", GetLastError());
    ok(RemoveDirectoryW(TestName(L"")), "Cannot delete the test directory: %lu\n", GetLastError());
}

static
VOID
TestAnswers(VOID)
{
    ULONG Index, Handle;

    for (Index = 0; Index < ARRAYSIZE(ControlCases); Index++)
    {
        const CONTROL_CASE *Case = &ControlCases[Index];
        PCSTR Answers = Case->Answers;
        CHAR Expected[32], Answer[32];

        OpenAll();
        for (Handle = 0; Handle < CONTROL_HANDLES; Handle++)
        {
            ULONG_PTR Information;
            NTSTATUS Status;

            if (!ControlNextAnswer(&Answers, Expected))
                continue;
            ControlFillInput(Case->Code, Input);
            Status = Send(Handles[Handle], Case->Code, Input, Case->InputLength, Output, Case->OutputLength, &Information);
            ControlDescribe(Answer, Status, Information);
            ok(!strcmp(Answer, Expected), "%s, %lu in, %lu out, handle %lu: %s, expected %s\n", Case->Name, Case->InputLength,
               Case->OutputLength, Handle, Answer, Expected);
        }
        CloseAll();
    }
}

/* The reasons the change journal gained for the file, all in one */
static
ULONG
Reasons(_In_ PCWSTR Name, _Inout_ USN *Next)
{
    static __declspec(align(8)) BYTE Buffer[0x10000];
    READ_USN_JOURNAL_DATA_V0 Read = { *Next, 0xFFFFFFFF };
    USN_JOURNAL_DATA_V0 Journal;
    PUSN_RECORD_V2 Record;
    ULONG_PTR Length = 0;
    ULONG Offset, Found = 0;

    ok_ntstatus(Send(Handles[CONTROL_VOLUME], FSCTL_QUERY_USN_JOURNAL, NULL, 0, &Journal, sizeof(Journal), NULL), STATUS_SUCCESS);
    Read.UsnJournalID = Journal.UsnJournalID;
    ok_ntstatus(Send(Handles[CONTROL_VOLUME], FSCTL_READ_USN_JOURNAL, &Read, sizeof(Read), Buffer, sizeof(Buffer), &Length),
                STATUS_SUCCESS);
    for (Offset = sizeof(USN); Offset + sizeof(*Record) <= Length; Offset += Record->RecordLength)
    {
        Record = (PUSN_RECORD_V2)(Buffer + Offset);
        if (Record->FileNameLength == wcslen(Name) * sizeof(WCHAR) &&
            !memcmp((PBYTE)Record + Record->FileNameOffset, Name, Record->FileNameLength))
        {
            Found |= Record->Reason;
        }
    }
    *Next = *(USN *)Buffer;
    return Found;
}

/* The end of the last change can reach the journal a moment after the handle is closed */
static
VOID
WaitForClose(_In_ PCWSTR Name, _Inout_ USN *Next)
{
    ULONG Found, Tries;

    Found = Reasons(Name, Next);
    for (Tries = 0; !(Found & USN_REASON_CLOSE) && Tries < 200; Tries++)
    {
        Sleep(10);
        Found |= Reasons(Name, Next);
    }
    ok(Found & USN_REASON_CLOSE, "%S was closed, but the journal only has the reasons %lx\n", Name, Found);
}

static
VOID
TestJournal(VOID)
{
    static const struct { PCSTR Name; LONGLONG Start, End; ULONG Reason; } Zeros[] =
    {
        { "an empty range", 0, 0, 0 },
        { "a range past the end", 0x10000, 0x20000, 0 },
        { "a range in the file", 0, 4096, USN_REASON_DATA_OVERWRITE },
    };
    static const struct { PCSTR Name; ULONG Code; BYTE Value; ULONG InputLength, Reason; } Changes[] =
    {
        { "deleting no id", FSCTL_DELETE_OBJECT_ID, 0, 0, 0 },
        { "ending no holes", FSCTL_SET_SPARSE, 0, 1, 0 },
        { "ending no compression", FSCTL_SET_COMPRESSION, 0, 2, 0 },
        { "allowing holes", FSCTL_SET_SPARSE, 1, 1, USN_REASON_BASIC_INFO_CHANGE },
        { "allowing holes again", FSCTL_SET_SPARSE, 1, 1, 0 },
        { "ending holes", FSCTL_SET_SPARSE, 0, 1, USN_REASON_BASIC_INFO_CHANGE },
        { "compression", FSCTL_SET_COMPRESSION, 1, 2, USN_REASON_COMPRESSION_CHANGE },
    };
    CREATE_USN_JOURNAL_DATA Create = { 0x100000, 0x40000 };
    BOOL IsChanged = FALSE;
    ULONG Index, Found;
    HANDLE File;
    USN Next = 0;

    OpenAll();
    ok_ntstatus(Send(Handles[CONTROL_VOLUME], FSCTL_CREATE_USN_JOURNAL, &Create, sizeof(Create), NULL, 0, NULL), STATUS_SUCCESS);
    for (Index = 0; Index < ARRAYSIZE(Zeros) + ARRAYSIZE(Changes); Index++)
    {
        WCHAR Name[16];
        PCSTR What;
        ULONG Expected;

        StringCchPrintfW(Name, ARRAYSIZE(Name), L"journal%lu", Index < ARRAYSIZE(Zeros) ? Index : ARRAYSIZE(Zeros));
        File = Open(Name, FULL_ACCESS);
        if (Index <= ARRAYSIZE(Zeros))
        {
            Write(File, 0, 8192);
            IsChanged = TRUE;
        }
        CloseHandle(File);
        if (IsChanged)
            WaitForClose(Name, &Next);
        File = Open(Name, FULL_ACCESS);
        memset(Input, 0, 16);
        if (Index < ARRAYSIZE(Zeros))
        {
            What = Zeros[Index].Name;
            Expected = Zeros[Index].Reason;
            ((PLONGLONG)Input)[0] = Zeros[Index].Start;
            ((PLONGLONG)Input)[1] = Zeros[Index].End;
            ok_ntstatus(Send(File, FSCTL_SET_ZERO_DATA, Input, 16, NULL, 0, NULL), STATUS_SUCCESS);
        }
        else
        {
            What = Changes[Index - ARRAYSIZE(Zeros)].Name;
            Expected = Changes[Index - ARRAYSIZE(Zeros)].Reason;
            Input[0] = Changes[Index - ARRAYSIZE(Zeros)].Value;
            ok_ntstatus(Send(File, Changes[Index - ARRAYSIZE(Zeros)].Code, Input, Changes[Index - ARRAYSIZE(Zeros)].InputLength,
                             NULL, 0, NULL), STATUS_SUCCESS);
        }
        Found = Reasons(Name, &Next);
        ok(Found == Expected, "%s gave the reasons %lx, expected %lx\n", What, Found, Expected);
        IsChanged = Found != 0;
        CloseHandle(File);
        if (Index < ARRAYSIZE(Zeros) || Index == ARRAYSIZE(Zeros) + ARRAYSIZE(Changes) - 1)
            DeleteFileW(TestName(Name));
    }
    CloseAll();
}

static
VOID
TestVolumeAnswers(VOID)
{
    PNTFS_FILE_RECORD_OUTPUT_BUFFER Record = (PNTFS_FILE_RECORD_OUTPUT_BUFFER)Output;
    PNTFS_VOLUME_DATA_BUFFER Data = (PNTFS_VOLUME_DATA_BUFFER)Output;
    PNTFS_EXTENDED_VOLUME_DATA Extended = (PNTFS_EXTENDED_VOLUME_DATA)(Data + 1);
    PVOLUME_BITMAP_BUFFER Bitmap = (PVOLUME_BITMAP_BUFFER)Output;
    LONGLONG Records, Clusters, Number;
    ULONG_PTR Length;

    OpenAll();
    memset(Output, 0xEE, sizeof(Output));
    ok_ntstatus(Send(Handles[CONTROL_FILE], FSCTL_GET_NTFS_VOLUME_DATA, NULL, 0, Output, 113, &Length), STATUS_SUCCESS);
    ok_size_t(Length, 112);
    ok_hex(Extended->ByteCount, 16);
    ok_int(Extended->MajorVersion, 3);
    ok_int(Extended->MinorVersion, 1);
    ok(Extended->BytesPerPhysicalSector >= 512, "The physical sector has %lu bytes\n", Extended->BytesPerPhysicalSector);
    ok(Extended->LfsMajorVersion == 1 || Extended->LfsMajorVersion == 2, "The log has the version %u\n", Extended->LfsMajorVersion);
    ok_hex(Output[112], 0xEE);
    Records = Data->MftValidDataLength.QuadPart / Data->BytesPerFileRecordSegment;
    Clusters = Data->TotalClusters.QuadPart;

    ok_ntstatus(Send(Handles[CONTROL_VOLUME], FSCTL_GET_NTFS_FILE_RECORD, &Records, 8, Output, sizeof(Output), &Length),
                STATUS_INVALID_PARAMETER);
    Number = 0x0009000100000005LL;
    memset(Output, 0xEE, sizeof(Output));
    ok_ntstatus(Send(Handles[CONTROL_VOLUME], FSCTL_GET_NTFS_FILE_RECORD, &Number, 8, Output, 100, &Length), STATUS_BUFFER_OVERFLOW);
    ok_size_t(Length, 100);
    ok(Record->FileReferenceNumber.QuadPart == 5, "The record has the number %I64x\n", Record->FileReferenceNumber.QuadPart);
    ok_hex(Record->FileRecordLength, 1024);
    ok(!memcmp(Record->FileRecordBuffer, "FILE", 4), "The record does not begin with its mark\n");
    ok_hex(Output[100], 0xEE);

    ok_ntstatus(Send(Handles[CONTROL_VOLUME], FSCTL_GET_VOLUME_BITMAP, &Clusters, 8, Output, 24, &Length), STATUS_INVALID_PARAMETER);
    Number = Clusters - 1;
    ok_ntstatus(Send(Handles[CONTROL_VOLUME], FSCTL_GET_VOLUME_BITMAP, &Number, 8, Output, 24, &Length), STATUS_SUCCESS);
    ok_size_t(Length, FIELD_OFFSET(VOLUME_BITMAP_BUFFER, Buffer) + 1);
    ok(Bitmap->StartingLcn.QuadPart == (Number & ~7LL), "The bitmap begins at %I64x\n", Bitmap->StartingLcn.QuadPart);
    ok(Bitmap->BitmapSize.QuadPart == Clusters - (Number & ~7LL), "The bitmap has %I64x bits\n", Bitmap->BitmapSize.QuadPart);
    CloseAll();
}

static
VOID
TestRanges(VOID)
{
    FILE_PART Whole = { 0, 0x100000 }, Late = { 4096, 0x100000 }, Parts[4], Hole = { 0x10000, 0x80000 };
    USHORT Lznt1 = COMPRESSION_FORMAT_LZNT1;
    HANDLE File, Stream;
    ULONG_PTR Length;
    LONGLONG Vcn = 0;

    OpenAll();
    File = Handles[CONTROL_FILE];
    Stream = Handles[CONTROL_STREAM];
    ok_ntstatus(Send(File, FSCTL_QUERY_ALLOCATED_RANGES, &Late, 16, Parts, sizeof(Parts), &Length), STATUS_SUCCESS);
    ok_size_t(Length, 16);
    ok(Parts[0].Start == 4096 && Parts[0].Length == 4096, "The range is %I64x with %I64x bytes\n", Parts[0].Start, Parts[0].Length);
    Late.Start = 8192;
    ok_ntstatus(Send(File, FSCTL_QUERY_ALLOCATED_RANGES, &Late, 16, Parts, sizeof(Parts), &Length), STATUS_SUCCESS);
    ok_size_t(Length, 0);
    ok_ntstatus(Send(File, FSCTL_QUERY_ALLOCATED_RANGES, NULL, 16, Parts, 1, NULL), STATUS_INVALID_USER_BUFFER);
    ok_ntstatus(Send(File, FSCTL_QUERY_ALLOCATED_RANGES, &Whole, 16, (PVOID)0x10, 64, NULL), STATUS_INVALID_USER_BUFFER);
    ok_ntstatus(Send(File, FSCTL_QUERY_ALLOCATED_RANGES, &Whole, 16, (PBYTE)Parts + 1, 32, NULL), STATUS_INVALID_USER_BUFFER);
    ok_ntstatus(Send(File, FSCTL_GET_RETRIEVAL_POINTERS, (PVOID)0x10, 8, Output, 64, NULL), STATUS_INVALID_USER_BUFFER);
    ok_ntstatus(Send(File, FSCTL_GET_RETRIEVAL_POINTERS, &Vcn, 8, (PVOID)0x10, 64, NULL), STATUS_INVALID_USER_BUFFER);
    ok_ntstatus(Send(Handles[CONTROL_VOLUME], FSCTL_GET_VOLUME_BITMAP, &Vcn, 8, (PVOID)0x10, 64, NULL), STATUS_INVALID_USER_BUFFER);

    ok_ntstatus(Send(Stream, FSCTL_SET_COMPRESSION, &Lznt1, sizeof(Lznt1), NULL, 0, NULL), STATUS_SUCCESS);
    ok_ntstatus(Send(Stream, FSCTL_QUERY_ALLOCATED_RANGES, &Whole, 16, Parts, sizeof(Parts), &Length), STATUS_SUCCESS);
    ok_size_t(Length, 16);
    ok(Parts[0].Start == 0 && Parts[0].Length == 8192, "The range is %I64x with %I64x bytes\n", Parts[0].Start, Parts[0].Length);

    Write(File, 0x80000, 0x10000);
    ok_ntstatus(Send(File, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, NULL), STATUS_SUCCESS);
    ok_ntstatus(Send(File, FSCTL_SET_ZERO_DATA, &Hole, 16, NULL, 0, NULL), STATUS_SUCCESS);
    ok_ntstatus(Send(File, FSCTL_QUERY_ALLOCATED_RANGES, &Whole, 16, Parts, 31, &Length), STATUS_BUFFER_OVERFLOW);
    ok_size_t(Length, 16);
    ok_ntstatus(Send(File, FSCTL_QUERY_ALLOCATED_RANGES, &Whole, 16, Parts, sizeof(Parts), &Length), STATUS_SUCCESS);
    ok_size_t(Length, 32);
    ok(Parts[0].Start == 0 && Parts[0].Length == 0x10000, "The range is %I64x with %I64x bytes\n", Parts[0].Start, Parts[0].Length);
    ok(Parts[1].Start == 0x80000 && Parts[1].Length == 0x10000, "The range is %I64x with %I64x bytes\n", Parts[1].Start, Parts[1].Length);
    CloseAll();
}

static
VOID
TestReparse(VOID)
{
    static const ULONG Tagged[] = { 0x80001234, 16, 1, 2, 3, 4 }, Reserved[] = { 1, 0 }, Other[] = { 0x80001235, 0 };
    static const ULONG Named[] = { 0x1234, 4, 11, 12, 13, 14, 15 }, OtherName[] = { 0x1234, 4, 11, 12, 13, 99, 15 };
    ULONG_PTR Length;
    HANDLE File, Stream;

    OpenAll();
    File = Handles[CONTROL_FILE];
    Stream = Handles[CONTROL_STREAM];
    ok_ntstatus(Send(File, FSCTL_SET_REPARSE_POINT, (PVOID)Reserved, 8, NULL, 0, NULL), STATUS_IO_REPARSE_TAG_INVALID);
    ok_ntstatus(Send(File, FSCTL_SET_REPARSE_POINT, (PVOID)Tagged, 24, NULL, 0, NULL), STATUS_SUCCESS);
    ok_ntstatus(Send(File, FSCTL_SET_REPARSE_POINT, (PVOID)Other, 8, NULL, 0, NULL), STATUS_IO_REPARSE_TAG_MISMATCH);
    ok_ntstatus(Send(File, FSCTL_GET_REPARSE_POINT, NULL, 0, Output, 23, NULL), STATUS_BUFFER_TOO_SMALL);
    ok_ntstatus(Send(File, FSCTL_GET_REPARSE_POINT, NULL, 0, Output, 24, &Length), STATUS_SUCCESS);
    ok_size_t(Length, 24);
    ok(!memcmp(Output, Tagged, 24), "The reparse point came back changed\n");

    ok_ntstatus(Send(Stream, FSCTL_SET_REPARSE_POINT, (PVOID)Named, 28, NULL, 0, NULL), STATUS_SUCCESS);
    ok_ntstatus(Send(Stream, FSCTL_SET_REPARSE_POINT, (PVOID)OtherName, 28, NULL, 0, NULL), STATUS_REPARSE_ATTRIBUTE_CONFLICT);
    ok_ntstatus(Send(Stream, FSCTL_DELETE_REPARSE_POINT, (PVOID)Tagged, 8, NULL, 0, NULL), STATUS_IO_REPARSE_DATA_INVALID);

    ok_ntstatus(Send(Handles[CONTROL_JUNCTION], FSCTL_GET_REPARSE_POINT, NULL, 0, Output, 30, &Length), STATUS_BUFFER_OVERFLOW);
    ok_size_t(Length, 30);
    ok(!memcmp(Output, ControlJunction, 30), "The junction came back changed\n");
    CloseAll();
}

static
VOID
TestShrink(VOID)
{
    PNTFS_VOLUME_DATA_BUFFER Data = (PNTFS_VOLUME_DATA_BUFFER)Output;
    SHRINK_VOLUME_INFORMATION Request = { ShrinkPrepare };
    HANDLE File, Second;
    LONGLONG Sectors;

    OpenAll();
    File = Handles[CONTROL_VOLUME];
    Second = OpenVolume();
    ok_ntstatus(Send(File, FSCTL_GET_NTFS_VOLUME_DATA, NULL, 0, Output, sizeof(*Data), NULL), STATUS_SUCCESS);
    Sectors = Data->NumberSectors.QuadPart;
    Request.NewNumberOfSectors = 1;
    ok_ntstatus(Send(File, FSCTL_SHRINK_VOLUME, &Request, sizeof(Request), NULL, 0, NULL), STATUS_INVALID_PARAMETER);
    Request.NewNumberOfSectors = Sectors - 64;
    Request.ShrinkRequestType = ShrinkAbort;
    ok_ntstatus(Send(File, FSCTL_SHRINK_VOLUME, &Request, sizeof(Request), NULL, 0, NULL), STATUS_INVALID_PARAMETER);
    Request.ShrinkRequestType = ShrinkPrepare;
    ok_ntstatus(Send(File, FSCTL_SHRINK_VOLUME, &Request, sizeof(Request), NULL, 0, NULL), STATUS_SUCCESS);
    ok_ntstatus(Send(Second, FSCTL_SHRINK_VOLUME, &Request, sizeof(Request), NULL, 0, NULL), STATUS_DEVICE_BUSY);
    Request.ShrinkRequestType = ShrinkAbort;
    ok_ntstatus(Send(File, FSCTL_SHRINK_VOLUME, &Request, sizeof(Request), NULL, 0, NULL), STATUS_INVALID_PARAMETER);
    Request.NewNumberOfSectors = 0;
    ok_ntstatus(Send(Second, FSCTL_SHRINK_VOLUME, &Request, sizeof(Request), NULL, 0, NULL), STATUS_INVALID_PARAMETER);
    ok_ntstatus(Send(File, FSCTL_SHRINK_VOLUME, &Request, sizeof(Request), NULL, 0, NULL), STATUS_SUCCESS);
    CloseHandle(Second);
    CloseAll();
}

START_TEST(FileControls)
{
    if (!FindTestVolume())
        return;
    TestAnswers();
    TestVolumeAnswers();
    TestRanges();
    TestReparse();
    TestShrink();
    TestJournal();
}
