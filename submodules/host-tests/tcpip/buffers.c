/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packet allocation rollback and copying across MDLs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef char *PCHAR;
typedef uint32_t ULONG, UINT, *PUINT;
typedef int LONG, BOOLEAN, NDIS_STATUS, NTSTATUS;
#define STATUS_SUCCESS 0
#define STATUS_INVALID_BUFFER_SIZE (-3)
#define STATUS_INSUFFICIENT_RESOURCES (-4)
typedef size_t NPAGED_LOOKASIDE_LIST;
typedef struct _MDL { struct _MDL *Next; PCHAR Base; UINT Length; } MDL, *PNDIS_BUFFER;
typedef struct { PNDIS_BUFFER Head; unsigned Context; } NDIS_PACKET, *PNDIS_PACKET;

#define ASSERT assert
#define C_ASSERT(x) _Static_assert(x, #x)
#define min(a,b) ((a) < (b) ? (a) : (b))
#define MAXULONG UINT32_MAX
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() DISPATCH_LEVEL
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p, 0, n)
#define ReadAcquire(p) (*(p))
#define MmGetMdlByteCount(m) ((m)->Length)
#define MmGetMdlVirtualAddress(m) ((m)->Base)
#define MmGetSystemAddressForMdlSafe(m,p) ((m)->Base)
#define PC(f) (&(f)->Context)
#define NdisQueryPacket(p,a,b,m,n) (*(m) = (p)->Head)
#define NdisChainBufferAtFront(p,m) ((p)->Head = (m))
#define NdisUnchainBufferAtFront(p,m) do { *(m) = (p)->Head; if (*(m)) (p)->Head = (*(m))->Next; } while (0)
#define NdisFreePacket(p) Release(p)
#define NdisFreeBuffer(m) Release(m)
#define NDIS_STATUS_SUCCESS 0
#define NDIS_STATUS_RESOURCES (-1)
#define NDIS_STATUS_INVALID_LENGTH (-2)
#define GlobalPacketPool 1
#define GlobalBufferPool 2
#define ExInitializeNPagedLookasideList(l,a,b,f,s,t,d) (*(l) = (s))
#define ExDeleteNPagedLookasideList(l) (*(l) = 0)
#define ExAllocateFromNPagedLookasideList(l) Allocate(*(l))
#define ExFreeToNPagedLookasideList(l,p) Release(p)
#define ExAllocatePoolWithTag(t,s,g) Allocate(s)
#define ExFreePoolWithTag(p,t) Release(p)

static unsigned Step, Fail, Live;

static LONG InterlockedExchange(volatile LONG *Value, LONG Next)
{
    LONG Old = *Value;

    *Value = Next;
    return Old;
}

static PVOID Allocate(size_t Size)
{
    PVOID Block;

    if (++Step == Fail)
        return NULL;
    Block = malloc(Size);
    ASSERT(Block);
    ++Live;
    return Block;
}

static void Release(PVOID Block)
{
    ASSERT(Live && Block);
    --Live;
    free(Block);
}

static VOID NdisAllocatePacket(NDIS_STATUS *Status, PNDIS_PACKET *Packet, int Pool)
{
    ASSERT(Pool == GlobalPacketPool);
    *Packet = Allocate(sizeof(**Packet));
    *Status = *Packet ? NDIS_STATUS_SUCCESS : NDIS_STATUS_RESOURCES;
}

static VOID NdisAllocateBuffer(NDIS_STATUS *Status, PNDIS_BUFFER *Buffer, int Pool, PCHAR Data, UINT Length)
{
    ASSERT(Pool == GlobalBufferPool);
    *Buffer = Allocate(sizeof(**Buffer));
    if (*Buffer)
        **Buffer = (MDL){NULL, Data, Length};
    *Status = *Buffer ? NDIS_STATUS_SUCCESS : NDIS_STATUS_RESOURCES;
}

#include <packet.c>

static VOID CheckAllocation(UINT Length)
{
    PNDIS_PACKET Frame;
    NDIS_STATUS Status;
    char Bytes[4096] = {1, 2, 3};
    PCHAR Data;
    UINT Size;

    for (Fail = 1; Fail <= 3; ++Fail)
    {
        Step = 0;
        Status = AllocatePacketWithBuffer(&Frame, Bytes, Length);
        ASSERT(Status == NDIS_STATUS_RESOURCES);
        ASSERT(!Live && !Frame && Step == Fail);
    }
    Fail = 0;
    Status = AllocatePacketWithBuffer(&Frame, Bytes, Length);
    ASSERT(Status == NDIS_STATUS_SUCCESS);
    ASSERT(Frame && !Frame->Context);
    GetDataPtr(Frame, 0, &Data, &Size);
    ASSERT(Size == Length && Data != Bytes && !memcmp(Data, Bytes, Length));
    GetDataPtr(Frame, Length, &Data, &Size);
    ASSERT(!Data && !Size);
    FreeNdisPacket(Frame);
    ASSERT(!Live);
}

int main(void)
{
    char Output[8] = ".......";
    MDL End = {NULL, "cde", 3}, Empty = {&End, NULL, 0}, Start = {&Empty, "ab", 2};
    MDL Tail = {NULL, Output + 3, 4}, Target = {&Tail, Output, 3};
    NDIS_PACKET Source = {&Start, 0};
    UINT Count;

    PCHAR Data;
    NTSTATUS Status;

    Status = MapTransferBuffer(NULL, 0, &Data);
    ASSERT(Status == STATUS_SUCCESS && !Data);
    Status = MapTransferBuffer(NULL, 1, &Data);
    ASSERT(Status == STATUS_INVALID_BUFFER_SIZE && !Data);
    Status = MapTransferBuffer(&Start, 3, &Data);
    ASSERT(Status == STATUS_INVALID_BUFFER_SIZE && !Data);
    Status = MapTransferBuffer(&Start, 2, &Data);
    ASSERT(Status == STATUS_SUCCESS && Data == Start.Base);
    PacketDataInitialize();
    CheckAllocation(32);
    CheckAllocation(4096);
    Count = CopyPacketToBufferChain(&Target, 1, &Source, 1, MAXULONG);
    ASSERT(Count == 4 && !strcmp(Output, ".bcde.."));
    Count = CopyBufferToBufferChain(&Target, 2, "0123456", 7);
    ASSERT(Count == 5 && !strcmp(Output, ".b01234"));
    Count = CopyPacketToBuffer(Output, &Source, MAXULONG, 7);
    ASSERT(!Count && !strcmp(Output, ".b01234"));
    End.Base = NULL;
    Status = MapTransferBuffer(&End, 2, &Data);
    ASSERT(Status == STATUS_INSUFFICIENT_RESOURCES && !Data);
    Count = CopyPacketToBuffer(Output, &Source, 0, 7);
    ASSERT(Count == 2 && !strcmp(Output, "ab01234"));
    PacketDataShutdown();
    ASSERT(!Live);
    return 0;
}
