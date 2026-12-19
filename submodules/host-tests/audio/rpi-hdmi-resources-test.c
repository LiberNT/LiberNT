/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise the production HDMI0 resource builder and rollback
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID;
typedef const char *PCSTR;
typedef uint32_t ULONG;
typedef uint64_t ULONG64;
typedef int32_t NTSTATUS;
typedef struct { int64_t QuadPart; } PHYSICAL_ADDRESS;
typedef struct
{
    ULONG Type, ShareDisposition, Flags;
    union
    {
        struct { ULONG Length, Alignment; PHYSICAL_ADDRESS MinimumAddress, MaximumAddress; } Memory;
        struct { ULONG MinimumVector, MaximumVector; } Interrupt;
        struct { ULONG RequestLine, Channel, TransferWidth; } DmaV3;
    } u;
} IO_RESOURCE_DESCRIPTOR, *PIO_RESOURCE_DESCRIPTOR;
typedef struct
{
    ULONG ListSize, InterfaceType, AlternativeLists;
    struct { ULONG Version, Revision, Count; IO_RESOURCE_DESCRIPTOR Descriptors[1]; } List[1];
} IO_RESOURCE_REQUIREMENTS_LIST, *PIO_RESOURCE_REQUIREMENTS_LIST;
typedef struct { ULONG Fdt, Node; } FDT_DRIVER_TREE, *PFDT_DRIVER_TREE;

#define UNIT_TEST
#define MAXULONG UINT32_MAX
#define MAXLONGLONG INT64_MAX
#define STATUS_SUCCESS 0
#define STATUS_DEVICE_CONFIGURATION_ERROR (-1)
#define STATUS_INSUFFICIENT_RESOURCES (-2)
#define STATUS_NOT_FOUND (-3)
#define NT_SUCCESS(Status) ((Status) >= 0)
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define FIELD_OFFSET(Type, Field) offsetof(Type, Field)
#define PAGED_CODE() ((void)0)
#define PagedPool 0
#define Internal 0
#define CmResourceTypeMemory 3
#define CmResourceTypeInterrupt 2
#define CmResourceTypeDma 4
#define CmResourceShareShared 3
#define CmResourceShareDeviceExclusive 1
#define CM_RESOURCE_MEMORY_READ_WRITE 0
#define CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE 0
#define CM_RESOURCE_DMA_V3 0x80
#define Width32Bits 2
#define DbgPrint(...) ((void)0)

static int FailAllocation, MissingNode, MissingReg, OpenCount, Allocations;
static ULONG ChannelMask = 0x7000;
static ULONG64 DmaSize = 0x400;
static ULONG Interrupts[] = {0, 89, 4, 0, 90, 4, 0, 91, 4, 0, 92, 4};
static ULONG InterruptBytes = sizeof(Interrupts);

static void *ExAllocatePoolZero(int Pool, size_t Size, ULONG Tag)
{
    void *Memory;
    (void)Pool;
    (void)Tag;
    if (FailAllocation)
        return NULL;
    Memory = calloc(1, Size);
    Allocations += Memory != NULL;
    return Memory;
}

static void ExFreePoolWithTag(void *Memory, ULONG Tag)
{
    (void)Tag;
    assert(Memory && Allocations);
    --Allocations;
    free(Memory);
}

static NTSTATUS FdtDriverOpenByCompatible(PCSTR Name, PFDT_DRIVER_TREE Tree)
{
    if (MissingNode)
        return STATUS_NOT_FOUND;
    Tree->Node = strstr(Name, "hdmi0") ? 0 : strstr(Name, "dvp") ? 1 : 2;
    ++OpenCount;
    return STATUS_SUCCESS;
}

static void FdtDriverClose(PFDT_DRIVER_TREE Tree)
{
    (void)Tree;
    assert(OpenCount == 1);
    --OpenCount;
}

static ULONG FdtDriverFindRegIndex(PFDT_DRIVER_TREE Tree, ULONG Node, PCSTR Name)
{
    static const PCSTR Names[] = {"hdmi", "packet", "hd", "phy", "rm"};
    ULONG Index;
    (void)Tree;
    assert(Node == 0);
    if (MissingReg)
        return MAXULONG;
    for (Index = 0; Index < RTL_NUMBER_OF(Names); ++Index)
        if (!strcmp(Name, Names[Index]))
            return Index;
    return MAXULONG;
}

static int FdtDriverReadReg(PFDT_DRIVER_TREE Tree, ULONG Node, ULONG Index,
                            ULONG64 *Base, ULONG64 *Size)
{
    static const ULONG64 Bases[] = {0xfef00700, 0xfef01b00, 0xfef20000, 0xfef00f00, 0xfef00f80};
    static const ULONG Sizes[] = {0x300, 0x200, 0x100, 0x80, 0x80};
    (void)Tree;
    if (Node == 0)
    {
        assert(Index < RTL_NUMBER_OF(Bases));
        *Base = Bases[Index];
        *Size = Sizes[Index];
    }
    else
    {
        *Base = Node == 1 ? 0xfef00000 : 0xfe007b00;
        *Size = Node == 1 ? 0x10 : DmaSize;
    }
    return 1;
}

static const void *FdtGetProperty(const ULONG *Fdt, ULONG Node, PCSTR Name, ULONG *Length)
{
    (void)Fdt;
    assert(Node == 2 && !strcmp(Name, "interrupts"));
    *Length = InterruptBytes;
    return Interrupts;
}

static int FdtReadU32(const ULONG *Fdt, ULONG Node, PCSTR Name, ULONG *Value)
{
    (void)Fdt;
    assert(Node == 2 && !strcmp(Name, "brcm,dma-channel-mask"));
    *Value = ChannelMask;
    return 1;
}

static int FdtReadCells(const void *Data, ULONG Length, ULONG Cell, ULONG Count, ULONG64 *Value)
{
    assert(Count == 1);
    if (Cell >= Length / sizeof(ULONG))
        return 0;
    *Value = ((const ULONG *)Data)[Cell];
    return 1;
}

#include "../../../drivers/wdm/audio/drivers/rpi5hdmi/resources.c"

static void CheckFailure(NTSTATUS Expected)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List = (void *)(uintptr_t)1;
    assert(Rpi4HdmiRequirements(&List) == Expected);
    assert(!List && !Allocations && !OpenCount);
}

int main(void)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PIO_RESOURCE_DESCRIPTOR Desc;

    assert(Rpi4HdmiRequirements(&List) == STATUS_SUCCESS);
    assert(Allocations == 1 && !OpenCount);
    assert(List->AlternativeLists == 1 && List->List[0].Count == 9);
    Desc = List->List[0].Descriptors;
    assert(Desc[0].u.Memory.MinimumAddress.QuadPart == 0xfef00700);
    assert(Desc[3].u.Memory.MinimumAddress.QuadPart == 0xfe007c00);
    assert(Desc[3].u.Memory.MaximumAddress.QuadPart == 0xfe007cff);
    assert(Desc[7].Type == CmResourceTypeInterrupt);
    assert(Desc[7].u.Interrupt.MinimumVector == 122);
    assert(Desc[8].Type == CmResourceTypeDma && Desc[8].u.DmaV3.Channel == 12);
    assert(Desc[8].u.DmaV3.RequestLine == 10);
    ExFreePoolWithTag(List, 0);

    FailAllocation = 1;
    CheckFailure(STATUS_INSUFFICIENT_RESOURCES);
    FailAllocation = 0;
    MissingNode = 1;
    CheckFailure(STATUS_NOT_FOUND);
    MissingNode = 0;
    MissingReg = 1;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    MissingReg = 0;
    ChannelMask = 0x6800;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    ChannelMask = 0x7000;
    DmaSize = 0x100;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    DmaSize = 0x400;
    InterruptBytes = 5 * sizeof(ULONG);
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    InterruptBytes = sizeof(Interrupts);
    Interrupts[3] = 1;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    Interrupts[3] = 0;
    Interrupts[5] = 1;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    return 0;
}
