/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cache type HalAllocateCommonBuffer gives a cached and a non-cached common buffer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define KMT_COMMON_BUFFER_PREFIX "HalCommonBufferCache: "

#define KMT_PTE_VALID      (1ULL << 0)
#define KMT_PTE_PWT        (1ULL << 3)
#define KMT_PTE_PCD        (1ULL << 4)
#define KMT_PTE_PAT        (1ULL << 7)
#define KMT_PTE_CACHE_BITS (KMT_PTE_PWT | KMT_PTE_PCD | KMT_PTE_PAT)
#define KMT_PTE_NONCACHED  (KMT_PTE_PCD | KMT_PTE_PWT)
#define KMT_PTE_WRITEBACK  0ULL

#if defined(_M_AMD64)
#define KMT_PTE_BASE 0xFFFFF68000000000ULL
#define KMT_PTE_CHECKS 1
#elif defined(_M_IX86)
#define KMT_PTE_BASE 0xC0000000u
#define KMT_PTE_CHECKS 1
#else
#define KMT_PTE_CHECKS 0
#endif

#define ok_dbg(test, ...)                                                 \
    do {                                                                  \
        INT KmtCondition__ = (INT)(test);                                 \
        if (!KmtCondition__)                                              \
            DPRINT1(KMT_COMMON_BUFFER_PREFIX "FAIL: " __VA_ARGS__);        \
        ok_(KmtCondition__, __FILE__, __LINE__, __VA_ARGS__);             \
    } while (0)

#define trace_dbg(...)                                                    \
    do {                                                                  \
        trace(__VA_ARGS__);                                               \
        DPRINT1(KMT_COMMON_BUFFER_PREFIX __VA_ARGS__);                    \
    } while (0)

static const GUID UsbHostControllerInterface =
    { 0x3ABF6F2D, 0x71C4, 0x462A, { 0x8A, 0x92, 0x1E, 0x68, 0x61, 0xE6, 0xAF, 0x27 } };

typedef struct _COMMON_BUFFER
{
    PVOID VirtualAddress;
    PHYSICAL_ADDRESS LogicalAddress;
    ULONGLONG FirstPte;
} COMMON_BUFFER, *PCOMMON_BUFFER;

#if KMT_PTE_CHECKS
#if defined(_M_AMD64)
static
ULONGLONG
ReadPte(PVOID Address)
{
    ULONG64 Offset = (((ULONG64)Address >> PAGE_SHIFT) & 0xFFFFFFFFFULL) << 3;
    return *(PULONGLONG)(KMT_PTE_BASE + Offset);
}

static
ULONGLONG
PteFrame(ULONGLONG Pte)
{
    return (Pte & 0x000FFFFFFFFFF000ULL) >> PAGE_SHIFT;
}
#else
static
ULONGLONG
ReadPte(PVOID Address)
{
    ULONG Offset = (ULONG)Address >> PAGE_SHIFT;
    if (ExIsProcessorFeaturePresent(PF_PAE_ENABLED))
        return *(PULONGLONG)(KMT_PTE_BASE + (Offset << 3));
    return *(PULONG)(KMT_PTE_BASE + (Offset << 2));
}

static
ULONGLONG
PteFrame(ULONGLONG Pte)
{
    if (ExIsProcessorFeaturePresent(PF_PAE_ENABLED))
        return (Pte >> PAGE_SHIFT) & 0xFFFFFFULL;
    return (Pte >> PAGE_SHIFT) & 0xFFFFFULL;
}
#endif

static
PCSTR
CacheTypeOf(ULONGLONG CacheBits)
{
    switch ((ULONG)CacheBits)
    {
        case KMT_PTE_WRITEBACK: return "write-back (PCD, PWT and PAT clear)";
        case KMT_PTE_NONCACHED: return "non-cached (PCD and PWT set)";
        case KMT_PTE_PWT: return "write-combined (PWT set)";
        default: return "of an unrecognised cache type";
    }
}
#endif

static
ULONG
Pattern(ULONG Index, BOOLEAN CacheEnabled)
{
    return (Index * 0x9E3779B9u) ^ (CacheEnabled ? 0x11111111u : 0x22222222u);
}

static
BOOLEAN
AllocateAndCheck(
    _In_ PDMA_ADAPTER Adapter,
    _In_ BOOLEAN CacheEnabled,
    _In_ ULONG Pages,
    _Out_ PCOMMON_BUFFER Buffer)
{
    ULONG Count = Pages * PAGE_SIZE / sizeof(ULONG);
    PULONG Data;
    ULONG i;

    RtlZeroMemory(Buffer, sizeof(*Buffer));
    Buffer->VirtualAddress = Adapter->DmaOperations->AllocateCommonBuffer(Adapter, Pages * PAGE_SIZE,
                                                                          &Buffer->LogicalAddress, CacheEnabled);
    ok_dbg(Buffer->VirtualAddress != NULL, "CacheEnabled %d, %lu pages: AllocateCommonBuffer returned NULL\n",
           CacheEnabled, Pages);
    if (!Buffer->VirtualAddress)
        return FALSE;

    ok_dbg(((ULONG_PTR)Buffer->VirtualAddress & (PAGE_SIZE - 1)) == 0,
           "CacheEnabled %d: buffer %p is not page-aligned\n", CacheEnabled, Buffer->VirtualAddress);

#if KMT_PTE_CHECKS
    {
        ULONGLONG ExpectedCache = CacheEnabled ? KMT_PTE_WRITEBACK : KMT_PTE_NONCACHED;
        ULONGLONG Pte = ReadPte(Buffer->VirtualAddress);
        PHYSICAL_ADDRESS Physical = MmGetPhysicalAddress(Buffer->VirtualAddress);

        trace_dbg("CacheEnabled %d, %lu pages: buffer %p, logical address %I64x, PTE %I64x: %s\n",
                  CacheEnabled, Pages, Buffer->VirtualAddress, Buffer->LogicalAddress.QuadPart, Pte,
                  CacheTypeOf(Pte & KMT_PTE_CACHE_BITS));
        ok_dbg((Pte & KMT_PTE_VALID) != 0, "CacheEnabled %d: PTE %I64x of %p is not valid\n",
               CacheEnabled, Pte, Buffer->VirtualAddress);
        ok_dbg((Pte & KMT_PTE_CACHE_BITS) == ExpectedCache,
               "CacheEnabled %d: PTE %I64x maps the buffer %s, expected %s\n",
               CacheEnabled, Pte, CacheTypeOf(Pte & KMT_PTE_CACHE_BITS), CacheTypeOf(ExpectedCache));
        ok_dbg(PteFrame(Pte) == (ULONGLONG)(Buffer->LogicalAddress.QuadPart >> PAGE_SHIFT),
               "CacheEnabled %d: PTE %I64x holds frame %I64x, but the logical address the caller got is %I64x\n",
               CacheEnabled, Pte, PteFrame(Pte), Buffer->LogicalAddress.QuadPart);
        ok_dbg(Physical.QuadPart == Buffer->LogicalAddress.QuadPart,
               "CacheEnabled %d: MmGetPhysicalAddress(%p) is %I64x, but the logical address the caller got is %I64x\n",
               CacheEnabled, Buffer->VirtualAddress, Physical.QuadPart, Buffer->LogicalAddress.QuadPart);
        ok_dbg(Buffer->LogicalAddress.QuadPart != 0, "CacheEnabled %d: the logical address is 0\n", CacheEnabled);

        for (i = 1; i < Pages; i++)
        {
            PVOID Page = (PUCHAR)Buffer->VirtualAddress + i * PAGE_SIZE;
            ULONGLONG PagePte = ReadPte(Page);

            ok_dbg((PagePte & KMT_PTE_CACHE_BITS) == ExpectedCache,
                   "CacheEnabled %d: page %lu at %p has PTE %I64x: %s, expected %s\n",
                   CacheEnabled, i, Page, PagePte, CacheTypeOf(PagePte & KMT_PTE_CACHE_BITS),
                   CacheTypeOf(ExpectedCache));
            ok_dbg(PteFrame(PagePte) == PteFrame(Pte) + i,
                   "CacheEnabled %d: page %lu at %p holds frame %I64x, page 0 holds %I64x: not contiguous\n",
                   CacheEnabled, i, Page, PteFrame(PagePte), PteFrame(Pte));
        }
        Buffer->FirstPte = Pte;
    }
#else
    trace("CacheEnabled %d, %lu pages: buffer %p, logical address %I64x (no page table check on this architecture)\n",
          CacheEnabled, Pages, Buffer->VirtualAddress, Buffer->LogicalAddress.QuadPart);
#endif

    Data = Buffer->VirtualAddress;
    for (i = 0; i < Count; i++)
        Data[i] = Pattern(i, CacheEnabled);
    for (i = 0; i < Count; i++)
    {
        if (Data[i] != Pattern(i, CacheEnabled))
            break;
    }
    ok_dbg(i == Count, "CacheEnabled %d: the buffer does not read back what was written at index %lu\n",
           CacheEnabled, i);

    return TRUE;
}

static
VOID
FreeAndCheck(
    _In_ PDMA_ADAPTER Adapter,
    _In_ BOOLEAN CacheEnabled,
    _In_ ULONG Pages,
    _In_ PCOMMON_BUFFER Buffer)
{
    Adapter->DmaOperations->FreeCommonBuffer(Adapter, Pages * PAGE_SIZE, Buffer->LogicalAddress,
                                             Buffer->VirtualAddress, CacheEnabled);
#if KMT_PTE_CHECKS
    {
        ULONGLONG Pte = ReadPte(Buffer->VirtualAddress);
        trace_dbg("CacheEnabled %d: FreeCommonBuffer of %p done, PTE now %I64x\n", CacheEnabled,
                  Buffer->VirtualAddress, Pte);
        ok_dbg((Pte & KMT_PTE_VALID) == 0, "CacheEnabled %d: PTE %I64x of the freed buffer %p is still valid\n",
               CacheEnabled, Pte, Buffer->VirtualAddress);
    }
#else
    trace("CacheEnabled %d: FreeCommonBuffer of %p done\n", CacheEnabled, Buffer->VirtualAddress);
#endif
}

START_TEST(HalCommonBufferCache)
{
    PZZWSTR List = NULL;
    UNICODE_STRING Name;
    PFILE_OBJECT FileObject = NULL;
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT Pdo = NULL;
    DEVICE_DESCRIPTION Description;
    PDMA_ADAPTER Adapter;
    COMMON_BUFFER Cached, NonCached, NonCachedLarge, NonCached2;
    ULONG MapRegisters = 0;
    NTSTATUS Status;

    Status = IoGetDeviceInterfaces(&UsbHostControllerInterface, NULL, 0, &List);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && List && *List)
    {
        RtlInitUnicodeString(&Name, List);
        Status = IoGetDeviceObjectPointer(&Name, FILE_READ_ATTRIBUTES, &FileObject, &DeviceObject);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Pdo = IoGetDeviceAttachmentBaseRef(DeviceObject);
            ok(Pdo != NULL, "No physical device object under %wZ\n", &Name);
            if (!Pdo)
                ObDereferenceObject(FileObject);
        }
    }
    else
    {
        trace_dbg("no USB host controller interface: the adapter is asked for without a device object\n");
    }
    if (List)
        ExFreePool(List);

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Version = DEVICE_DESCRIPTION_VERSION;
    Description.Master = TRUE;
    Description.ScatterGather = TRUE;
    Description.Dma64BitAddresses = TRUE;
    Description.InterfaceType = PCIBus;
    Description.MaximumLength = MAXULONG;
    Adapter = IoGetDmaAdapter(Pdo, &Description, &MapRegisters);
    ok_dbg(Adapter != NULL, "IoGetDmaAdapter failed with device object %p\n", Pdo);
    if (Adapter)
    {
        trace_dbg("adapter %p, %lu map registers, device object %p\n", Adapter, MapRegisters, Pdo);

        if (AllocateAndCheck(Adapter, TRUE, 1, &Cached))
            FreeAndCheck(Adapter, TRUE, 1, &Cached);

        if (AllocateAndCheck(Adapter, FALSE, 1, &NonCached))
            FreeAndCheck(Adapter, FALSE, 1, &NonCached);

        if (AllocateAndCheck(Adapter, FALSE, 2, &NonCachedLarge))
            FreeAndCheck(Adapter, FALSE, 2, &NonCachedLarge);

        if (AllocateAndCheck(Adapter, FALSE, 1, &NonCached))
        {
            if (AllocateAndCheck(Adapter, FALSE, 1, &NonCached2))
            {
                PULONG First = NonCached.VirtualAddress;
                PULONG Second = NonCached2.VirtualAddress;

                ok_dbg(NonCached.VirtualAddress != NonCached2.VirtualAddress,
                       "the second non-cached buffer %p is the first one %p\n",
                       NonCached2.VirtualAddress, NonCached.VirtualAddress);
                ok_dbg(NonCached.LogicalAddress.QuadPart != NonCached2.LogicalAddress.QuadPart,
                       "the second non-cached buffer has the first one's logical address %I64x\n",
                       NonCached.LogicalAddress.QuadPart);
#if KMT_PTE_CHECKS
                ok_dbg(PteFrame(NonCached.FirstPte) != PteFrame(NonCached2.FirstPte),
                       "the second non-cached buffer aliases the first one's frame %I64x\n",
                       PteFrame(NonCached.FirstPte));
#endif
                First[0] = 0x13572468u;
                Second[0] = 0x8ACE0BDFu;
                ok_dbg(First[0] == 0x13572468u, "the second non-cached buffer overwrote the first one's page: %08lx\n",
                       First[0]);
                ok_dbg(Second[0] == 0x8ACE0BDFu, "the first non-cached buffer overwrote the second one's page: %08lx\n",
                       Second[0]);

                FreeAndCheck(Adapter, FALSE, 1, &NonCached2);
            }
            FreeAndCheck(Adapter, FALSE, 1, &NonCached);
        }

        Adapter->DmaOperations->PutDmaAdapter(Adapter);
        trace("PutDmaAdapter done\n");
    }
    if (Pdo)
    {
        ObDereferenceObject(Pdo);
        ObDereferenceObject(FileObject);
    }
}
