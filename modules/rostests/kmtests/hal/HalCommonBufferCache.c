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

/* What the adapter is expected to map: one line each, so the expectation can follow a
 * measured run on Windows */
#define KMT_EXPECT_CACHED    KMT_PTE_WRITEBACK
#define KMT_EXPECT_NONCACHED KMT_PTE_NONCACHED

#if defined(_M_AMD64)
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
    ULONG FirstShift;
} COMMON_BUFFER, *PCOMMON_BUFFER;

#if KMT_PTE_CHECKS
#if defined(_M_AMD64)
/* The entry that maps Address and the shift it sits at (PAGE_SHIFT for a 4 KB page, 21 for a
 * 2 MB page, 30 for a 1 GB page), read by walking the current page tables from CR3: Windows
 * places the self-map anywhere, so no fixed address is used, and MmCopyMemory reads the table
 * pages without mapping them, as ntos_mm/MmMdl.c does. FALSE when a table page cannot be read */
static
BOOLEAN
ReadPte(
    PVOID Address,
    PULONGLONG Pte,
    PULONG Shift)
{
    const ULONGLONG AddressMask = 0x000FFFFFFFFFF000ULL;
    MM_COPY_ADDRESS Source;
    ULONGLONG Entry = __readcr3();
    SIZE_T BytesCopied;
    NTSTATUS Status;
    ULONG Level = (__readcr4() & (1UL << 12)) ? 48 : 39;

    *Pte = 0;
    *Shift = Level;
    for (;; Level -= 9)
    {
        Source.PhysicalAddress.QuadPart = (Entry & AddressMask) +
            (((ULONG_PTR)Address >> Level) & 0x1ff) * sizeof(Entry);
        Status = MmCopyMemory(&Entry, Source, sizeof(Entry), MM_COPY_MEMORY_PHYSICAL, &BytesCopied);
        if (!NT_SUCCESS(Status) || BytesCopied != sizeof(Entry))
            return FALSE;
        *Pte = Entry;
        *Shift = Level;
        if (!(Entry & 1))
            break;
        if (Level == PAGE_SHIFT || ((Level == 30 || Level == 21) && (Entry & 0x80)))
            break;
    }
    return TRUE;
}

static
ULONGLONG
PteFrame(ULONGLONG Pte, ULONG Shift)
{
    return (Pte & 0x000FFFFFFFFFF000ULL & ~((1ULL << Shift) - 1)) >> PAGE_SHIFT;
}
#else
static
BOOLEAN
ReadPte(
    PVOID Address,
    PULONGLONG Pte,
    PULONG Shift)
{
    ULONG Offset = (ULONG)Address >> PAGE_SHIFT;

    *Pte = 0;
    *Shift = PAGE_SHIFT;
    if (ExIsProcessorFeaturePresent(PF_PAE_ENABLED))
        *Pte = *(PULONGLONG)(KMT_PTE_BASE + (Offset << 3));
    else
        *Pte = *(PULONG)(KMT_PTE_BASE + (Offset << 2));
    return TRUE;
}

static
ULONGLONG
PteFrame(ULONGLONG Pte, ULONG Shift)
{
    UNREFERENCED_PARAMETER(Shift);
    if (ExIsProcessorFeaturePresent(PF_PAE_ENABLED))
        return (Pte >> PAGE_SHIFT) & 0xFFFFFFULL;
    return (Pte >> PAGE_SHIFT) & 0xFFFFFULL;
}
#endif

/* The cache bits of the entry, the PAT bit moved to bit 7 where a 4 KB entry keeps it */
static
ULONGLONG
PteCacheBits(ULONGLONG Pte, ULONG Shift)
{
    ULONGLONG PatBit = Shift == PAGE_SHIFT ? KMT_PTE_PAT : (1ULL << 12);
    return (Pte & (KMT_PTE_PWT | KMT_PTE_PCD)) | ((Pte & PatBit) ? KMT_PTE_PAT : 0);
}

/* The memory type the entry's PAT index selects in IA32_PAT */
static
PCSTR
PteMemoryType(ULONGLONG Pte, ULONG Shift)
{
    ULONG PatBit = Shift == PAGE_SHIFT ? 7 : 12;
    ULONG PatIndex = (ULONG)(((Pte >> 3) & 3) | (((Pte >> PatBit) & 1) << 2));
    UCHAR Type = (UCHAR)((__readmsr(0x277) >> (PatIndex * 8)) & 0xff);

    switch (Type)
    {
        case 0: return "uncacheable";
        case 1: return "write-combining";
        case 2: return "uncacheable, minus";
        case 4: return "write-through";
        case 6: return "write-back";
        default: return "unknown";
    }
}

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
        ULONGLONG ExpectedCache = CacheEnabled ? KMT_EXPECT_CACHED : KMT_EXPECT_NONCACHED;
        ULONGLONG Pte = 0, Bits;
        PHYSICAL_ADDRESS Physical;
        ULONG Shift = PAGE_SHIFT;
        BOOLEAN Read;

        Read = ReadPte(Buffer->VirtualAddress, &Pte, &Shift);
        Physical = MmGetPhysicalAddress(Buffer->VirtualAddress);
        Bits = PteCacheBits(Pte, Shift);
        trace_dbg("CacheEnabled %d, %lu pages: buffer %p, logical address %I64x, MmGetPhysicalAddress %I64x\n",
                  CacheEnabled, Pages, Buffer->VirtualAddress, Buffer->LogicalAddress.QuadPart, Physical.QuadPart);
        if (Read)
        {
            trace_dbg("CacheEnabled %d: entry of %p %I64x at shift %lu: PWT %lu, PCD %lu, PAT %lu, %s, IA32_PAT type %s, frame %I64x\n",
                      CacheEnabled, Buffer->VirtualAddress, Pte, Shift,
                      (ULONG)((Bits & KMT_PTE_PWT) >> 3), (ULONG)((Bits & KMT_PTE_PCD) >> 4),
                      (ULONG)((Bits & KMT_PTE_PAT) >> 7),
                      CacheTypeOf(Bits), PteMemoryType(Pte, Shift), PteFrame(Pte, Shift));
        }
        ok_dbg(Read, "CacheEnabled %d: the page table entry of %p cannot be read\n",
               CacheEnabled, Buffer->VirtualAddress);
        if (!skip(Read, "CacheEnabled %d: no page table entry for %p, its cache type and frame are not checked\n",
                  CacheEnabled, Buffer->VirtualAddress))
        {
            ok_dbg((Pte & KMT_PTE_VALID) != 0, "CacheEnabled %d: PTE %I64x of %p is not valid\n",
                   CacheEnabled, Pte, Buffer->VirtualAddress);
            ok_dbg(Bits == ExpectedCache,
                   "CacheEnabled %d: PTE %I64x maps the buffer %s, expected %s\n",
                   CacheEnabled, Pte, CacheTypeOf(Bits), CacheTypeOf(ExpectedCache));
            ok_dbg(PteFrame(Pte, Shift) == (ULONGLONG)(Buffer->LogicalAddress.QuadPart >> PAGE_SHIFT),
                   "CacheEnabled %d: PTE %I64x holds frame %I64x, but the logical address the caller got is %I64x\n",
                   CacheEnabled, Pte, PteFrame(Pte, Shift), Buffer->LogicalAddress.QuadPart);
        }
        ok_dbg(Physical.QuadPart == Buffer->LogicalAddress.QuadPart,
               "CacheEnabled %d: MmGetPhysicalAddress(%p) is %I64x, but the logical address the caller got is %I64x\n",
               CacheEnabled, Buffer->VirtualAddress, Physical.QuadPart, Buffer->LogicalAddress.QuadPart);
        ok_dbg(Buffer->LogicalAddress.QuadPart != 0, "CacheEnabled %d: the logical address is 0\n", CacheEnabled);

        for (i = 1; i < Pages; i++)
        {
            PVOID Page = (PUCHAR)Buffer->VirtualAddress + i * PAGE_SIZE;
            ULONGLONG PagePte = 0;
            ULONG PageShift = PAGE_SHIFT;

            Read = ReadPte(Page, &PagePte, &PageShift);
            ok_dbg(Read, "CacheEnabled %d: the page table entry of page %lu at %p cannot be read\n",
                   CacheEnabled, i, Page);
            if (skip(Read, "CacheEnabled %d: no page table entry for page %lu at %p, its cache type and frame are not checked\n",
                     CacheEnabled, i, Page))
            {
                continue;
            }
            Bits = PteCacheBits(PagePte, PageShift);
            trace_dbg("CacheEnabled %d: entry of page %lu at %p %I64x at shift %lu: PWT %lu, PCD %lu, PAT %lu, %s, IA32_PAT type %s, frame %I64x\n",
                      CacheEnabled, i, Page, PagePte, PageShift,
                      (ULONG)((Bits & KMT_PTE_PWT) >> 3), (ULONG)((Bits & KMT_PTE_PCD) >> 4),
                      (ULONG)((Bits & KMT_PTE_PAT) >> 7),
                      CacheTypeOf(Bits), PteMemoryType(PagePte, PageShift), PteFrame(PagePte, PageShift));
            ok_dbg(Bits == ExpectedCache,
                   "CacheEnabled %d: page %lu at %p has PTE %I64x: %s, expected %s\n",
                   CacheEnabled, i, Page, PagePte, CacheTypeOf(Bits),
                   CacheTypeOf(ExpectedCache));
            ok_dbg(PteFrame(PagePte, PageShift) == PteFrame(Pte, Shift) + i,
                   "CacheEnabled %d: page %lu at %p holds frame %I64x, page 0 holds %I64x: not contiguous\n",
                   CacheEnabled, i, Page, PteFrame(PagePte, PageShift), PteFrame(Pte, Shift));
        }
        Buffer->FirstPte = Pte;
        Buffer->FirstShift = Shift;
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
        ULONGLONG Pte = 0;
        ULONG Shift = PAGE_SHIFT;

        if (ReadPte(Buffer->VirtualAddress, &Pte, &Shift))
        {
            trace_dbg("CacheEnabled %d: FreeCommonBuffer of %p done, entry now %I64x at shift %lu\n", CacheEnabled,
                      Buffer->VirtualAddress, Pte, Shift);
            ok_dbg((Pte & KMT_PTE_VALID) == 0, "CacheEnabled %d: PTE %I64x of the freed buffer %p is still valid\n",
                   CacheEnabled, Pte, Buffer->VirtualAddress);
        }
        else
        {
            ok_dbg(FALSE, "CacheEnabled %d: the page table entry of the freed buffer %p cannot be read\n",
                   CacheEnabled, Buffer->VirtualAddress);
        }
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
                ok_dbg(PteFrame(NonCached.FirstPte, NonCached.FirstShift) != PteFrame(NonCached2.FirstPte, NonCached2.FirstShift),
                       "the second non-cached buffer aliases the first one's frame %I64x\n",
                       PteFrame(NonCached.FirstPte, NonCached.FirstShift));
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
