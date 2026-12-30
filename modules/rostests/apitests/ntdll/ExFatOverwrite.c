/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Overwrite a file on an exFAT volume while another handle extends it with cached writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <winbase.h>
#include <ndk/iofuncs.h>

#define SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define CHUNK 4096
#define CHUNKS 48
#define ROUNDS 200

static WCHAR Path[] = L"A:\\exfat_overwrite.bin";
static HANDLE Writer, Go;
static volatile LONG Truncated;
static BOOLEAN After[CHUNKS], Written[CHUNKS];
static ULONG Round;

static UCHAR
Pattern(ULONG Chunk)
{
    return (UCHAR)(((Round * CHUNKS + Chunk) % 251) + 1);
}

static DWORD WINAPI
WriteChunks(PVOID Unused)
{
    static UCHAR Buffer[CHUNK];
    OVERLAPPED Overlapped;
    DWORD Done;
    ULONG Chunk;

    for (Chunk = 0; Chunk < CHUNKS; Chunk++)
    {
        After[Chunk] = InterlockedCompareExchange(&Truncated, 0, 0) != 0;
        memset(Buffer, Pattern(Chunk), sizeof(Buffer));
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.Offset = Chunk * CHUNK;
        Written[Chunk] = WriteFile(Writer, Buffer, CHUNK, &Done, &Overlapped) && Done == CHUNK;
        if (Chunk == 4)
            SetEvent(Go);
    }
    return 0;
}

static BOOLEAN
SizeOf(HANDLE File, PLONGLONG Size)
{
    LARGE_INTEGER Value;

    if (!GetFileSizeEx(File, &Value))
        return FALSE;
    *Size = Value.QuadPart;
    return TRUE;
}

START_TEST(ExFatOverwrite)
{
    static UCHAR Buffer[CHUNK];
    WCHAR Drive[] = L"A:\\", System[32];
    DWORD Drives = GetLogicalDrives();
    ULONG OpenFailures = 0, WriteFailures = 0, SizeMismatches = 0, DirectoryMismatches = 0, ShortFiles = 0, LostData = 0, Chunk, Offset;
    LONGLONG WriterSize, ReaderSize, Needed, ListedSize = 0, FileSize = 0;
    WIN32_FIND_DATAW Data;
    HANDLE Thread, Overwriter, Reader, Find;
    DWORD Done;

    for (; Drives; Drives >>= 1, Drive[0]++)
    {
        if ((Drives & 1) && GetVolumeInformationW(Drive, NULL, 0, NULL, NULL, NULL, System, _countof(System)) && !wcscmp(System, L"exFAT"))
            break;
    }
    if (!Drives)
    {
        skip("No exFAT volume\n");
        return;
    }
    Path[0] = Drive[0];
    Go = CreateEventW(NULL, FALSE, FALSE, NULL);

    for (Round = 0; Round < ROUNDS; Round++)
    {
        Writer = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, CREATE_ALWAYS, 0, NULL);
        if (Writer == INVALID_HANDLE_VALUE)
        {
            OpenFailures++;
            continue;
        }
        Truncated = 0;
        ZeroMemory(After, sizeof(After));
        ZeroMemory(Written, sizeof(Written));
        Thread = CreateThread(NULL, 0, WriteChunks, NULL, 0, NULL);

        WaitForSingleObject(Go, INFINITE);
        if (Round & 1)
            SwitchToThread();
        Overwriter = CreateFileW(Path, GENERIC_WRITE, SHARE_ALL, NULL, (Round & 2) ? TRUNCATE_EXISTING : CREATE_ALWAYS, 0, NULL);
        if (Overwriter == INVALID_HANDLE_VALUE)
            OpenFailures++;
        else
            CloseHandle(Overwriter);
        InterlockedExchange(&Truncated, 1);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);

        Needed = 0;
        for (Chunk = 0; Chunk < CHUNKS; Chunk++)
        {
            if (!Written[Chunk])
                WriteFailures++;
            else if (After[Chunk])
                Needed = (LONGLONG)(Chunk + 1) * CHUNK;
        }

        Reader = CreateFileW(Path, GENERIC_READ, SHARE_ALL, NULL, OPEN_EXISTING, 0, NULL);
        if (Reader == INVALID_HANDLE_VALUE)
        {
            OpenFailures++;
            CloseHandle(Writer);
            continue;
        }
        if (!SizeOf(Writer, &WriterSize) || !SizeOf(Reader, &ReaderSize) || WriterSize != ReaderSize)
            SizeMismatches++;
        if (ReaderSize < Needed)
            ShortFiles++;

        for (Chunk = 0; Chunk < CHUNKS; Chunk++)
        {
            if (!After[Chunk] || !Written[Chunk])
                continue;
            if (SetFilePointer(Reader, Chunk * CHUNK, NULL, FILE_BEGIN) != Chunk * CHUNK ||
                !ReadFile(Reader, Buffer, CHUNK, &Done, NULL) || Done != CHUNK)
            {
                LostData++;
                continue;
            }
            for (Offset = 0; Offset < CHUNK && Buffer[Offset] == Pattern(Chunk); Offset++)
                ;
            if (Offset != CHUNK)
                LostData++;
        }
        CloseHandle(Reader);
        CloseHandle(Writer);

        Find = FindFirstFileW(Path, &Data);
        if (Find == INVALID_HANDLE_VALUE || Data.nFileSizeHigh != 0 || (LONGLONG)Data.nFileSizeLow != ReaderSize)
        {
            DirectoryMismatches++;
            ListedSize = Find == INVALID_HANDLE_VALUE ? -1 : (LONGLONG)Data.nFileSizeLow;
            FileSize = ReaderSize;
        }
        if (Find != INVALID_HANDLE_VALUE)
            FindClose(Find);
    }

    ok(OpenFailures == 0, "%lu opens failed\n", OpenFailures);
    ok(WriteFailures == 0, "%lu cached writes failed\n", WriteFailures);
    ok(SizeMismatches == 0, "the size differs between the two handles %lu times\n", SizeMismatches);
    ok(DirectoryMismatches == 0, "the directory shows another size after the close %lu times, last %I64d instead of %I64d\n",
       DirectoryMismatches, ListedSize, FileSize);
    ok(ShortFiles == 0, "%lu rounds end before a write made after the overwrite\n", ShortFiles);
    ok(LostData == 0, "%lu writes made after the overwrite are not read back\n", LostData);
    ok(DeleteFileW(Path), "DeleteFileW failed: %lu\n", GetLastError());
    CloseHandle(Go);
}
