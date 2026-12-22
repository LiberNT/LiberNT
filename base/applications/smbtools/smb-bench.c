/*
 * PROJECT:     LiberNT SMB tools
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measure the redirector's transfer speed on a UNC file
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Reads a file through the redirector with ReadFile in chunks (1 MiB unless --chunk says
 * otherwise), hashes what it read (SHA-256, so the host's sha256sum of the same file proves the
 * bytes) and prints the rate by GetTickCount; then writes the file back as <file>.bench in the
 * same chunks and prints that rate too. With several passes the first one reads only, so its clock
 * is the read's alone. Every line also goes to the debug channel: the serial log of an emulated
 * machine stamps it with the host's clock, the one wall clock there. The development proof of
 * plan B4 (milestone M1g), a tool of the image like smbc-echo:
 *   smb-bench \\server\share\file [--chunk bytes] [--pass n] [--no-write]
 *   smb-bench read \\server\share\file [--chunk bytes] [--pass n]
 *   smb-bench write \\server\share\file <bytes> [--chunk bytes]
 *   smb-bench mark <text>          (a line on the console and the debug channel, nothing else)
 */
#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <strsafe.h>

#define BENCH_DEFAULT_CHUNK   (1024 * 1024)
#define BENCH_MAX_CHUNK       (16 * 1024 * 1024)
#define BENCH_SHA256_SIZE     32

/* a line on the console and on the debug channel */
static void
BenchMark(const CHAR *Format, ...)
{
    CHAR Text[512];
    va_list Arguments;

    va_start(Arguments, Format);
    StringCbVPrintfA(Text, sizeof(Text), Format, Arguments);
    va_end(Arguments);
    printf("%s\n", Text);
    OutputDebugStringA(Text);
    OutputDebugStringA("\n");
}

typedef struct _BENCH_HASH {
    BCRYPT_ALG_HANDLE Algorithm;
    BCRYPT_HASH_HANDLE Hash;
    PUCHAR Object;
    BOOLEAN Ready;
} BENCH_HASH;

static BOOL
BenchHashStart(BENCH_HASH *Hash)
{
    DWORD ObjectLength = 0, Returned = 0;

    Hash->Algorithm = NULL;
    Hash->Hash = NULL;
    Hash->Object = NULL;
    Hash->Ready = FALSE;
    if (BCryptOpenAlgorithmProvider(&Hash->Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) != 0)
        return FALSE;
    if (BCryptGetProperty(Hash->Algorithm, BCRYPT_OBJECT_LENGTH, (PUCHAR)&ObjectLength,
                          sizeof(ObjectLength), &Returned, 0) != 0)
        return FALSE;
    Hash->Object = (PUCHAR)HeapAlloc(GetProcessHeap(), 0, ObjectLength);
    if (Hash->Object == NULL)
        return FALSE;
    if (BCryptCreateHash(Hash->Algorithm, &Hash->Hash, Hash->Object, ObjectLength, NULL, 0, 0) != 0)
        return FALSE;
    Hash->Ready = TRUE;
    return TRUE;
}

static BOOL
BenchHashUpdate(BENCH_HASH *Hash, const PUCHAR Data, ULONG Length)
{
    return Hash->Ready && BCryptHashData(Hash->Hash, (PUCHAR)Data, Length, 0) == 0;
}

static void
BenchHashFinish(BENCH_HASH *Hash, CHAR *Hex)     /* 64 hexadecimal digits and a terminator */
{
    UCHAR Digest[BENCH_SHA256_SIZE];
    CHAR Digits[] = "0123456789abcdef";
    DWORD i;

    ZeroMemory(Digest, sizeof(Digest));
    if (Hash->Ready)
    {
        BCryptFinishHash(Hash->Hash, Digest, sizeof(Digest), 0);
        BCryptDestroyHash(Hash->Hash);
    }
    if (Hash->Object != NULL)
        HeapFree(GetProcessHeap(), 0, Hash->Object);
    if (Hash->Algorithm != NULL)
        BCryptCloseAlgorithmProvider(Hash->Algorithm, 0);
    Hash->Ready = FALSE;
    for (i = 0; i < BENCH_SHA256_SIZE; i++)
    {
        Hex[2 * i] = Digits[Digest[i] >> 4];
        Hex[2 * i + 1] = Digits[Digest[i] & 15];
    }
    Hex[2 * BENCH_SHA256_SIZE] = 0;
}

/* hundredths of MB/s, from bytes and milliseconds */
static ULONGLONG
BenchRate100(ULONGLONG Bytes, DWORD Milliseconds)
{
    if (Milliseconds == 0)
        Milliseconds = 1;
    return Bytes * 100 / BENCH_DEFAULT_CHUNK * 1000 / Milliseconds;
}

static void
BenchPrintRate(const CHAR *What, ULONGLONG Bytes, DWORD Milliseconds, const CHAR *Hex)
{
    ULONGLONG Rate = BenchRate100(Bytes, Milliseconds);

    BenchMark("smb-bench: %s %I64u bytes in %lu ms: %lu.%02lu MB/s%s%s", What, Bytes, Milliseconds,
              (ULONG)(Rate / 100), (ULONG)(Rate % 100), Hex != NULL ? " sha256 " : "", Hex != NULL ? Hex : "");
}

static void
BenchPrintError(const CHAR *What, const CHAR *Path, DWORD Error)
{
    BenchMark("smb-bench: %s %s failed, error %lu", What, Path, Error);
}

/* Hash is NULL for a pass that only reads */
static BOOL
BenchReadFile(const CHAR *Path, ULONG Chunk, PUCHAR Buffer, BENCH_HASH *Hash, ULONGLONG *Bytes)
{
    HANDLE File;
    DWORD Got = 0, Error = 0;
    BOOL Ok;

    File = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        BenchPrintError("open", Path, GetLastError());
        return FALSE;
    }
    for (;;)
    {
        Ok = ReadFile(File, Buffer, Chunk, &Got, NULL);
        if (!Ok)
        {
            Error = GetLastError();
            break;
        }
        if (Got == 0)
            break; /* the end of the file */
        if (Hash != NULL && !BenchHashUpdate(Hash, Buffer, Got))
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        *Bytes += Got;
    }
    CloseHandle(File);
    if (Error != 0)
    {
        BenchPrintError("read", Path, Error);
        return FALSE;
    }
    return TRUE;
}

/* the file written back: <file>.bench */
static void
BenchCopyName(const CHAR *Path, CHAR *Copy, size_t Capacity)
{
    StringCbPrintfA(Copy, Capacity, "%s.bench", Path);
}

/* reads Path and writes the same bytes to <Path>.bench, chunk by chunk */
static BOOL
BenchCopyFile(const CHAR *Path, ULONG Chunk, PUCHAR Buffer, ULONGLONG *Bytes, DWORD *Milliseconds)
{
    CHAR Copy[MAX_PATH];
    HANDLE Source, Target;
    DWORD Got = 0, Put = 0, Tick = GetTickCount(), Error = 0;
    BOOL Ok;

    BenchCopyName(Path, Copy, sizeof(Copy));
    Source = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (Source == INVALID_HANDLE_VALUE)
    {
        BenchPrintError("open", Path, GetLastError());
        return FALSE;
    }
    Target = CreateFileA(Copy, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, NULL);
    if (Target == INVALID_HANDLE_VALUE)
    {
        BenchPrintError("create", Copy, GetLastError());
        CloseHandle(Source);
        return FALSE;
    }
    for (;;)
    {
        Ok = ReadFile(Source, Buffer, Chunk, &Got, NULL);
        if (!Ok)
        {
            Error = GetLastError();
            break;
        }
        if (Got == 0)
            break;
        Ok = WriteFile(Target, Buffer, Got, &Put, NULL);
        if (!Ok || Put != Got)
        {
            Error = Ok ? ERROR_WRITE_FAULT : GetLastError();
            break;
        }
        *Bytes += Got;
    }
    CloseHandle(Target);
    CloseHandle(Source);
    *Milliseconds = GetTickCount() - Tick;
    if (Error != 0)
    {
        BenchPrintError("write", Copy, Error);
        return FALSE;
    }
    return TRUE;
}

static UCHAR
BenchPattern(ULONGLONG Offset)
{
    return (UCHAR)((Offset * 131 + (Offset >> 13) * 7 + 0x5A) & 0xFF);
}

/* writes Bytes of the pattern to Path in chunks; Hex is the SHA-256 of what was written */
static BOOL
BenchWriteFile(const CHAR *Path, ULONGLONG Bytes, ULONG Chunk, PUCHAR Buffer, DWORD *Milliseconds,
               CHAR *Hex)
{
    HANDLE File;
    BENCH_HASH Hash;
    DWORD Put = 0, Tick = GetTickCount(), Error = 0, i;
    ULONGLONG Offset = 0;
    BOOL Ok;

    File = CreateFileA(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        BenchPrintError("create", Path, GetLastError());
        return FALSE;
    }
    if (!BenchHashStart(&Hash))
    {
        CloseHandle(File);
        BenchPrintError("hash", Path, ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    while (Offset < Bytes)
    {
        DWORD Length = Bytes - Offset > Chunk ? Chunk : (DWORD)(Bytes - Offset);

        for (i = 0; i < Length; i++)
            Buffer[i] = BenchPattern(Offset + i);
        BenchHashUpdate(&Hash, Buffer, Length);
        Ok = WriteFile(File, Buffer, Length, &Put, NULL);
        if (!Ok || Put != Length)
        {
            Error = Ok ? ERROR_WRITE_FAULT : GetLastError();
            break;
        }
        Offset += Length;
    }
    BenchHashFinish(&Hash, Hex);
    CloseHandle(File);
    *Milliseconds = GetTickCount() - Tick;
    if (Error != 0)
    {
        BenchPrintError("write", Path, Error);
        return FALSE;
    }
    return TRUE;
}

static void
BenchUsage(void)
{
    printf("usage: smb-bench \\\\server\\share\\file [--chunk bytes] [--pass n] [--no-write]\n"
           "       smb-bench read \\\\server\\share\\file [--chunk bytes] [--pass n]\n"
           "       smb-bench write \\\\server\\share\\file <bytes> [--chunk bytes]\n"
           "       smb-bench mark <text>\n"
           "reads the file in chunks (1 MiB), prints the rate and the SHA-256 of what it read,\n"
           "then writes it back as <file>.bench; write makes a file of the pattern; mark prints\n"
           "a line. With several passes the first reads only, without the hash.\n");
}

int
main(int argc, char **argv)
{
    CHAR Hex[2 * BENCH_SHA256_SIZE + 1];
    PUCHAR Buffer;
    ULONGLONG Bytes = 0, WriteBytes = 0;
    DWORD Milliseconds, Chunk = BENCH_DEFAULT_CHUNK, Pass, Passes = 1;
    BOOL Write = TRUE, Ok = TRUE;
    int Argument, Base, Options;

    if (argc < 2)
    {
        BenchUsage();
        return 2;
    }
    if (strcmp(argv[1], "mark") == 0)
    {
        BenchMark("smb-bench: mark %s", argc > 2 ? argv[2] : "");
        return 0;
    }
    if (strcmp(argv[1], "read") == 0)
    {
        Write = FALSE;
        Base = 2;
    }
    else if (strcmp(argv[1], "write") == 0)
        Base = 2;
    else
        Base = 1;
    /* the file, then for write the byte count, then the options */
    Options = Base + (strcmp(argv[1], "write") == 0 ? 2 : 1);
    if (argc < Options || argv[Base][0] == '-' || (Options == Base + 2 && argv[Base + 1][0] == '-'))
    {
        BenchUsage();
        return 2;
    }
    for (Argument = Options; Argument < argc; Argument++)
    {
        if (strcmp(argv[Argument], "--chunk") == 0 && Argument + 1 < argc)
        {
            Chunk = (DWORD)atoi(argv[++Argument]);
            if (Chunk == 0 || Chunk > BENCH_MAX_CHUNK)
            {
                printf("smb-bench: a chunk is 1 to %d bytes\n", BENCH_MAX_CHUNK);
                return 2;
            }
        }
        else if (strcmp(argv[Argument], "--pass") == 0 && Argument + 1 < argc)
            Passes = (DWORD)atoi(argv[++Argument]);
        else if (strcmp(argv[Argument], "--no-write") == 0)
            Write = FALSE;
        else
        {
            BenchUsage();
            return 2;
        }
    }
    if (Passes == 0)
        Passes = 1;
    if (strcmp(argv[1], "write") == 0)
    {
        WriteBytes = _strtoui64(argv[Base + 1], NULL, 10);
        Buffer = (PUCHAR)VirtualAlloc(NULL, Chunk, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (Buffer == NULL)
        {
            BenchPrintError("allocate", argv[Base], ERROR_NOT_ENOUGH_MEMORY);
            return 1;
        }
        BenchMark("smb-bench: write %I64u bytes begin", WriteBytes);
        Ok = BenchWriteFile(argv[Base], WriteBytes, Chunk, Buffer, &Milliseconds, Hex);
        VirtualFree(Buffer, 0, MEM_RELEASE);
        if (!Ok)
            return 1;
        BenchPrintRate("write", WriteBytes, Milliseconds, Hex);
        return 0;
    }
    Buffer = (PUCHAR)VirtualAlloc(NULL, Chunk, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (Buffer == NULL)
    {
        BenchPrintError("allocate", argv[Base], ERROR_NOT_ENOUGH_MEMORY);
        return 1;
    }
    for (Pass = 1; Pass <= Passes && Ok; Pass++)
    {
        BENCH_HASH Hash;
        DWORD Tick;
        /* the first of several passes reads only: its clock is the read's alone */
        BOOL HashIt = Passes < 2 || Pass > 1;

        Bytes = 0;
        BenchMark("smb-bench: read pass %lu begin%s", Pass, HashIt ? "" : " (no hash)");
        if (HashIt && !BenchHashStart(&Hash))
        {
            BenchPrintError("hash", argv[Base], ERROR_NOT_ENOUGH_MEMORY);
            Ok = FALSE;
            break;
        }
        Tick = GetTickCount();
        Ok = BenchReadFile(argv[Base], Chunk, Buffer, HashIt ? &Hash : NULL, &Bytes);
        Tick = GetTickCount() - Tick;
        if (HashIt)
            BenchHashFinish(&Hash, Hex);
        if (Ok)
        {
            CHAR What[32];

            StringCbPrintfA(What, sizeof(What), "read pass %lu:", Pass);
            BenchPrintRate(What, Bytes, Tick, HashIt ? Hex : NULL);
        }
    }
    if (Ok && Write)
    {
        WriteBytes = 0;
        BenchMark("smb-bench: copy begin");
        Ok = BenchCopyFile(argv[Base], Chunk, Buffer, &WriteBytes, &Milliseconds);
        if (Ok)
        {
            ULONGLONG Rate = BenchRate100(WriteBytes * 2, Milliseconds);

            BenchMark("smb-bench: copy %I64u bytes read and written in %lu ms: %lu.%02lu MB/s",
                      WriteBytes, Milliseconds, (ULONG)(Rate / 100), (ULONG)(Rate % 100));
        }
    }
    VirtualFree(Buffer, 0, MEM_RELEASE);
    return Ok ? 0 : 1;
}
