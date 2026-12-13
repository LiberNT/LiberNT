/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test cached appends to sparse streams
 * COPYRIGHT:   Copyright 2026 Terrace Hung <terrace@terrace.zone>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <winioctl.h>
#include <strsafe.h>

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define RECORD_SIZE 4083
#define RECORD_COUNT 16436 /* a little over 64 MiB */
#define MIXED_RECORDS 1028 /* a little over 4 MiB per stream */
#define FULL_CHUNK 65536
#define FULL_FLUSH_CHUNKS 16
#define FULL_SPARE (16 * 1024 * 1024)
#define ATTR_DATA 0x80
#define ATTR_END 0xFFFFFFFF

static WCHAR VolumeRoot[] = L"?:\\";
static WCHAR VolumeDevice[] = L"\\\\.\\?:";
static WCHAR TestDir[MAX_PATH];
static UCHAR Record[RECORD_SIZE];
static UCHAR Read[RECORD_SIZE];
static UCHAR Chunk[FULL_CHUNK];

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
            VolumeDevice[4] = Letter;
            return TRUE;
        }
    }
    return FALSE;
}

/* CreateDirectoryW fails on a name collision, so nothing of someone else's is touched */
static
BOOL
CreateTestDir(VOID)
{
    ULONG Attempt;

    for (Attempt = 0; Attempt < 8; Attempt++)
    {
        if (FAILED(StringCchPrintfW(TestDir, ARRAYSIZE(TestDir), L"%sSparseAppend-%lu-%lu-%lu",
                                    VolumeRoot, GetCurrentProcessId(), GetTickCount(), Attempt)))
            return FALSE;
        if (CreateDirectoryW(TestDir, NULL))
            return TRUE;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            break;
    }
    return FALSE;
}

static
PCWSTR
TestPath(_In_ PCWSTR Name)
{
    static WCHAR Path[4][MAX_PATH];
    static ULONG Next;
    PWSTR Buffer = Path[Next++ % ARRAYSIZE(Path)];

    StringCchPrintfW(Buffer, MAX_PATH, L"%s\\%s", TestDir, Name);
    return Buffer;
}

static
HANDLE
CreateNew(_In_ PCWSTR Path)
{
    HANDLE File;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "creating %ls failed: %lu\n", Path, GetLastError());
    return File;
}

static
BOOL
SetSparse(_In_ HANDLE File, _In_ PCWSTR Path)
{
    DWORD Done;
    BOOL Result;

    Result = DeviceIoControl(File, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Done, NULL);
    ok(Result, "FSCTL_SET_SPARSE on %ls failed: %lu\n", Path, GetLastError());
    return Result;
}

static
VOID
FillRecord(_Out_ PUCHAR Buffer, _In_ ULONG Index, _In_ UCHAR Seed)
{
    ULONG i;

    for (i = 0; i < RECORD_SIZE; i++)
        Buffer[i] = (UCHAR)(Index * 7 + i * 13 + Seed);
}

static
UCHAR
PatternByte(_In_ ULONGLONG Offset)
{
    return (UCHAR)(Offset * 131 + (Offset >> 12));
}

static
BOOL
AppendRecord(_In_ HANDLE File, _In_ ULONG Index, _In_ UCHAR Seed, _In_ PCWSTR Path)
{
    DWORD Done = 0;

    FillRecord(Record, Index, Seed);
    if (!WriteFile(File, Record, RECORD_SIZE, &Done, NULL) || Done != RECORD_SIZE)
    {
        ok(0, "append %lu to %ls failed: %lu, wrote %lu\n", Index, Path, GetLastError(), Done);
        return FALSE;
    }
    return TRUE;
}

/* Appends RECORD_COUNT records through the cache and returns the time it took in milliseconds, or -1 */
static
LONGLONG
AppendRecords(_In_ PCWSTR Path, _In_ BOOL Sparse)
{
    LARGE_INTEGER Frequency, Start, End, Size;
    HANDLE File;
    LONGLONG Ms = -1;
    ULONG i;

    File = CreateNew(Path);
    if (File == INVALID_HANDLE_VALUE)
        return -1;
    if (Sparse && !SetSparse(File, Path))
        goto Done;
    if (!QueryPerformanceFrequency(&Frequency) || Frequency.QuadPart == 0 ||
        !QueryPerformanceCounter(&Start))
    {
        ok(0, "the performance counter failed: %lu\n", GetLastError());
        goto Done;
    }
    for (i = 0; i < RECORD_COUNT; i++)
    {
        if (!AppendRecord(File, i, 0, Path))
            goto Done;
    }
    if (!FlushFileBuffers(File))
    {
        ok(0, "flushing %ls failed: %lu\n", Path, GetLastError());
        goto Done;
    }
    if (!QueryPerformanceCounter(&End))
    {
        ok(0, "the performance counter failed: %lu\n", GetLastError());
        goto Done;
    }
    if (!GetFileSizeEx(File, &Size))
    {
        ok(0, "GetFileSizeEx on %ls failed: %lu\n", Path, GetLastError());
        goto Done;
    }
    ok_eq_longlong(Size.QuadPart, (LONGLONG)RECORD_SIZE * RECORD_COUNT);
    Ms = (End.QuadPart - Start.QuadPart) * 1000 / Frequency.QuadPart;
Done:
    CloseHandle(File);
    return Ms;
}

/* Reads the flags of the $DATA attribute named Name ("" for the unnamed one) from the base file record */
static
BOOL
GetDataAttributeFlags(_In_ HANDLE File, _In_ PCWSTR Name, _Out_ PUSHORT Flags)
{
    static UCHAR Buffer[sizeof(NTFS_FILE_RECORD_OUTPUT_BUFFER) + 4096];
    PNTFS_FILE_RECORD_OUTPUT_BUFFER Output = (PNTFS_FILE_RECORD_OUTPUT_BUFFER)Buffer;
    NTFS_FILE_RECORD_INPUT_BUFFER Input;
    BY_HANDLE_FILE_INFORMATION Info;
    ULONG Offset, NameLength = (ULONG)wcslen(Name);
    HANDLE Volume;
    DWORD Returned;
    BOOL Result;

    if (!GetFileInformationByHandle(File, &Info))
    {
        ok(0, "GetFileInformationByHandle failed: %lu\n", GetLastError());
        return FALSE;
    }
    Volume = CreateFileW(VolumeDevice, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "opening the volume failed: %lu\n", GetLastError());
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;
    Input.FileReferenceNumber.HighPart = Info.nFileIndexHigh & 0xFFFF;
    Input.FileReferenceNumber.LowPart = Info.nFileIndexLow;
    Result = DeviceIoControl(Volume, FSCTL_GET_NTFS_FILE_RECORD, &Input, sizeof(Input),
                             Buffer, sizeof(Buffer), &Returned, NULL);
    ok(Result, "FSCTL_GET_NTFS_FILE_RECORD failed: %lu\n", GetLastError());
    CloseHandle(Volume);
    if (!Result)
        return FALSE;

    Offset = *(PUSHORT)(Output->FileRecordBuffer + 0x14);
    while (Offset + 16 <= Output->FileRecordLength)
    {
        PUCHAR Attribute = Output->FileRecordBuffer + Offset;
        ULONG Type = *(PULONG)Attribute;
        ULONG Length = *(PULONG)(Attribute + 4);

        if (Type == ATTR_END || Length == 0 || Offset + Length > Output->FileRecordLength)
            break;
        if (Type == ATTR_DATA && Attribute[9] == NameLength &&
            !memcmp(Attribute + *(PUSHORT)(Attribute + 10), Name, NameLength * sizeof(WCHAR)))
        {
            *Flags = *(PUSHORT)(Attribute + 12);
            return TRUE;
        }
        Offset += Length;
    }
    trace("no $DATA attribute named \"%ls\" in the base file record\n", Name);
    return FALSE;
}

/* Reopens a stream and checks its size, allocation and data */
static
VOID
CheckStream(_In_ PCWSTR Path, _In_ ULONG Records, _In_ UCHAR Seed)
{
    FILE_ALLOCATED_RANGE_BUFFER Query, Ranges[8];
    FILE_STANDARD_INFO Standard;
    OVERLAPPED Overlapped;
    LONGLONG Bytes = (LONGLONG)RECORD_SIZE * Records;
    HANDLE File;
    DWORD Done;
    ULONG i;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "opening %ls failed: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    if (GetFileInformationByHandleEx(File, FileStandardInfo, &Standard, sizeof(Standard)))
    {
        ok(Standard.EndOfFile.QuadPart == Bytes, "%ls: size %I64d, expected %I64d\n",
           Path, Standard.EndOfFile.QuadPart, Bytes);
        ok(Standard.AllocationSize.QuadPart >= Bytes, "%ls: allocation %I64d is below the %I64d bytes written\n",
           Path, Standard.AllocationSize.QuadPart, Bytes);
    }
    else
    {
        ok(0, "FileStandardInfo on %ls failed: %lu\n", Path, GetLastError());
    }

    /* Appends leave no hole: one allocated range from 0 that covers the data */
    Query.FileOffset.QuadPart = 0;
    Query.Length.QuadPart = Bytes;
    Done = 0;
    if (DeviceIoControl(File, FSCTL_QUERY_ALLOCATED_RANGES, &Query, sizeof(Query), Ranges, sizeof(Ranges),
                        &Done, NULL))
    {
        ok(Done == sizeof(Ranges[0]), "%ls: %lu bytes of allocated ranges, expected one range\n", Path, Done);
        if (Done >= sizeof(Ranges[0]))
        {
            ok(Ranges[0].FileOffset.QuadPart == 0 && Ranges[0].Length.QuadPart >= Bytes,
               "%ls: allocated range %I64d+%I64d\n", Path, Ranges[0].FileOffset.QuadPart,
               Ranges[0].Length.QuadPart);
        }
    }
    else
    {
        ok(0, "FSCTL_QUERY_ALLOCATED_RANGES on %ls failed: %lu\n", Path, GetLastError());
    }

    for (i = 0; i < Records; i++)
    {
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.Offset = (DWORD)((ULONGLONG)i * RECORD_SIZE);
        Done = 0;
        if (!ReadFile(File, Read, RECORD_SIZE, &Done, &Overlapped) || Done != RECORD_SIZE)
        {
            ok(0, "%ls: reading record %lu failed: %lu\n", Path, i, GetLastError());
            break;
        }
        FillRecord(Record, i, Seed);
        if (memcmp(Read, Record, RECORD_SIZE))
        {
            ok(0, "%ls: record %lu differs\n", Path, i);
            break;
        }
    }
    CloseHandle(File);
}

static
VOID
TestAppend(VOID)
{
    PCWSTR Plain = TestPath(L"plain.bin");
    PCWSTR Sparse = TestPath(L"sparse.bin");
    LONGLONG PlainMs, SparseMs;
    DWORD Attributes;

    PlainMs = AppendRecords(Plain, FALSE);
    SparseMs = AppendRecords(Sparse, TRUE);
    if (PlainMs >= 0 && SparseMs >= 0)
    {
        /* Benchmark only: the same appends to a plain and a sparse file */
        trace("plain %I64d ms, sparse %I64d ms\n", PlainMs, SparseMs);
        Attributes = GetFileAttributesW(Sparse);
        ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_SPARSE_FILE),
           "attributes 0x%lx, the sparse attribute is missing\n", Attributes);
        CheckStream(Sparse, RECORD_COUNT, 0);
    }
    DeleteFileW(Plain);
    DeleteFileW(Sparse);
}

/*
 * One sparse stream and one ordinary stream on the same file. The file has
 * the sparse attribute because of one of them; both streams must append,
 * allocate and read back as before.
 */
static
VOID
TestMixedStreams(_In_ BOOL SparseUnnamed)
{
    WCHAR Base[MAX_PATH], Named[MAX_PATH];
    HANDLE Unnamed, Stream, File;
    USHORT Flags;
    ULONG i;

    StringCchCopyW(Base, ARRAYSIZE(Base), TestPath(SparseUnnamed ? L"mixed1.bin" : L"mixed2.bin"));
    StringCchPrintfW(Named, ARRAYSIZE(Named), L"%s:extra", Base);

    Unnamed = CreateNew(Base);
    if (Unnamed == INVALID_HANDLE_VALUE)
        return;
    Stream = CreateNew(Named);
    if (Stream == INVALID_HANDLE_VALUE)
    {
        CloseHandle(Unnamed);
        DeleteFileW(Base);
        return;
    }
    if (!SetSparse(SparseUnnamed ? Unnamed : Stream, SparseUnnamed ? Base : Named))
        goto Done;
    for (i = 0; i < MIXED_RECORDS; i++)
    {
        if (!AppendRecord(Unnamed, i, 1, Base) || !AppendRecord(Stream, i, 2, Named))
            goto Done;
    }
    ok(FlushFileBuffers(Unnamed), "flushing %ls failed: %lu\n", Base, GetLastError());
    ok(FlushFileBuffers(Stream), "flushing %ls failed: %lu\n", Named, GetLastError());
    CloseHandle(Unnamed);
    CloseHandle(Stream);
    Unnamed = Stream = INVALID_HANDLE_VALUE;

    CheckStream(Base, MIXED_RECORDS, 1);
    CheckStream(Named, MIXED_RECORDS, 2);

    File = CreateFileW(Base, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "opening %ls failed: %lu\n", Base, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        /* Windows flags only the stream set sparse. ntfs_new tracks sparse files, not streams: trace only */
        if (GetDataAttributeFlags(File, L"", &Flags))
            trace("unnamed $DATA flags 0x%x, set sparse: %s\n", Flags, SparseUnnamed ? "yes" : "no");
        if (GetDataAttributeFlags(File, L"extra", &Flags))
            trace("named $DATA flags 0x%x, set sparse: %s\n", Flags, SparseUnnamed ? "no" : "yes");
        CloseHandle(File);
    }

Done:
    if (Unnamed != INVALID_HANDLE_VALUE)
        CloseHandle(Unnamed);
    if (Stream != INVALID_HANDLE_VALUE)
        CloseHandle(Stream);
    DeleteFileW(Base);
}

/*
 * Appends to a sparse file until the volume is full. Where the failure shows
 * (WriteFile or FlushFileBuffers) may differ, but it must be ERROR_DISK_FULL,
 * and everything a successful flush covered must survive a reopen.
 */
static
VOID
TestDiskFull(VOID)
{
    PCWSTR Filler = TestPath(L"filler.bin");
    PCWSTR Target = TestPath(L"full.bin");
    ULARGE_INTEGER FreeBytes;
    LARGE_INTEGER FillerSize, Size, Position;
    ULONGLONG Acked = 0, Flushed = 0, Offset;
    DWORD Done, Error = ERROR_SUCCESS;
    HANDLE File;
    ULONG Index, Byte;
    BOOL FailedInFlush = FALSE;

    if (!GetDiskFreeSpaceExW(VolumeRoot, &FreeBytes, NULL, NULL))
    {
        ok(0, "GetDiskFreeSpaceExW failed: %lu\n", GetLastError());
        return;
    }
    FillerSize.QuadPart = (LONGLONG)FreeBytes.QuadPart - FULL_SPARE;
    if (FillerSize.QuadPart <= 0)
    {
        skip("only %I64u bytes free on %ls\n", FreeBytes.QuadPart, VolumeRoot);
        return;
    }
    File = CreateNew(Filler);
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(SetFilePointerEx(File, FillerSize, NULL, FILE_BEGIN) && SetEndOfFile(File),
       "a filler of %I64d bytes failed: %lu\n", FillerSize.QuadPart, GetLastError());
    CloseHandle(File);

    File = CreateNew(Target);
    if (File == INVALID_HANDLE_VALUE)
        goto Cleanup;
    if (!SetSparse(File, Target))
    {
        CloseHandle(File);
        goto Cleanup;
    }

    /* Twice the free space: the volume must fill up on the way */
    for (Index = 0; Index < (2 * FULL_SPARE) / FULL_CHUNK; Index++)
    {
        for (Byte = 0; Byte < FULL_CHUNK; Byte++)
            Chunk[Byte] = PatternByte(Acked + Byte);
        Done = 0;
        if (!WriteFile(File, Chunk, FULL_CHUNK, &Done, NULL) || Done != FULL_CHUNK)
        {
            Error = GetLastError();
            break;
        }
        Acked += FULL_CHUNK;
        if ((Index + 1) % FULL_FLUSH_CHUNKS == 0)
        {
            if (!FlushFileBuffers(File))
            {
                Error = GetLastError();
                FailedInFlush = TRUE;
                break;
            }
            Flushed = Acked;
        }
    }
    trace("%I64u bytes acknowledged, %I64u flushed, then error %lu in %s\n", Acked, Flushed, Error,
          FailedInFlush ? "FlushFileBuffers" : "WriteFile");
    ok(Error == ERROR_DISK_FULL, "the first failure is %lu, expected ERROR_DISK_FULL\n", Error);
    ok(Flushed > 0, "nothing was flushed before the volume was full\n");
    CloseHandle(File);

    File = CreateFileW(Target, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "reopening %ls failed: %lu\n", Target, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Cleanup;
    if (GetFileSizeEx(File, &Size))
    {
        ok((ULONGLONG)Size.QuadPart >= Flushed, "size %I64d after reopen, %I64u bytes were flushed\n",
           Size.QuadPart, Flushed);
        trace("size %I64d after reopen\n", Size.QuadPart);
    }
    else
    {
        ok(0, "GetFileSizeEx failed: %lu\n", GetLastError());
    }
    Position.QuadPart = 0;
    for (Offset = 0; Offset < Flushed; Offset += FULL_CHUNK)
    {
        Done = 0;
        if (!SetFilePointerEx(File, Position, NULL, FILE_BEGIN) ||
            !ReadFile(File, Chunk, FULL_CHUNK, &Done, NULL) || Done != FULL_CHUNK)
        {
            ok(0, "reading flushed data at %I64u failed: %lu\n", Offset, GetLastError());
            break;
        }
        for (Byte = 0; Byte < FULL_CHUNK; Byte++)
        {
            if (Chunk[Byte] != PatternByte(Offset + Byte))
                break;
        }
        if (Byte != FULL_CHUNK)
        {
            ok(0, "flushed byte %I64u differs\n", Offset + Byte);
            break;
        }
        Position.QuadPart += FULL_CHUNK;
    }

    /* What came of the bytes acknowledged after the last successful flush: trace only */
    if (Acked > Flushed)
    {
        ULONGLONG Same = 0, Zero = 0;

        Position.QuadPart = (LONGLONG)Flushed;
        for (Offset = Flushed; Offset < Acked; Offset += FULL_CHUNK)
        {
            Done = 0;
            if (!SetFilePointerEx(File, Position, NULL, FILE_BEGIN) ||
                !ReadFile(File, Chunk, FULL_CHUNK, &Done, NULL) || Done == 0)
                break;
            for (Byte = 0; Byte < Done; Byte++)
            {
                if (Chunk[Byte] == PatternByte(Offset + Byte))
                    Same++;
                else if (Chunk[Byte] == 0)
                    Zero++;
            }
            Position.QuadPart += FULL_CHUNK;
        }
        trace("%I64u unflushed bytes: %I64u read back, %I64u zero\n", Acked - Flushed, Same, Zero);
    }
    CloseHandle(File);

Cleanup:
    DeleteFileW(Target);
    DeleteFileW(Filler);
}

START_TEST(SparseAppend)
{
    if (!FindTestVolume())
    {
        skip("No NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
        return;
    }
    if (!CreateTestDir())
    {
        skip("Cannot create a test directory on %ls: %lu\n", VolumeRoot, GetLastError());
        return;
    }

    TestAppend();
    TestMixedStreams(TRUE);
    TestMixedStreams(FALSE);
    TestDiskFull();

    RemoveDirectoryW(TestDir);
}
