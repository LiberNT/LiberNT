/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for NdrMesTypeAlignSize2, NdrMesTypeEncode2, NdrMesTypeDecode2 and NdrMesTypeFree2
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <rpc.h>
#include <midles.h>
#include <pseh/pseh2.h>
#include "pickle_c.h"
#include "AllocTracker.h"

/* Each line is what Windows 11 produced for the same calls and formatting */
static const char *const Golden[] =
{
    "simple create 0",
    "simple size 32",
    "simple encoded 32 01100800cccccccc100000000000000044332211665577000807060504030201eeeeeeeeeeeeeeee",
    "simple size after encode 24",
    "simple twice 56 01100800cccccccc100000000000000044332211665577000807060504030201100000000000000044332211665577000807060504030201",
    "simple decode create 0",
    "simple decoded 11223344 5566 77 102030405060708",
    "simple decoded again 11223344 5566 77 102030405060708",
    "simple decode past the end 1783",
    "simple decode short 0 1783",
    "pointers size 88",
    "pointers encoded 88 01100800cccccccc480000000000000003000000000002000400020008000200030000000a000000140000001e00000004000000000000000400000061006200630000000000000001000000020003000400000000000000",
    "pointers decoded 3 10 30 1 [abc] 3 allocations 3",
    "pointers freed 3",
    "empty pointers 48 48 01100800cccccccc20000000000000000000000000000000000002000000000001000000000000000100000000000000",
    "conformant 32 32 01100800cccccccc100000000000000003000000030000000101020203030000",
    "conformant dynamic 0 0 allocations 1 same 1",
    "conformant decoded 3 101 303",
};

static ULONG GoldenIndex, Allocations, Releases;
static volatile LONG AllocationFailureThreadId;

VOID RpcTestAllocFailNext(DWORD ThreadId)
{
    InterlockedExchange(&AllocationFailureThreadId, (LONG)ThreadId);
}

VOID RpcTestAllocFailClear(VOID)
{
    InterlockedExchange(&AllocationFailureThreadId, 0);
}

void __RPC_FAR *__RPC_USER MIDL_user_allocate(SIZE_T Size)
{
    void *Block;

    if ((DWORD)InterlockedCompareExchange(&AllocationFailureThreadId, 0, (LONG)GetCurrentThreadId()) == GetCurrentThreadId())
        return NULL;
    Allocations++;
    Block = HeapAlloc(GetProcessHeap(), 0, Size);
    RpcTestAllocTrackAllocation(Block, Size);
    return Block;
}

void __RPC_USER MIDL_user_free(void __RPC_FAR *Block)
{
    Releases++;
    RpcTestAllocTrackRelease(Block);
    HeapFree(GetProcessHeap(), 0, Block);
}

static VOID Check(PCSTR Format, ...)
{
    char Line[1024];
    va_list Args;

    va_start(Args, Format);
    vsnprintf(Line, sizeof(Line), Format, Args);
    va_end(Args);
    ok(GoldenIndex < ARRAYSIZE(Golden) && !strcmp(Line, Golden[GoldenIndex]), "line %lu: %s\n", GoldenIndex, Line);
    GoldenIndex++;
}

static VOID Hex(char *Out, SIZE_T Size, const BYTE *Data, ULONG Length)
{
    ULONG i;

    *Out = 0;
    for (i = 0; i < Length && (i + 1) * 2 < Size; i++)
        sprintf(Out + i * 2, "%02x", Data[i]);
}

static VOID TestSimple(VOID)
{
    PICKLE_SIMPLE Value = { 0x11223344, 0x5566, 0x77, 0x0102030405060708LL }, Out;
    char Text[512];
    BYTE *Buffer;
    handle_t Handle;
    ULONG Encoded = 0;
    SIZE_T Size;
    RPC_STATUS Status;
    DWORD Code;

    Buffer = _aligned_malloc(256, 8);
    memset(Buffer, 0xee, 256);
    Status = MesEncodeFixedBufferHandleCreate((char *)Buffer, 256, &Encoded, &Handle);
    Check("simple create %lu", Status);
    Size = PICKLE_SIMPLE_AlignSize(Handle, &Value);
    Check("simple size %Iu", Size);
    PICKLE_SIMPLE_Encode(Handle, &Value);
    Hex(Text, sizeof(Text), Buffer, Encoded + 8);
    Check("simple encoded %lu %s", Encoded, Text);
    Size = PICKLE_SIMPLE_AlignSize(Handle, &Value);
    Check("simple size after encode %Iu", Size);
    PICKLE_SIMPLE_Encode(Handle, &Value);
    Hex(Text, sizeof(Text), Buffer, Encoded);
    Check("simple twice %lu %s", Encoded, Text);
    MesHandleFree(Handle);

    Status = MesDecodeBufferHandleCreate((char *)Buffer, Encoded, &Handle);
    Check("simple decode create %lu", Status);
    memset(&Out, 0, sizeof(Out));
    PICKLE_SIMPLE_Decode(Handle, &Out);
    Check("simple decoded %lx %x %x %I64x", Out.Number, Out.Small, Out.Byte, Out.Big);
    memset(&Out, 0, sizeof(Out));
    PICKLE_SIMPLE_Decode(Handle, &Out);
    Check("simple decoded again %lx %x %x %I64x", Out.Number, Out.Small, Out.Byte, Out.Big);
    Code = 0;
    _SEH2_TRY
    {
        PICKLE_SIMPLE_Decode(Handle, &Out);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    Check("simple decode past the end %lu", Code);
    MesHandleFree(Handle);

    Status = MesDecodeBufferHandleCreate((char *)Buffer, 20, &Handle);
    Code = 0;
    _SEH2_TRY
    {
        PICKLE_SIMPLE_Decode(Handle, &Out);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    Check("simple decode short %lu %lu", Status, Code);
    MesHandleFree(Handle);
    _aligned_free(Buffer);
}

static VOID TestPointers(VOID)
{
    long Values[3] = { 10, 20, 30 };
    PICKLE_SIMPLE Inner = { 1, 2, 3, 4 };
    PICKLE_POINTERS Value = { 3, Values, (wchar_t *)L"abc", &Inner }, Empty = { 0, NULL, (wchar_t *)L"", NULL }, Out;
    char Text[1024];
    BYTE *Buffer;
    handle_t Handle;
    ULONG Encoded = 0;
    SIZE_T Size;

    Buffer = _aligned_malloc(512, 8);
    memset(Buffer, 0xee, 512);
    MesEncodeFixedBufferHandleCreate((char *)Buffer, 512, &Encoded, &Handle);
    Size = PICKLE_POINTERS_AlignSize(Handle, &Value);
    Check("pointers size %Iu", Size);
    PICKLE_POINTERS_Encode(Handle, &Value);
    Hex(Text, sizeof(Text), Buffer, Encoded);
    Check("pointers encoded %lu %s", Encoded, Text);
    MesHandleFree(Handle);

    MesDecodeBufferHandleCreate((char *)Buffer, Encoded, &Handle);
    memset(&Out, 0, sizeof(Out));
    Allocations = Releases = 0;
    PICKLE_POINTERS_Decode(Handle, &Out);
    Check("pointers decoded %ld %ld %ld %ld [%ls] %d allocations %lu", Out.Count, Out.Values ? Out.Values[0] : -1,
          Out.Values ? Out.Values[2] : -1, Out.Inner ? Out.Inner->Number : -1, Out.Name ? Out.Name : L"(null)",
          Out.Inner ? Out.Inner->Byte : -1, Allocations);
    MesHandleFree(Handle);
    MesDecodeBufferHandleCreate((char *)Buffer, Encoded, &Handle);
    PICKLE_POINTERS_Free(Handle, &Out);
    Check("pointers freed %lu", Releases);
    MesHandleFree(Handle);

    memset(Buffer, 0xee, 512);
    MesEncodeFixedBufferHandleCreate((char *)Buffer, 512, &Encoded, &Handle);
    Size = PICKLE_POINTERS_AlignSize(Handle, &Empty);
    PICKLE_POINTERS_Encode(Handle, &Empty);
    Hex(Text, sizeof(Text), Buffer, Encoded);
    Check("empty pointers %Iu %lu %s", Size, Encoded, Text);
    MesHandleFree(Handle);
    _aligned_free(Buffer);
}

static VOID TestConformant(VOID)
{
    PICKLE_CONFORMANT *Value, *Out;
    char Text[512];
    BYTE *Buffer = NULL, *Fixed;
    DWORD Code;
    handle_t Handle;
    ULONG Encoded = 0;
    SIZE_T Size;
    RPC_STATUS Status;

    Value = HeapAlloc(GetProcessHeap(), 0, sizeof(*Value) + 3 * sizeof(short));
    Value->Count = 3;
    Value->Items[0] = 0x101;
    Value->Items[1] = 0x202;
    Value->Items[2] = 0x303;
    Allocations = 0;
    Fixed = _aligned_malloc(256, 8);
    MesEncodeFixedBufferHandleCreate((char *)Fixed, 256, &Encoded, &Handle);
    Size = PICKLE_CONFORMANT_AlignSize(Handle, Value);
    PICKLE_CONFORMANT_Encode(Handle, Value);
    Hex(Text, sizeof(Text), Fixed, Encoded);
    Check("conformant %Iu %lu %s", Size, Encoded, Text);
    MesHandleFree(Handle);
    Status = MesEncodeDynBufferHandleCreate((char **)&Buffer, &Encoded, &Handle);
    Code = 0;
    _SEH2_TRY
    {
        PICKLE_CONFORMANT_Encode(Handle, Value);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    Check("conformant dynamic %lu %lu allocations %lu same %d", Status, Code, Allocations,
          Buffer && !Code && !memcmp(Buffer, Fixed, Encoded));
    MesHandleFree(Handle);
    Out = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Out) + 8 * sizeof(short));
    MesEncodeFixedBufferHandleCreate((char *)Fixed, 256, &Encoded, &Handle);
    PICKLE_CONFORMANT_Encode(Handle, Value);
    MesHandleFree(Handle);
    MesDecodeBufferHandleCreate((char *)Fixed, Encoded, &Handle);
    PICKLE_CONFORMANT_Decode(Handle, Out);
    Check("conformant decoded %ld %x %x", Out->Count, Out->Items[0], Out->Items[2]);
    MesHandleFree(Handle);
    HeapFree(GetProcessHeap(), 0, Out);
    if (Buffer && !Code)
        MIDL_user_free(Buffer);
    _aligned_free(Fixed);
    HeapFree(GetProcessHeap(), 0, Value);
}

START_TEST(TypePickling)
{
    TestSimple();
    TestPointers();
    TestConformant();
    ok(GoldenIndex == ARRAYSIZE(Golden), "%lu of %u lines\n", GoldenIndex, (UINT)ARRAYSIZE(Golden));
}
