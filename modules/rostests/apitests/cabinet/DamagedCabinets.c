/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Extract cabinets whose compressed data does not fit together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <fdi.h>

#define FRAME 32768

static BYTE Cabinet[2 * FRAME], Output[FRAME];
static ULONG Size, Position, Extracted, PageSize;
static DWORD Exception;
static BOOL Copied;

static ULONG Bits, BitCount;

static void
PutByte(BYTE Value)
{
    Cabinet[Size++] = Value;
}

static void
PutNumber(ULONG Value, ULONG Bytes)
{
    while (Bytes--)
    {
        PutByte((BYTE)Value);
        Value >>= 8;
    }
}

/* Deflate takes the lowest bit first */
static void
PutZipBits(ULONG Value, ULONG Count)
{
    while (Count--)
    {
        Bits |= (Value & 1) << BitCount;
        Value >>= 1;
        if (++BitCount == 8)
        {
            PutByte((BYTE)Bits);
            Bits = BitCount = 0;
        }
    }
}

/* LZX takes the highest bit of each 16 first */
static void
PutLzxBits(ULONG Value, ULONG Count)
{
    while (Count--)
    {
        Bits = Bits << 1 | ((Value >> Count) & 1);
        if (++BitCount == 16)
        {
            PutNumber(Bits, 2);
            Bits = BitCount = 0;
        }
    }
}

static void
EndLzxBits(void)
{
    while (BitCount)
        PutLzxBits(0, 1);
}

/* One file in one folder with one block */
static void
Begin(USHORT Compression)
{
    ZeroMemory(Cabinet, sizeof(Cabinet));
    Size = Bits = BitCount = 0;
    PutNumber('FCSM', 4);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(44, 4);
    PutNumber(0, 4);
    PutNumber(0x0103, 2);
    PutNumber(1, 2);
    PutNumber(1, 2);
    PutNumber(0, 2);
    PutNumber(1, 2);
    PutNumber(0, 2);
    PutNumber(62, 4);
    PutNumber(1, 2);
    PutNumber(Compression, 2);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0, 2);
    PutNumber(0x5c21, 2);
    PutNumber(0, 2);
    PutNumber(0x20, 2);
    PutByte('a');
    PutByte(0);
    PutNumber(0, 4);
    PutNumber(0, 4);
}

static void
End(USHORT Length)
{
    *(UNALIGNED DWORD *)(Cabinet + 8) = Size;
    *(UNALIGNED DWORD *)(Cabinet + 44) = Length;
    *(UNALIGNED USHORT *)(Cabinet + 66) = (USHORT)(Size - 70);
    *(UNALIGNED USHORT *)(Cabinet + 68) = Length;
}

/* Lengths of codes: zeros, a 1, and zeros again */
static void
PutLzxZeros(ULONG Count)
{
    while (Count)
    {
        ULONG Run = min(Count, 51);

        if (Count > 51 && Count - Run < 20)
            Run = Count - 20;
        PutLzxBits(0, 1);
        PutLzxBits(Run - 20, 5);
        Count -= Run;
    }
}

static void
PutLzxLengths(ULONG Before, ULONG After, BOOL One)
{
    ULONG i;

    /* 18 is a run of zeros and has the code 0, 0 has 10, and 16 makes a 1 and has 11 */
    for (i = 0; i < 20; i++)
        PutLzxBits(i == 18 ? 1 : i == 0 || i == 16 ? 2 : 0, 4);
    PutLzxZeros(Before);
    if (One)
        PutLzxBits(3, 2);
    PutLzxZeros(After);
}

/* An uncompressed block, then one match of 8 bytes at the first of the repeated offsets */
static void
MakeLzx(ULONG Raw, ULONG Offset, USHORT Length)
{
    ULONG i;

    Begin(3 | 15 << 8);
    PutLzxBits(0, 1);
    PutLzxBits(3, 3);
    PutLzxBits(Raw >> 8, 16);
    PutLzxBits(Raw & 0xff, 8);
    EndLzxBits();
    PutNumber(Offset, 4);
    PutNumber(1, 4);
    PutNumber(1, 4);
    for (i = 0; i < Raw; i++)
        PutByte((BYTE)('a' + i % 8));

    PutLzxBits(1, 3);
    PutLzxBits(0, 16);
    PutLzxBits(8, 8);
    PutLzxLengths('A', 255 - 'A', TRUE);
    for (i = 0; i < 20; i++)
        PutLzxBits(i == 18 ? 1 : i == 0 || i == 16 ? 2 : 0, 4);
    for (i = 0; i < 6; i++)
        PutLzxBits(2, 2);
    PutLzxBits(3, 2);
    PutLzxZeros(240 - 7);
    PutLzxLengths(249, 0, FALSE);
    PutLzxBits(1, 1);
    EndLzxBits();
    PutNumber(0, 2);
    End(Length);
}

/* A block with dynamic codes whose code lengths are all 0 */
static void
MakeZip(void)
{
    ULONG i;

    Begin(1);
    PutByte('C');
    PutByte('K');
    PutZipBits(1, 1);
    PutZipBits(2, 2);
    PutZipBits(0, 5);
    PutZipBits(0, 5);
    PutZipBits(15, 4);
    for (i = 0; i < 19; i++)
        PutZipBits(0, 3);
    PutZipBits(0, 32);
    End(16);
}

static void
MakeQuantum(ULONG Seed)
{
    ULONG i;

    Begin(2 | 1 << 4 | 10 << 8);
    for (i = 0; i < 2000; i++)
    {
        Seed = Seed * 1103515245 + 12345;
        PutByte((BYTE)(Seed >> 16));
    }
    End(1024);
}

static void * __cdecl
Allocate(ULONG Bytes)
{
    ULONG Rounded = (Bytes + 15) & ~15, Pages = (Rounded + PageSize - 1) / PageSize;
    PBYTE Block = VirtualAlloc(NULL, (Pages + 1) * PageSize, MEM_COMMIT, PAGE_READWRITE);
    DWORD Old;

    if (!Block)
        return NULL;
    VirtualProtect(Block + Pages * PageSize, PageSize, PAGE_NOACCESS, &Old);
    return Block + Pages * PageSize - Rounded;
}

static void __cdecl
Release(void *Block)
{
    MEMORY_BASIC_INFORMATION Information;

    if (Block && VirtualQuery(Block, &Information, sizeof(Information)))
        VirtualFree(Information.AllocationBase, 0, MEM_RELEASE);
}

static INT_PTR __cdecl
Open(LPSTR Name, int Flags, int Mode)
{
    Position = 0;
    return 1;
}

static UINT __cdecl
ReadFrom(INT_PTR File, void *Buffer, UINT Bytes)
{
    Bytes = Position < Size ? min(Bytes, Size - Position) : 0;
    CopyMemory(Buffer, Cabinet + Position, Bytes);
    Position += Bytes;
    return Bytes;
}

static UINT __cdecl
WriteTo(INT_PTR File, void *Buffer, UINT Bytes)
{
    if (Extracted + Bytes <= sizeof(Output))
        CopyMemory(Output + Extracted, Buffer, Bytes);
    Extracted += Bytes;
    return Bytes;
}

static int __cdecl
Close(INT_PTR File)
{
    return 0;
}

static LONG __cdecl
Seek(INT_PTR File, LONG Distance, int Origin)
{
    Position = Distance + (Origin == SEEK_CUR ? Position : Origin == SEEK_END ? Size : 0);
    return Position;
}

static INT_PTR __cdecl
Notify(FDINOTIFICATIONTYPE Type, PFDINOTIFICATION Notification)
{
    if (Type == fdintCOPY_FILE)
        return 2;
    return Type == fdintCLOSE_FILE_INFO ? TRUE : 0;
}

static LONG CALLBACK
OnException(PEXCEPTION_POINTERS Pointers)
{
    Exception = Pointers->ExceptionRecord->ExceptionCode;
    ExitThread(0);
    return EXCEPTION_CONTINUE_SEARCH;
}

static DWORD CALLBACK
Extractor(PVOID Parameter)
{
    static CHAR Name[] = "x.cab", Path[] = "";
    ERF Error = { 0 };
    HFDI Context = FDICreate(Allocate, Release, Open, ReadFrom, WriteTo, Close, Seek, cpuUNKNOWN, &Error);

    if (Context)
    {
        Copied = FDICopy(Context, Name, Path, 0, Notify, NULL, NULL);
        FDIDestroy(Context);
    }
    return 0;
}

static void
Extract(PCSTR Name, BOOL Good, ULONG Length)
{
    PVOID Handler = AddVectoredExceptionHandler(1, OnException);
    HANDLE Thread;
    BOOL Ends;

    Exception = 0;
    Copied = -1;
    Extracted = 0;
    Thread = CreateThread(NULL, 0, Extractor, NULL, 0, NULL);
    Ends = WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0;
    if (!Ends)
        TerminateThread(Thread, 0);
    CloseHandle(Thread);
    RemoveVectoredExceptionHandler(Handler);

    ok(Ends, "%s: does not end\n", Name);
    ok(!Exception, "%s: exception %08lx\n", Name, Exception);
    if (Ends && !Exception)
    {
        ok(Copied == Good, "%s: FDICopy returned %d\n", Name, Copied);
        if (Good)
            ok(Extracted == Length, "%s: %lu bytes instead of %lu\n", Name, Extracted, Length);
    }
}

static ULONG
Sum(ULONG Length)
{
    ULONG i, Result = 0;

    for (i = 0; i < Length; i++)
        Result = Result * 31 + Output[i];
    return Result;
}

START_TEST(DamagedCabinets)
{
    static const ULONG Sums[16] = { 0, 0x87d8a139, 0x837a8303, 0, 0, 0, 0, 0, 0, 0, 0x1ad5e5c8, 0, 0, 0, 0xf3530f66, 0 };
    SYSTEM_INFO System;
    ULONG i;

    GetSystemInfo(&System);
    PageSize = System.dwPageSize;

    Begin(0);
    for (i = 0; i < 16; i++)
        PutByte((BYTE)('a' + i));
    End(16);
    Extract("not compressed", TRUE, 16);
    ok(!memcmp(Output, "abcdefghijklmnop", 16), "Other bytes were extracted\n");

    MakeLzx(16, 8, 24);
    Extract("LZX with a match", TRUE, 24);
    ok(!memcmp(Output, "abcdefghabcdefghabcdefgh", 24), "Other bytes were extracted\n");

    /* An offset is wrapped at the size of the window */
    MakeLzx(16, 0x7fff8008, 24);
    Extract("LZX with an offset of 2 GB", TRUE, 24);
    ok(!memcmp(Output, "abcdefghabcdefghabcdefgh", 24), "Other bytes were extracted\n");
    MakeLzx(16, 0xffff8010, 24);
    Extract("LZX with an offset of nearly 4 GB", TRUE, 24);
    ok(!memcmp(Output, "abcdefghabcdefghabcdefgh", 24), "Other bytes were extracted\n");
    MakeLzx(16, 0x1000, 24);
    Extract("LZX with an offset in front of the data", TRUE, 24);
    ok(!memcmp(Output, "abcdefghabcdefgh\0\0\0\0\0\0\0\0", 24), "Other bytes were extracted\n");
    MakeLzx(FRAME - 2, 8, FRAME);
    Extract("LZX with a match over the end of the block", FALSE, 0);

    MakeZip();
    Extract("MSZIP without codes", FALSE, 0);

    /* Matches of random data mostly run over the end of a block that fills the window */
    for (i = 1; i <= _countof(Sums); i++)
    {
        MakeQuantum(i);
        Extract("Quantum with random data", Sums[i - 1] != 0, 1024);
        if (Sums[i - 1])
            ok(Sum(1024) == Sums[i - 1], "Seed %lu: the sum is %08lx\n", i, Sum(1024));
    }
}
