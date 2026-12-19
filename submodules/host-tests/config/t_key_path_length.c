/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CmpConstructName must not wrap the byte length of a deep key path
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The function under test is extracted verbatim from the production
 * ntos/config/cmkeycache.c at build time. The allocator shim uses an oversized
 * backing arena and records the logical allocation size separately, so the
 * unfixed backward copy cannot damage the host process while the test detects
 * the wrapped length deterministically.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uint16_t WCHAR;
typedef WCHAR *PWCHAR;
typedef void VOID;
typedef int BOOLEAN;

#define NTAPI
#define _In_
#define _Out_writes_(x)
#define PagedPool 0
#define TAG_CM 0
#define MAXUSHORT 0xffff
#define OBJ_NAME_PATH_SEPARATOR ((WCHAR)L'\\')
#define NULL ((void *)0)

typedef struct _UNICODE_STRING
{
    USHORT Length;
    USHORT MaximumLength;
    PWCHAR Buffer;
} UNICODE_STRING, *PUNICODE_STRING;

typedef struct _CM_NAME_CONTROL_BLOCK
{
    int Compressed;
    USHORT NameLength;
    WCHAR Name[256];
} CM_NAME_CONTROL_BLOCK, *PCM_NAME_CONTROL_BLOCK;

typedef struct _CM_KEY_CONTROL_BLOCK
{
    PCM_NAME_CONTROL_BLOCK NameBlock;
    struct _CM_KEY_CONTROL_BLOCK *ParentKcb;
} CM_KEY_CONTROL_BLOCK, *PCM_KEY_CONTROL_BLOCK;

static WCHAR RootNameBuffer[] = L"\\REGISTRY";
static UNICODE_STRING CmpRegistryRootName = {
    (USHORT)(9 * sizeof(WCHAR)),
    (USHORT)(9 * sizeof(WCHAR)),
    RootNameBuffer
};

static USHORT CmpNameCharCount(PCM_NAME_CONTROL_BLOCK Ncb)
{
    if (Ncb->Compressed) return Ncb->NameLength;
    return (USHORT)(Ncb->NameLength / sizeof(WCHAR));
}

static USHORT CmpReadNameFromBlock(PCM_NAME_CONTROL_BLOCK Ncb,
                                   PWCHAR Buffer,
                                   USHORT Count)
{
    memcpy(Buffer, Ncb->Name, Count * sizeof(WCHAR));
    return Count;
}

static void RtlCopyMemory(void *Destination, const void *Source, size_t Length)
{
    memcpy(Destination, Source, Length);
}

static unsigned char Arena[262144];
static size_t AllocationRequested;
static int AllocationCalls;
#define ARENA_OFFSET 131072u

static void *ExAllocatePoolZero(int PoolType, size_t Size, int Tag)
{
    (void)PoolType;
    (void)Tag;
    AllocationCalls++;
    AllocationRequested = Size;
    memset(Arena, 0, sizeof(Arena));
    if (Size == 0) return NULL;
    return Arena + ARENA_OFFSET;
}

#include "construct_name_extracted.inc"

static void FillName(CM_NAME_CONTROL_BLOCK *Ncb, USHORT CharCount)
{
    int i;
    memset(Ncb, 0, sizeof(*Ncb));
    Ncb->Compressed = 1;
    Ncb->NameLength = CharCount;
    for (i = 0; i < CharCount; i++) Ncb->Name[i] = (WCHAR)(L'a' + (i % 26));
}

static size_t WideLen(const wchar_t *Text)
{
    size_t Count = 0;
    while (Text[Count] != 0) Count++;
    return Count;
}

static void FillShortName(CM_NAME_CONTROL_BLOCK *Ncb, const wchar_t *Text)
{
    size_t i, Count = WideLen(Text);
    memset(Ncb, 0, sizeof(*Ncb));
    Ncb->Compressed = 0;
    Ncb->NameLength = (USHORT)(Count * sizeof(WCHAR));
    for (i = 0; i < Count; i++) Ncb->Name[i] = (WCHAR)Text[i];
}

static int WideEqual(PWCHAR Actual, const wchar_t *Expected, USHORT Length)
{
    size_t i, Count = Length / sizeof(WCHAR);
    if (WideLen(Expected) != Count) return 0;
    for (i = 0; i < Count; i++)
        if (Actual[i] != (WCHAR)Expected[i]) return 0;
    return 1;
}

static ULONG MakeChain(CM_KEY_CONTROL_BLOCK *Nodes,
                       CM_NAME_CONTROL_BLOCK *Names,
                       const USHORT *CharCounts,
                       int Count)
{
    ULONG Bytes = 9 * sizeof(WCHAR);
    int i;

    for (i = 0; i < Count; i++)
    {
        FillName(&Names[i], CharCounts[i]);
        Nodes[i].NameBlock = &Names[i];
        Nodes[i].ParentKcb = &Nodes[i + 1];
        Bytes += sizeof(WCHAR) + (ULONG)CharCounts[i] * sizeof(WCHAR);
    }
    Nodes[Count].NameBlock = &Names[0];
    Nodes[Count].ParentKcb = NULL;
    return Bytes;
}

int main(void)
{
    CM_KEY_CONTROL_BLOCK Nodes[129];
    CM_NAME_CONTROL_BLOCK Names[128];
    USHORT Lengths[128];
    ULONG TrueBytes;
    int i;
    PUNICODE_STRING Result;
    int Failed = 0;

    for (i = 0; i < 127; i++) Lengths[i] = 256;
    Lengths[127] = 118;
    TrueBytes = MakeChain(Nodes, Names, Lengths, 128);
    if (TrueBytes != 65534) return 93;

    AllocationCalls = 0;
    AllocationRequested = 0;
    Result = CmpConstructName(&Nodes[0]);
    if (Result == NULL || AllocationCalls != 1 || Result->Length != 65534)
    {
        printf("FAIL 65534-byte boundary key path was not constructed: result=%p allocations=%d length=%u\n",
               (void *)Result, AllocationCalls, Result ? Result->Length : 0);
        Failed = 1;
    }
    else
    {
        printf("PASS 65534-byte boundary key path still constructed\n");
    }

    Lengths[127] = 119;
    TrueBytes = MakeChain(Nodes, Names, Lengths, 128);
    if (TrueBytes != 65536) return 94;

    AllocationCalls = 0;
    AllocationRequested = 0;
    Result = CmpConstructName(&Nodes[0]);
    if (Result != NULL || AllocationCalls != 0)
    {
        printf("FAIL first unrepresentable 65536-byte key path reached allocation/copying: result=%p allocations=%d requested=%zu\n",
               (void *)Result, AllocationCalls, AllocationRequested);
        Failed = 1;
    }
    else
    {
        printf("PASS first unrepresentable 65536-byte key path rejected before allocation\n");
    }

    {
        CM_NAME_CONTROL_BLOCK LeafName;
        CM_NAME_CONTROL_BLOCK ParentName;
        CM_KEY_CONTROL_BLOCK Root;
        CM_KEY_CONTROL_BLOCK Parent;
        CM_KEY_CONTROL_BLOCK Leaf;
        USHORT ExpectedLength = (USHORT)(21 * sizeof(WCHAR));

        FillShortName(&LeafName, L"leaf");
        FillShortName(&ParentName, L"parent");
        Root.NameBlock = &ParentName;
        Root.ParentKcb = NULL;
        Parent.NameBlock = &ParentName;
        Parent.ParentKcb = &Root;
        Leaf.NameBlock = &LeafName;
        Leaf.ParentKcb = &Parent;

        AllocationCalls = 0;
        AllocationRequested = 0;
        Result = CmpConstructName(&Leaf);
        if (Result == NULL || AllocationCalls != 1 ||
            Result->Length != ExpectedLength ||
            Result->MaximumLength != ExpectedLength ||
            !WideEqual(Result->Buffer, L"\\REGISTRY\\parent\\leaf", Result->Length))
        {
            printf("FAIL representable key path was not constructed correctly\n");
            Failed = 1;
        }
        else
        {
            printf("PASS representable key path still constructed\n");
        }
    }

    if (Failed)
    {
        printf("config.key_path_length: FAIL\n");
        return 1;
    }
    printf("PASS: registry key path construction rejects unrepresentable lengths\n");
    return 0;
}
