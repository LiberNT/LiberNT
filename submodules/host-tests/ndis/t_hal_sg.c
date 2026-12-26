/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Map and flush chained NDIS buffers through the x86 HAL
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char *PUCHAR;
typedef uintptr_t ULONG_PTR;
typedef uint64_t ULONGLONG;
typedef unsigned int ULONG, *PULONG;
typedef int BOOLEAN, NTSTATUS, IO_ALLOCATION_ACTION;
typedef void *PVOID, *PADAPTER_OBJECT, *PIRP;
typedef struct
{
    PIRP CurrentIrp;
} DEVICE, *PDEVICE_OBJECT;
typedef struct
{
    PDEVICE_OBJECT DeviceObject;
    void *DeviceContext;
    PIRP CurrentIrp;
} WAIT_CONTEXT_BLOCK;
typedef struct _mdl
{
    struct _mdl *Next;
    PUCHAR Start;
    ULONG Size;
} MDL, *PMDL;
typedef struct
{
    uint64_t QuadPart;
} PHYSICAL_ADDRESS;
typedef struct
{
    PHYSICAL_ADDRESS Address;
    ULONG Length;
    ULONG_PTR Reserved;
} SCATTER_GATHER_ELEMENT, *PSCATTER_GATHER_ELEMENT;
typedef struct
{
    ULONG NumberOfElements;
    ULONG_PTR Reserved;
    SCATTER_GATHER_ELEMENT Elements[];
} SCATTER_GATHER_LIST, *PSCATTER_GATHER_LIST;
typedef void (*PDRIVER_LIST_CONTROL)(PDEVICE_OBJECT, PIRP, PSCATTER_GATHER_LIST, PVOID);
typedef struct
{
    PHYSICAL_ADDRESS PhysicalAddress;
    ULONG Counter;
} REGISTER_ENTRY, *PROS_MAP_REGISTER_ENTRY;
#define PAGE_SIZE 4096u
#define MAP_BASE_SW_SG ((ULONG_PTR)1)
#define ADDRESS_AND_SIZE_TO_SPAN_PAGES(x, n) ((((uintptr_t)(x) & 4095u) + (n) + 4095u) / 4096u)
#define MmGetMdlByteCount(m) ((m)->Size)
#define MmGetMdlVirtualAddress(m) ((m)->Start)
#define VOID void
#define IN
#define OUT
#define OPTIONAL
#define NTAPI
#define _In_
#define _In_opt_
#define _Inout_
#define ASSERT assert
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(a) ((a) >= 0)
#define UNREFERENCED_PARAMETER(p) (void)p
#define ExAllocatePoolUninitialized(t, n, k) malloc(n)
#define ExAllocatePoolWithTag(t, n, k) malloc(n)
#define ExFreePoolWithTag(p, t) free(p)
#define DPRINT(...)
#define DPRINT1(...)
#define STATUS_SUCCESS 0
#define STATUS_BUFFER_TOO_SMALL -1
#define STATUS_INSUFFICIENT_RESOURCES -2
#define STATUS_INVALID_PARAMETER -3
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define DeallocateObject 0
#define DeallocateObjectKeepRegisters 1
#define RtlCopyMemory memcpy
#define HalAllocateAdapterChannel(a, w, n, ctrl)                                                             \
    (ctrl((w)->DeviceObject, (w)->CurrentIrp, Base, (w)->DeviceContext) == 1 ? 0 : -1)
static PVOID Base;
static ULONG Mapped, Flushed, Freed;
typedef struct
{
    PMDL Mdl;
    PUCHAR Va;
    ULONG Bytes;
    PVOID Registers;
} SPAN;
static SPAN Expected[3];

static PHYSICAL_ADDRESS IoMapTransfer(PADAPTER_OBJECT Adapter, PMDL Mdl, PVOID Registers, PUCHAR Va,
                                      PULONG Length, BOOLEAN Write)
{
    assert(Mapped < 3 && Mdl == Expected[Mapped].Mdl);
    assert(Va == Expected[Mapped].Va && Registers == Expected[Mapped].Registers);
    assert(*Length <= Mdl->Size - (Va - Mdl->Start));
    /* Model a physical discontinuity within a single MDL. */
    assert(*Length >= Expected[Mapped].Bytes);
    *Length = Expected[Mapped++].Bytes;
    return (PHYSICAL_ADDRESS){(uint64_t)Mapped * 0x3000};
}

static void IoFlushAdapterBuffers(PADAPTER_OBJECT Adapter, PMDL Mdl, PVOID Registers, PUCHAR Va, ULONG Length,
                                  BOOLEAN Write)
{
    assert(Flushed < Mapped && Mdl == Expected[Flushed].Mdl);
    assert(Va == Expected[Flushed].Va && Registers == Expected[Flushed].Registers);
    assert(Length == Expected[Flushed].Bytes && !Write);
    Flushed++;
}

static void IoFreeMapRegisters(PADAPTER_OBJECT Adapter, PVOID Registers, ULONG Count)
{
    assert(Registers == Base && Count == Mapped);
    Freed++;
}

#include "hal_sg_code.h"

static void CheckList(PDEVICE_OBJECT Device, PIRP Irp, PSCATTER_GATHER_LIST List, PVOID Context)
{
    assert(List->NumberOfElements == Mapped);
    for (ULONG i = 0; i < Mapped; i++)
    {
        assert(List->Elements[i].Length == Expected[i].Bytes);
        assert(List->Elements[i].Address.QuadPart == (i + 1) * 0x3000);
    }
    HalPutScatterGatherList(NULL, List, FALSE);
}

int main(void)
{
    static _Alignas(4096) unsigned char Buffer[12288];
    REGISTER_ENTRY Registers[2] = {0};
    DEVICE Device = {0};
    MDL Payload = {NULL, Buffer, 153}, Empty = {&Payload, NULL, 0}, Header = {&Payload, Buffer + 8192, 4};

    for (int Software = 0; Software <= 1; Software++)
    {
        Base = Software ? (PVOID)((ULONG_PTR)Registers | MAP_BASE_SW_SG) : NULL;
        Expected[0] = (SPAN){&Header, Header.Start, 4, Base};
        Expected[1] = (SPAN){&Payload, Payload.Start, 153,
                             Software ? (PVOID)((ULONG_PTR)&Registers[1] | MAP_BASE_SW_SG) : NULL};
        Mapped = Flushed = Freed = 0;
        assert(HalBuildScatterGatherList(NULL, &Device, &Header, Header.Start, 157, CheckList, NULL, FALSE,
                                         NULL, 0) == 0);
        assert(Mapped == 2 && Flushed == 2 && Freed == 1);
    }

    Base = NULL;
    Header.Next = &Empty;
    Payload.Start = Buffer + 4094;
    Expected[0] = (SPAN){&Header, Header.Start + 1, 3, NULL};
    Expected[1] = (SPAN){&Payload, Payload.Start, 2, NULL};
    Expected[2] = (SPAN){&Payload, Payload.Start + 2, 5, NULL};
    Mapped = Flushed = Freed = 0;
    assert(HalBuildScatterGatherList(NULL, &Device, &Header, Header.Start + 1, 10, CheckList, NULL, FALSE,
                                     NULL, 0) == 0);
    assert(Mapped == 3 && Flushed == 3 && Freed == 1);
    Mapped = Flushed = Freed = 0;
    assert(HalBuildScatterGatherList(NULL, &Device, &Header, Header.Start, 158, CheckList, NULL, FALSE, NULL,
                                     0) == STATUS_INVALID_PARAMETER);
    assert(HalBuildScatterGatherList(NULL, &Device, &Header, Buffer + 256, 1, CheckList, NULL, FALSE, NULL,
                                     0) == STATUS_INVALID_PARAMETER);
    assert(!Mapped && !Flushed && !Freed);
    Expected[0] = (SPAN){&Payload, Payload.Start + 3, 1, NULL};
    assert(HalBuildScatterGatherList(NULL, &Device, &Header, Payload.Start + 3, 1, CheckList, NULL, FALSE,
                                     NULL, 0) == 0);
    assert(Mapped == 1 && Flushed == 1 && Freed == 1);
    return 0;
}
