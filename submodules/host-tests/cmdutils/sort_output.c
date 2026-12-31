/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check SORT output batching, stream boundaries and write failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include <stdlib.h>

static void *Reallocate(void *Buffer, size_t Size);

#define realloc Reallocate
#include "base/applications/cmdutils/sort/sort.c"
#undef realloc
#include <hostkernel32.h>

#define DISK ((HANDLE)(ULONG_PTR)FILE_TYPE_DISK)
#define PIPE ((HANDLE)(ULONG_PTR)FILE_TYPE_PIPE)

static unsigned Calls, ShortWrite;
static size_t Bytes;
static DWORD First;
static BOOL DenyBatch;

static void *
Reallocate(void *Buffer, size_t Size)
{
    return DenyBatch && Size == SORT_CHUNK ? NULL : realloc(Buffer, Size);
}

DWORD WINAPI GetFileType(HANDLE File) { return (DWORD)(ULONG_PTR)File; }

BOOL WINAPI
WriteFile(HANDLE File, LPCVOID Data, DWORD Size, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    static const char Text[] = "000001\r\n";
    static const WCHAR Wide[] = L"000001\r\n";
    const void *Record = Options.Unicode ? (const void *)Wide : (const void *)Text;
    size_t Length = Options.Unicode ? sizeof(Wide) - sizeof(WCHAR) : sizeof(Text) - 1;
    size_t Offset;
    BOOL Same = TRUE;

    HOST_CHECK((File == DISK || File == PIPE) && !Overlapped && Size && !(Size % Length));
    for (Offset = 0; Offset < Size; Offset += Length)
        Same &= !memcmp((const BYTE *)Data + Offset, Record, Length);
    HOST_CHECK(Same);
    if (!Calls++)
        First = Size;
    *Written = Calls == ShortWrite ? Size - 1 : Size;
    Bytes += *Written;
    return TRUE;
}

static void
CheckOutput(HANDLE File, BOOL Unicode, size_t Count, unsigned Short, unsigned ExpectedCalls, size_t ExpectedBytes)
{
    static SORT_RECORD Record = { L"000001", 6 };
    static PSORT_RECORD Order[8193];
    size_t Index;
    int Result;

    for (Index = 0; Index < Count; ++Index)
        Order[Index] = &Record;
    Options.Unicode = Unicode;
    ShortWrite = Short;
    Calls = First = Bytes = 0;
    Result = WriteRecords(File, Order, Count);
    HOST_CHECK_MSG(Result == (Short ? SORT_FAILED : 0) && Calls == ExpectedCalls && Bytes == ExpectedBytes,
                   "file %u, unicode %d, %zu records, short write %u: result %d, %u calls, %zu bytes",
                   (unsigned)(ULONG_PTR)File, Unicode, Count, Short, Result, Calls, Bytes);
    HOST_CHECK_MSG(!Count || First == (File == PIPE || DenyBatch ? 8 : SORT_CHUNK), "first write of %u bytes", (unsigned)First);
}

int main(void)
{
    CheckOutput(DISK, FALSE, 0, 0, 0, 0);
    CheckOutput(DISK, FALSE, 8192, 0, 1, 65536);
    CheckOutput(DISK, FALSE, 8193, 0, 2, 65544);
    CheckOutput(DISK, TRUE, 4097, 0, 2, 65552);
    CheckOutput(DISK, FALSE, 8193, 1, 1, 65535);
    CheckOutput(DISK, FALSE, 8193, 2, 2, 65543);
    CheckOutput(PIPE, FALSE, 8193, 0, 8193, 65544);
    DenyBatch = TRUE;
    CheckOutput(DISK, FALSE, 2, 0, 2, 16);
    return HOST_CHECK_DONE();
}
