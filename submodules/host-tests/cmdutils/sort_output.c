/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check SORT output batching, stream boundaries and write failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL, HANDLE;
typedef uint32_t DWORD;
typedef uint16_t WCHAR;
typedef const WCHAR *PCWSTR;
typedef unsigned char *PBYTE;
typedef char *LPSTR;
typedef size_t SIZE_T;

enum { FALSE, TRUE };
enum { FILE_TYPE_DISK = 1, FILE_TYPE_PIPE = 3 };
#define _In_
#define _Inout_
#define _In_reads_(count)
#define VOID void
#define GetFileType(file) (file)
#define CompareRecords(a, b) 1
#define Report(id) abort()
#define WideCharToMultiByte(cp, flags, src, length, dst, size, def, used) Encode(src, length, dst)

static struct { BOOL Unicode, Unique; } Options;
static unsigned Calls, ShortWrite;
static size_t Bytes;
static DWORD First;
static BOOL DenyBatch;

static int
Encode(PCWSTR Source, int Length, char *Destination)
{
    int Index;

    if (Destination)
    {
        for (Index = 0; Index < Length; ++Index)
            Destination[Index] = (char)Source[Index];
    }
    return Length;
}

static BOOL
WriteFile(HANDLE File, PBYTE Data, DWORD Size, DWORD *Written, void *Overlapped)
{
    static const char Text[] = "000001\r\n";
    static const WCHAR Wide[] = { '0', '0', '0', '0', '0', '1', '\r', '\n' };
    const void *Record = Options.Unicode ? (const void *)Wide : (const void *)Text;
    size_t Length = Options.Unicode ? sizeof(Wide) : sizeof(Text) - 1;
    size_t Offset;

    if ((File != FILE_TYPE_DISK && File != FILE_TYPE_PIPE) || Overlapped || !Size || Size % Length)
        abort();
    for (Offset = 0; Offset < Size; Offset += Length)
    {
        if (memcmp(Data + Offset, Record, Length))
            abort();
    }
    if (!Calls++)
        First = Size;
    *Written = Calls == ShortWrite ? Size - 1 : Size;
    Bytes += *Written;
    return TRUE;
}

#define realloc(buffer, size) (DenyBatch && (size) == SORT_CHUNK ? NULL : realloc(buffer, size))
#include "sort_output.h"
#undef realloc

static int
CheckOutput(HANDLE File, BOOL Unicode, size_t Count, unsigned Short, unsigned ExpectedCalls, size_t ExpectedBytes)
{
    static const WCHAR Digits[] = { '0', '0', '0', '0', '0', '1' };
    static SORT_RECORD Record = { Digits, 6 };
    static PSORT_RECORD Order[8193];
    size_t Index;
    int Result;

    for (Index = 0; Index < Count; ++Index)
        Order[Index] = &Record;
    Options.Unicode = Unicode;
    ShortWrite = Short;
    Calls = First = Bytes = 0;
    Result = WriteRecords(File, Order, Count);
    if (Result == (Short ? SORT_FAILED : 0) && Calls == ExpectedCalls && Bytes == ExpectedBytes &&
        (!Count || First == (File == FILE_TYPE_PIPE || DenyBatch ? 8 : SORT_CHUNK)))
        return 0;
    fprintf(stderr, "file %d, unicode %d, %zu records, short write %u: result %d, %u calls, %u first, %zu bytes\n",
            File, Unicode, Count, Short, Result, Calls, First, Bytes);
    return 1;
}

int main(void)
{
    int Failures = 0;

    Failures += CheckOutput(FILE_TYPE_DISK, FALSE, 0, 0, 0, 0);
    Failures += CheckOutput(FILE_TYPE_DISK, FALSE, 8192, 0, 1, 65536);
    Failures += CheckOutput(FILE_TYPE_DISK, FALSE, 8193, 0, 2, 65544);
    Failures += CheckOutput(FILE_TYPE_DISK, TRUE, 4097, 0, 2, 65552);
    Failures += CheckOutput(FILE_TYPE_DISK, FALSE, 8193, 1, 1, 65535);
    Failures += CheckOutput(FILE_TYPE_DISK, FALSE, 8193, 2, 2, 65543);
    Failures += CheckOutput(FILE_TYPE_PIPE, FALSE, 8193, 0, 8193, 65544);
    DenyBatch = TRUE;
    Failures += CheckOutput(FILE_TYPE_DISK, FALSE, 2, 0, 2, 16);
    return Failures != 0;
}
