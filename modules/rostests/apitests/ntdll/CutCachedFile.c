/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file keeps what was stored through a view, and nothing that a cut took or its clusters held before shows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <winbase.h>
#include <strsafe.h>

#define FILE_BYTES  0x4000
#define LARGE_BYTES 0x90000
#define SHARE_ALL   (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

static PUCHAR Buffer;

static BOOL
SetEnd(_In_ HANDLE File, _In_ DWORD Size)
{
    return SetFilePointer(File, Size, NULL, FILE_BEGIN) == Size && SetEndOfFile(File);
}

static VOID
CheckContent(_In_ HANDLE File, _In_ DWORD Size, _In_ DWORD Kept, _In_ BOOL ByWrite, _In_ PCSTR How, _In_ PCSTR What)
{
    DWORD Read = 0, Wrong = 0, First = 0, i;

    memset(Buffer, 0xCC, LARGE_BYTES);
    ok(SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 && ReadFile(File, Buffer, LARGE_BYTES, &Read, NULL) && Read == Size,
       "%s, %s, %lu bytes left: %lu bytes read, error %lu\n", What, How, Kept, Read, GetLastError());
    for (i = 0; i < Read; i++)
    {
        UCHAR Expected = i < Kept ? 'D' : ByWrite && i == Size - 1 ? 'W' : 0;

        if (Buffer[i] != Expected && Wrong++ == 0)
            First = i;
    }
    ok(Wrong == 0, "%s, %s, %lu bytes left: %lu bytes are wrong, the first is %lu with %#x\n", What, How, Kept, Wrong, First, Buffer[First]);
}

static VOID
CheckUncached(_In_ PCWSTR Path, _In_ DWORD Size, _In_ DWORD Kept, _In_ BOOL ByWrite, _In_ PCSTR What)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, SHARE_ALL, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);

    ok(File != INVALID_HANDLE_VALUE, "%s: not opened again, error %lu\n", What, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    CheckContent(File, Size, Kept, ByWrite, "not cached", What);
    CloseHandle(File);
}

/* Nothing goes through the handle, so the file is in memory without being cached */
static BOOL
FillByView(_In_ HANDLE File, _In_ DWORD Size)
{
    HANDLE Section = SetEnd(File, Size) ? CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL) : NULL;
    PVOID View = Section != NULL ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;

    if (View != NULL)
        memset(View, 'D', Size);
    return View != NULL && UnmapViewOfFile(View) && CloseHandle(Section);
}

static VOID
TestCut(_In_ PCWSTR Path, _In_ DWORD Size, _In_ DWORD Kept, _In_ BOOL ByView, _In_ BOOL Flushed, _In_ BOOL ByWrite)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, CREATE_ALWAYS, 0, NULL);
    CHAR What[64];
    DWORD Done = 0;

    ok(File != INVALID_HANDLE_VALUE, "%S not created, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    StringCchPrintfA(What, _countof(What), "%s%s, grown by %s", ByView ? "filled by a view" : "written",
                     Flushed ? ", flushed" : "", ByWrite ? "a write" : "its size");
    memset(Buffer, 'D', Size);
    ok(ByView ? FillByView(File, Size) : WriteFile(File, Buffer, Size, &Done, NULL) && Done == Size,
       "%s: not filled, error %lu\n", What, GetLastError());
    if (Flushed)
        ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());

    ok(SetEnd(File, Kept), "%s: not cut to %lu bytes, error %lu\n", What, Kept, GetLastError());
    ok(GetFileSize(File, NULL) == Kept, "%s: %lu bytes and not %lu\n", What, GetFileSize(File, NULL), Kept);
    if (ByWrite)
    {
        ok(SetFilePointer(File, Size - 1, NULL, FILE_BEGIN) == Size - 1 && WriteFile(File, "W", 1, &Done, NULL) && Done == 1,
           "%s: not written behind the end, error %lu\n", What, GetLastError());
    }
    else
    {
        ok(SetEnd(File, Size), "%s: not grown, error %lu\n", What, GetLastError());
    }
    CheckContent(File, Size, Kept, ByWrite, "cached", What);

    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    CheckUncached(Path, Size, Kept, ByWrite, What);
    CloseHandle(File);
}

static VOID
TestOverwrite(_In_ PCWSTR Path, _In_ BOOL ByView, _In_ BOOL Flushed, _In_ DWORD Disposition)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, CREATE_ALWAYS, 0, NULL);
    CHAR What[64];
    DWORD Done = 0;

    ok(File != INVALID_HANDLE_VALUE, "%S not created, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    StringCchPrintfA(What, _countof(What), "%s%s, opened again with %lu", ByView ? "filled by a view" : "written",
                     Flushed ? ", flushed" : "", Disposition);
    memset(Buffer, 'D', FILE_BYTES);
    ok(ByView ? FillByView(File, FILE_BYTES) : WriteFile(File, Buffer, FILE_BYTES, &Done, NULL) && Done == FILE_BYTES,
       "%s: not filled, error %lu\n", What, GetLastError());
    if (Flushed)
        ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    CloseHandle(File);

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, Disposition, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: not opened, error %lu\n", What, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(GetFileSize(File, NULL) == 0, "%s: %lu bytes are left\n", What, GetFileSize(File, NULL));
    ok(SetEnd(File, FILE_BYTES), "%s: not grown, error %lu\n", What, GetLastError());
    CheckContent(File, FILE_BYTES, 0, FALSE, "cached", What);
    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    CheckUncached(Path, FILE_BYTES, 0, FALSE, What);
    CloseHandle(File);
}

typedef struct _VIEW_WRITE
{
    DWORD Cached;
    DWORD Size;
    DWORD From;
    DWORD To;
    DWORD At;
} VIEW_WRITE;

static VOID
CheckViewWrite(_In_ const VIEW_WRITE *Case, _In_ const UCHAR *Data, _In_ DWORD Size, _In_ BOOL Open, _In_ PCSTR How)
{
    DWORD Wrong = 0, First = 0, i;

    for (i = 0; i < Size; i++)
    {
        UCHAR Expected = i == Case->At ? 'W' : i >= Case->From && i < Case->To ? 'D' : i < Case->Cached ? 'F' : 0;

        if (Data[i] != Expected && Wrong++ == 0)
            First = i;
    }
    ok(Wrong == 0, "%lu bytes written, %lx to %lx filled by a view%s, a write at %lx, %s: %lu bytes are wrong, the first is %lx with %#x\n",
       Case->Cached, Case->From, Case->To, Open ? " that is open" : "", Case->At, How, Wrong, First, Data[First]);
}

static VOID
ReadViewWrite(_In_ const VIEW_WRITE *Case, _In_ HANDLE File, _In_ BOOL Open, _In_ PCSTR How)
{
    DWORD Size = max(Case->Size, Case->At + 1), Done = 0;

    memset(Buffer, 0xCC, LARGE_BYTES);
    ok(SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 && ReadFile(File, Buffer, LARGE_BYTES, &Done, NULL) && Done == Size,
       "%s: %lu bytes read and not %lu, error %lu\n", How, Done, Size, GetLastError());
    CheckViewWrite(Case, Buffer, Done, Open, How);
}

static VOID
TestViewWrite(_In_ PCWSTR Path, _In_ const VIEW_WRITE *Case, _In_ BOOL Open)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, CREATE_ALWAYS, 0, NULL), Section, Again;
    PUCHAR View;
    DWORD Done = 0;

    ok(File != INVALID_HANDLE_VALUE, "%S not created, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    memset(Buffer, 'F', Case->Cached);
    ok(Case->Cached == 0 || (WriteFile(File, Buffer, Case->Cached, &Done, NULL) && Done == Case->Cached),
       "not written, error %lu\n", GetLastError());
    ok(SetEnd(File, Case->Size), "no size of %lu bytes, error %lu\n", Case->Size, GetLastError());
    Section = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
    View = Section != NULL ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ok(View != NULL, "no view, error %lu\n", GetLastError());
    if (View != NULL)
    {
        memset(View + Case->From, 'D', Case->To - Case->From);
        if (!Open)
        {
            UnmapViewOfFile(View);
            View = NULL;
        }
        ok(SetFilePointer(File, Case->At, NULL, FILE_BEGIN) == Case->At && WriteFile(File, "W", 1, &Done, NULL) && Done == 1,
           "not written at %lx, error %lu\n", Case->At, GetLastError());
        if (View != NULL)
            CheckViewWrite(Case, View, Case->Size, Open, "in the view");
        ReadViewWrite(Case, File, Open, "cached");
        if (View != NULL)
            UnmapViewOfFile(View);
        ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
        Again = CreateFileW(Path, GENERIC_READ, SHARE_ALL, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
        ok(Again != INVALID_HANDLE_VALUE, "not opened again, error %lu\n", GetLastError());
        if (Again != INVALID_HANDLE_VALUE)
        {
            ReadViewWrite(Case, Again, Open, "not cached");
            CloseHandle(Again);
        }
    }
    if (Section != NULL)
        CloseHandle(Section);
    CloseHandle(File);
}

static VOID
TestPartialSector(_In_ PCWSTR Path, _In_ DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Done = 0;

    ok(File != INVALID_HANDLE_VALUE, "%S not created, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    memset(Buffer, 'X', FILE_BYTES);
    ok(WriteFile(File, Buffer, FILE_BYTES, &Done, NULL) && Done == FILE_BYTES, "not written, error %lu\n", GetLastError());
    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    ok(SetEnd(File, Size), "not cut to %lu bytes, error %lu\n", Size, GetLastError());

    memset(Buffer, 'D', Size);
    ok(SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 && WriteFile(File, Buffer, Size, &Done, NULL) && Done == Size,
       "%lu bytes not written, error %lu\n", Size, GetLastError());
    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    CheckUncached(Path, Size, Size, FALSE, "partly used last sector");
    CloseHandle(File);
}

static VOID
TestFolder(_In_ PCWSTR Folder, _In_ PCWSTR FileSystem)
{
    static const DWORD Sizes[] = { 0, 100, 0x1000, 0x1064, 0x3001 };
    static const DWORD LargeSizes[] = { 0x9C05, 0x2DDD7, 0x44CE5 };
    static const DWORD Partial[] = { 100, 3000, 0xFFF, 0x1BB8 };
    static const VIEW_WRITE ViewWrites[] =
    {
        { 0, FILE_BYTES, 0, FILE_BYTES, 0x8000 },
        { 0, FILE_BYTES, 0, FILE_BYTES, 0x2345 },
        { 0, FILE_BYTES, 0, FILE_BYTES, FILE_BYTES - 1 },
        { 100, FILE_BYTES, 100, FILE_BYTES, 0x8000 },
        { 100, FILE_BYTES, 500, 600, 0x3000 },
        { 100, FILE_BYTES, 500, 600, 700 },
        { 0, FILE_BYTES, 0x3000, 0x3800, 0x3900 },
        { 0, 100, 0, 100, 300 },
        { 0, 100, 0, 100, 0x1800 },
        { 0, 0x80000, 0x55000, 0x56000, 0x80000 },
        { 0, 0x80000, 0, 0x80000, 0x88000 },
    };
    WCHAR Path[MAX_PATH];
    ULONG i;

    trace("%S has %S\n", Folder, FileSystem);
    StringCchPrintfW(Path, _countof(Path), L"%scut_cached_%lu.tmp", Folder, GetCurrentProcessId());
    for (i = 0; i < _countof(Sizes) * 8; i++)
        TestCut(Path, FILE_BYTES, Sizes[i / 8], (i & 4) != 0, (i & 1) != 0, (i & 2) != 0);
    for (i = 0; i < _countof(LargeSizes) * 4; i++)
        TestCut(Path, LARGE_BYTES, LargeSizes[i / 4], (i & 2) != 0, (i & 1) != 0, FALSE);
    for (i = 0; i < 8; i++)
        TestOverwrite(Path, (i & 1) != 0, (i & 2) != 0, (i & 4) != 0 ? TRUNCATE_EXISTING : CREATE_ALWAYS);
    for (i = 0; i < _countof(ViewWrites) * 2; i++)
        TestViewWrite(Path, &ViewWrites[i / 2], (i & 1) != 0);
    for (i = 0; i < _countof(Partial); i++)
        TestPartialSector(Path, Partial[i]);
    ok(DeleteFileW(Path), "%S not deleted, error %lu\n", Path, GetLastError());
}

START_TEST(CutCachedFile)
{
    WCHAR Temp[MAX_PATH], Root[] = L"A:\\", FileSystem[32];
    DWORD Drives = GetLogicalDrives(), Flags;

    Buffer = VirtualAlloc(NULL, LARGE_BYTES, MEM_COMMIT, PAGE_READWRITE);
    ok(Buffer != NULL, "no memory, error %lu\n", GetLastError());
    if (Buffer == NULL)
        return;

    GetTempPathW(_countof(Temp), Temp);
    TestFolder(Temp, L"the temporary folder");

    for (; Drives != 0; Drives >>= 1, Root[0]++)
    {
        if (!(Drives & 1) || GetDriveTypeW(Root) == DRIVE_REMOTE ||
            !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, FileSystem, _countof(FileSystem)))
        {
            continue;
        }
        if (!(Flags & FILE_READ_ONLY_VOLUME) && wcscmp(FileSystem, L"NTFS") != 0 && wcscmp(FileSystem, L"CDFS") != 0 &&
            wcscmp(FileSystem, L"UDF") != 0)
        {
            TestFolder(Root, FileSystem);
        }
    }
    VirtualFree(Buffer, 0, MEM_RELEASE);
}
