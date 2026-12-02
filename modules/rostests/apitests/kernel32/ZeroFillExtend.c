/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that extending writes zero-fill the gap beyond the old end of file
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

/*
 * Exercises the zero-fill MDL path of the file system drivers: write at the
 * end of file, then write far beyond it in unaligned chunks and verify the
 * intervening bytes read back as zero. On unfixed builds the same trigger
 * fires the fastfat deviosup UBSan report on the zero-fill path; the content
 * check pins the externally visible contract.
 */
START_TEST(ZeroFillExtend)
{
    static const struct
    {
        ULONG FirstWrite;
        ULONG GapTo;
        ULONG SecondSize;
    } Cases[] =
    {
        { 1, 4096, 100 },
        { 512, 8192, 512 },
        { 100, 1000, 37 },
        { 4096, 65536, 4096 },
        { 3, 131072 + 3, 61 },
    };
    WCHAR TempPath[MAX_PATH];
    WCHAR Path[MAX_PATH];
    ULONG i;
    DWORD Length;

    Length = GetTempPathW(MAX_PATH, TempPath);
    if (Length == 0 || Length >= MAX_PATH)
    {
        skip("no temporary path\n");
        return;
    }

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); i++)
    {
        HANDLE File;
        LARGE_INTEGER Pos;
        DWORD Written;
        DWORD Got;
        BYTE WriteBuf[8192];
        BYTE ReadBuf[8192];
        ULONG Offset;
        BOOL AllZero = TRUE;
        ULONG ScanEnd;
        DWORD Error;

        swprintf(Path, MAX_PATH, L"%lszfill%lu.bin", TempPath, i);
        DeleteFileW(Path);

        memset(WriteBuf, 0xA5, sizeof(WriteBuf));

        File = CreateFileW(Path,
                           GENERIC_READ | GENERIC_WRITE,
                           0,
                           NULL,
                           CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL,
                           NULL);
        ok(File != INVALID_HANDLE_VALUE, "case %lu: create failed with %lu\n", i, GetLastError());
        if (File == INVALID_HANDLE_VALUE)
            continue;

        ok(WriteFile(File, WriteBuf, Cases[i].FirstWrite, &Written, NULL) && Written == Cases[i].FirstWrite,
           "case %lu: first write failed with %lu\n", i, GetLastError());

        Pos.QuadPart = Cases[i].GapTo;
        ok(SetFilePointerEx(File, Pos, NULL, FILE_BEGIN), "case %lu: seek failed with %lu\n", i, GetLastError());

        ok(WriteFile(File, WriteBuf, Cases[i].SecondSize, &Written, NULL) && Written == Cases[i].SecondSize,
           "case %lu: extending write failed with %lu\n", i, GetLastError());

        /* scan the whole gap [FirstWrite, GapTo) for nonzero bytes */
        Pos.QuadPart = Cases[i].FirstWrite;
        ok(SetFilePointerEx(File, Pos, NULL, FILE_BEGIN), "case %lu: reseek failed with %lu\n", i, GetLastError());

        ScanEnd = Cases[i].GapTo;
        for (Offset = Cases[i].FirstWrite; Offset < ScanEnd;)
        {
            ULONG Chunk = min(sizeof(ReadBuf), ScanEnd - Offset);
            if (!ReadFile(File, ReadBuf, Chunk, &Got, NULL) || Got != Chunk)
            {
                AllZero = FALSE;
                Error = GetLastError();
                ok(0, "case %lu: read at %lu failed with %lu\n", i, Offset, Error);
                break;
            }
            for (Got = 0; Got < Chunk; Got++)
            {
                if (ReadBuf[Got] != 0)
                {
                    AllZero = FALSE;
                    break;
                }
            }
            if (!AllZero)
                break;
            Offset += Chunk;
        }

        ok(AllZero, "case %lu: gap [%lu,%lu) not zero-filled\n", i, Cases[i].FirstWrite, ScanEnd);

        /* the bytes at GapTo must be the written pattern */
        Pos.QuadPart = Cases[i].GapTo;
        ok(SetFilePointerEx(File, Pos, NULL, FILE_BEGIN), "case %lu: verify seek failed\n", i);
        memset(ReadBuf, 0, sizeof(ReadBuf));
        ok(ReadFile(File, ReadBuf, Cases[i].SecondSize, &Got, NULL) && Got == Cases[i].SecondSize,
           "case %lu: tail read failed with %lu\n", i, GetLastError());
        ok(memcmp(ReadBuf, WriteBuf, Cases[i].SecondSize) == 0,
           "case %lu: tail content mismatch\n", i);

        ok(GetFileSize(File, NULL) == Cases[i].GapTo + Cases[i].SecondSize,
           "case %lu: file size mismatch\n", i);

        CloseHandle(File);
        DeleteFileW(Path);
    }
}
