/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test sparse data-run growth beyond the base file record
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <winioctl.h>
#include <strsafe.h>

#define PIECE_SIZE (256 * 1024)
#define PIECE_COUNT 320

static UCHAR Piece[PIECE_SIZE];

static UCHAR
SparsePatternByte(ULONG PieceIndex, ULONG ByteIndex)
{
    return (UCHAR)(ByteIndex * 131u + (ByteIndex >> 8) + PieceIndex * 17u + 3u);
}

static BOOL
SparseTestTempDir(PWCHAR TempPath, DWORD Count)
{
    WCHAR VolumePath[MAX_PATH];
    WCHAR FileSystem[MAX_PATH];
    DWORD Length;

    Length = GetTempPathW(Count, TempPath);
    if (Length == 0 || Length >= Count)
    {
        skip("GetTempPathW failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (!GetVolumePathNameW(TempPath, VolumePath, ARRAYSIZE(VolumePath)) ||
        !GetVolumeInformationW(VolumePath, NULL, 0, NULL, NULL, NULL,
                               FileSystem, ARRAYSIZE(FileSystem)))
    {
        skip("Cannot query the temporary volume: %lu\n", GetLastError());
        return FALSE;
    }
    if (wcscmp(FileSystem, L"NTFS") != 0)
    {
        skip("Temporary volume %ls is %ls, not NTFS\n", VolumePath, FileSystem);
        return FALSE;
    }
    return TRUE;
}

START_TEST(SparseWriteGrowth)
{
    WCHAR TempPath[MAX_PATH];
    WCHAR Path[MAX_PATH];
    HANDLE File;
    ULONGLONG Offset;
    ULONGLONG ExpectedSize;
    LARGE_INTEGER FinalSize;
    DWORD Returned;
    DWORD Written;
    ULONG PieceIndex;
    ULONG ByteIndex;
    BOOL WriteFailed;
    ULONG Attempt;
    BOOL SizeResult;
    BOOL Result;

    if (!SparseTestTempDir(TempPath, ARRAYSIZE(TempPath)))
        return;

    /* CREATE_NEW must fail rather than turn a name collision into foreign data loss. */
    File = INVALID_HANDLE_VALUE;
    for (Attempt = 0; Attempt < 8 && File == INVALID_HANDLE_VALUE; Attempt++)
    {
        if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path),
                                    L"%ssparse-write-growth-%lu-%lu-%lu.bin",
                                    TempPath, GetCurrentProcessId(), GetTickCount(), Attempt)))
            return;
        File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE)
        {
            DWORD CreateError = GetLastError();

            if (CreateError != ERROR_FILE_EXISTS)
            {
                ok(FALSE, "CreateFileW failed: %lu\n", CreateError);
                return;
            }
        }
    }
    ok(File != INVALID_HANDLE_VALUE, "Cannot create a unique test file\n");
    if (File == INVALID_HANDLE_VALUE)
        return;

    Result = DeviceIoControl(File, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Returned, NULL);
    ok(Result, "FSCTL_SET_SPARSE failed: %lu\n", GetLastError());
    if (!Result)
    {
        CloseHandle(File);
        DeleteFileW(Path);
        return;
    }

    WriteFailed = FALSE;
    for (PieceIndex = 0; PieceIndex < PIECE_COUNT; PieceIndex += 2)
    {
        OVERLAPPED Overlapped;

        Offset = (ULONGLONG)PieceIndex * PIECE_SIZE;
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.Offset = (DWORD)Offset;
        Overlapped.OffsetHigh = (DWORD)(Offset >> 32);
        for (ByteIndex = 0; ByteIndex < PIECE_SIZE; ByteIndex++)
            Piece[ByteIndex] = SparsePatternByte(PieceIndex, ByteIndex);
        Written = 0;
        Result = WriteFile(File, Piece, PIECE_SIZE, &Written, &Overlapped);
        ok(Result && Written == PIECE_SIZE,
           "Sparse piece %lu at %I64u failed: error %lu, written %lu\n",
           PieceIndex, Offset, GetLastError(), Written);
        if (!Result || Written != PIECE_SIZE)
        {
            WriteFailed = TRUE;
            break;
        }
    }

    ExpectedSize = (ULONGLONG)(PIECE_COUNT - 1) * PIECE_SIZE;
    ok(FlushFileBuffers(File), "FlushFileBuffers failed: %lu\n", GetLastError());
    SizeResult = GetFileSizeEx(File, &FinalSize);
    if (!WriteFailed)
    {
        ok(SizeResult && (ULONGLONG)FinalSize.QuadPart == ExpectedSize,
           "Final size %I64d, expected %I64u\n",
           SizeResult ? FinalSize.QuadPart : -1,
           ExpectedSize);
    }

    if (!WriteFailed)
    {
        ULONG BadPiece = PIECE_COUNT;
        ULONGLONG BadByte = 0;

        for (PieceIndex = 0; PieceIndex + 1 < PIECE_COUNT; PieceIndex++)
        {
            OVERLAPPED Overlapped;
            BOOLEAN Hole = (PieceIndex & 1) != 0;
            DWORD Read = 0;

            Offset = (ULONGLONG)PieceIndex * PIECE_SIZE;
            ZeroMemory(&Overlapped, sizeof(Overlapped));
            Overlapped.Offset = (DWORD)Offset;
            Overlapped.OffsetHigh = (DWORD)(Offset >> 32);
            Result = ReadFile(File, Piece, PIECE_SIZE, &Read, &Overlapped);
            ok(Result && Read == PIECE_SIZE,
               "Read piece %lu failed: error %lu, read %lu\n",
               PieceIndex, GetLastError(), Read);
            if (!Result || Read != PIECE_SIZE)
            {
                BadPiece = PieceIndex;
                break;
            }
            for (ByteIndex = 0; ByteIndex < PIECE_SIZE; ByteIndex++)
            {
                UCHAR Expected = Hole ? 0 : SparsePatternByte(PieceIndex, ByteIndex);
                if (Piece[ByteIndex] != Expected)
                {
                    BadPiece = PieceIndex;
                    BadByte = ByteIndex;
                    break;
                }
            }
            if (BadPiece != PIECE_COUNT)
                break;
        }
        ok(BadPiece == PIECE_COUNT,
           "Sparse data mismatch in piece %lu at byte %I64u\n",
           BadPiece, BadByte);
    }

    CloseHandle(File);
    ok(DeleteFileW(Path), "DeleteFileW failed: %lu\n", GetLastError());
}
