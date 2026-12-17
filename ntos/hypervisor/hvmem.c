/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Guest physical memory of a virtual machine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"
#include "amd64/hvslat.h"
#include <libernt/hvpci.h>

#define HV_CONTIGUOUS_ATTEMPTS 8

static
PHV_GPA_RANGE
HvpFindRange(
    _In_ struct vm *vm,
    _In_ ULONG64 Gpa)
{
    ULONG Low = 0, High = vm->RangeCount;

    while (Low < High)
    {
        ULONG Middle = (Low + High) / 2;
        PHV_GPA_RANGE Range = vm->Ranges[Middle];

        if (Gpa < Range->Gpa)
            High = Middle;
        else if (Gpa - Range->Gpa >= Range->Size)
            Low = Middle + 1;
        else
            return Range;
    }
    return NULL;
}

bool
HvpGpaIsMapped(
    struct vm *vm,
    uint64_t gpa)
{
    KIRQL OldIrql;
    bool Found;

    OldIrql = ExAcquireSpinLockShared(&vm->RangeLock);
    Found = HvpFindRange(vm, gpa) != NULL;
    ExReleaseSpinLockShared(&vm->RangeLock, OldIrql);
    return Found;
}

NTSTATUS
HvpInitializeGuestMemory(
    struct vm *vm)
{
    ExInitializePushLock(&vm->MapLock);
    ExInitializePushLock(&vm->PciLock);
    InitializeListHead(&vm->PciDevices);
    vm->RangeLock = 0;
    vm->Process = PsGetCurrentProcess();
    ObReferenceObject(vm->Process);
    vm->pmap.pm_eptgen = 1;
    vm->pmap.pm_pmltop = ExAllocatePoolWithTag(NonPagedPoolNx, PAGE_SIZE, HV_SLAT_TAG);
    if (vm->pmap.pm_pmltop == NULL)
    {
        ObDereferenceObject(vm->Process);
        vm->Process = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(vm->pmap.pm_pmltop, PAGE_SIZE);
    return STATUS_SUCCESS;
}

static
ULONG_PTR
NTAPI
HvpFlushWorker(
    _In_ ULONG_PTR Argument)
{
    UNREFERENCED_PARAMETER(Argument);
    return 0;
}

/*
 * A processor reads pm_eptgen with interrupts disabled right before it enters the guest, so
 * after the generic call every processor has left the guest and flushes before it enters again.
 */
void
HvpFlushGuestMappings(
    struct vm *vm)
{
    InterlockedIncrement64(&vm->pmap.pm_eptgen);
    if (!CPU_EMPTY(&vm->pmap.pm_active))
        KeIpiGenericCall(HvpFlushWorker, 0);
}

/* Lets the devices of the virtual machine reach a chunk of its memory */
static
NTSTATUS
HvpMapChunkForDevices(
    _In_ struct vm *vm,
    _In_ PHV_GPA_RANGE Range,
    _In_ ULONG64 Gpa,
    _In_ PMDL Mdl)
{
    IOMMU_MAP_PHYSICAL_ADDRESS Pages;
    IOMMU_DMA_LOGICAL_ADDRESS Address = Gpa, Mapped;
    ULONG Access = IOMMU_ACCESS_READ;

    if (vm->DmaDomain == NULL)
        return STATUS_SUCCESS;
    if (Range->Access & HV_ACCESS_WRITE)
        Access |= IOMMU_ACCESS_WRITE;
    Pages.MapType = MapPhysicalAddressTypeMdl;
    Pages.Mdl.Mdl = Mdl;
    return vm->Iommu.V2.MapLogicalRangeEx(vm->DmaDomain, Access, &Pages, &Address, NULL, NULL, &Mapped);
}

static
ULONG64
HvpChunkGpa(
    _In_ PHV_GPA_RANGE Range,
    _In_ ULONG Index)
{
    return max(((Range->Gpa >> HV_LARGE_PAGE_SHIFT) + Index) << HV_LARGE_PAGE_SHIFT, Range->Gpa);
}

static
VOID
HvpReleaseChunk(
    _In_ struct vm *vm,
    _In_ PMDL Mdl)
{
    vm->LockedPages -= ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), MmGetMdlByteCount(Mdl));
    MmUnlockPages(Mdl);
    IoFreeMdl(Mdl);
}

static
VOID
HvpFreeRange(
    _In_ struct vm *vm,
    _In_ PHV_GPA_RANGE Range)
{
    ULONG Index;

    if (Range->ChunkCount != 0 && vm->DmaDomain != NULL)
    {
        NTSTATUS Status = vm->Iommu.V2.UnmapLogicalRange(vm->DmaDomain, Range->Gpa, Range->Size >> PAGE_SHIFT);

        ASSERT(NT_SUCCESS(Status));
    }
    for (Index = 0; Index < Range->ChunkCount; Index++)
    {
        if (Range->Chunks[Index] != NULL)
            HvpReleaseChunk(vm, Range->Chunks[Index]);
    }
    ExFreePoolWithTag(Range, HV_SLAT_TAG);
}

void
HvpFreeGuestMemory(
    struct vm *vm)
{
    ULONG Index;

    if (vm->pmap.pm_pmltop == NULL)
        return;

    ASSERT(CPU_EMPTY(&vm->pmap.pm_active));
    HvpSlatFree(&vm->pmap);
    for (Index = 0; Index < vm->RangeCount; Index++)
        HvpFreeRange(vm, vm->Ranges[Index]);
    vm->RangeCount = 0;
    ASSERT(vm->LockedPages == 0);
    if (vm->DmaDomain != NULL)
    {
        vm->Iommu.V2.DeleteDomain(vm->DmaDomain);
        vm->DmaDomain = NULL;
    }
    ObDereferenceObject(vm->Process);
    vm->Process = NULL;
}

static
NTSTATUS
HvpInsertRange(
    _In_ struct vm *vm,
    _In_ PHV_GPA_RANGE Range)
{
    ULONG Index;
    KIRQL OldIrql;

    if (vm->RangeCount == HV_MAXIMUM_RANGES)
        return STATUS_INSUFFICIENT_RESOURCES;

    for (Index = 0; Index < vm->RangeCount; Index++)
    {
        if (vm->Ranges[Index]->Gpa >= Range->Gpa)
            break;
    }
    if (Index != 0 && Range->Gpa - vm->Ranges[Index - 1]->Gpa < vm->Ranges[Index - 1]->Size)
        return STATUS_CONFLICTING_ADDRESSES;
    if (Index != vm->RangeCount && vm->Ranges[Index]->Gpa - Range->Gpa < Range->Size)
        return STATUS_CONFLICTING_ADDRESSES;

    OldIrql = ExAcquireSpinLockExclusive(&vm->RangeLock);
    RtlMoveMemory(&vm->Ranges[Index + 1],
                  &vm->Ranges[Index],
                  (vm->RangeCount - Index) * sizeof(vm->Ranges[0]));
    vm->Ranges[Index] = Range;
    vm->RangeCount++;
    ExReleaseSpinLockExclusive(&vm->RangeLock, OldIrql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
HvpCreateRange(
    _In_ struct vm *vm,
    _In_ ULONG_PTR Address,
    _In_ ULONG64 DeviceAddress,
    _In_ ULONG64 Gpa,
    _In_ ULONG64 Size,
    _In_ ULONG Access,
    _Out_ PHV_GPA_RANGE *OutRange)
{
    ULONG64 ChunkCount = 0;
    PHV_GPA_RANGE Range;
    NTSTATUS Status;

    if (Size == 0 || BYTE_OFFSET(Address | DeviceAddress | Gpa | Size) != 0)
        return STATUS_INVALID_PARAMETER;
    if (Gpa + Size < Gpa || Gpa + Size > HvpSlatAddressLimit())
        return STATUS_INVALID_PARAMETER;
    if ((Access & ~(HV_ACCESS_READ | HV_ACCESS_WRITE | HV_ACCESS_EXECUTE)) != 0 || (Access & HV_ACCESS_READ) == 0)
        return STATUS_INVALID_PARAMETER;

    if (DeviceAddress == 0)
        ChunkCount = ((Gpa + Size - 1) >> HV_LARGE_PAGE_SHIFT) - (Gpa >> HV_LARGE_PAGE_SHIFT) + 1;
    if (ChunkCount > MAXLONG / sizeof(PMDL))
        return STATUS_INVALID_PARAMETER;

    Range = ExAllocatePoolWithTag(NonPagedPoolNx,
                                  FIELD_OFFSET(HV_GPA_RANGE, Chunks) + (SIZE_T)ChunkCount * sizeof(PMDL),
                                  HV_SLAT_TAG);
    if (Range == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Range->Gpa = Gpa;
    Range->Size = Size;
    Range->Address = Address;
    Range->DeviceAddress = DeviceAddress;
    Range->Access = Access;
    Range->ChunkCount = (ULONG)ChunkCount;
    RtlZeroMemory(Range->Chunks, (SIZE_T)ChunkCount * sizeof(PMDL));

    Status = HvpInsertRange(vm, Range);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Range, HV_SLAT_TAG);
        return Status;
    }
    *OutRange = Range;
    return STATUS_SUCCESS;
}

static
VOID
HvpRemoveRange(
    _In_ struct vm *vm,
    _In_ PHV_GPA_RANGE Range)
{
    ULONG Index;
    KIRQL OldIrql;

    for (Index = 0; vm->Ranges[Index] != Range; Index++)
        ASSERT(Index + 1 < vm->RangeCount);

    OldIrql = ExAcquireSpinLockExclusive(&vm->RangeLock);
    vm->RangeCount--;
    RtlMoveMemory(&vm->Ranges[Index],
                  &vm->Ranges[Index + 1],
                  (vm->RangeCount - Index) * sizeof(vm->Ranges[0]));
    ExReleaseSpinLockExclusive(&vm->RangeLock, OldIrql);
}

NTSTATUS
HvpMapDeviceRange(
    struct vm *vm,
    ULONG64 DeviceAddress,
    ULONG64 Gpa,
    ULONG64 Size,
    ULONG Access)
{
    PHV_GPA_RANGE Range;
    NTSTATUS Status;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&vm->MapLock);
    Status = HvpCreateRange(vm, 0, DeviceAddress, Gpa, Size, Access, &Range);
    if (NT_SUCCESS(Status))
    {
        Status = HvpSlatMapDevice(&vm->pmap, Gpa, DeviceAddress, Size, Access);
        if (!NT_SUCCESS(Status))
        {
            HvpSlatUnmap(&vm->pmap, Gpa, Size);
            HvpRemoveRange(vm, Range);
            HvpFlushGuestMappings(vm);
            HvpFreeRange(vm, Range);
        }
    }
    ExReleasePushLockExclusive(&vm->MapLock);
    KeLeaveCriticalRegion();
    return Status;
}

static
VOID
HvpDropRange(
    _In_ struct vm *vm,
    _In_ PHV_GPA_RANGE Range)
{
    HvpRemoveRange(vm, Range);
    HvpSlatUnmap(&vm->pmap, Range->Gpa, Range->Size);
    HvpFlushGuestMappings(vm);
    HvpFreeRange(vm, Range);
}

/* Takes the memory of a device out of the guest before the device goes back */
void
HvpUnmapDeviceRanges(
    struct vm *vm,
    const HV_PCI_BAR *Bars,
    ULONG Count)
{
    PHV_GPA_RANGE Range;
    ULONG Index, Bar;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&vm->MapLock);
    for (Index = vm->RangeCount; Index != 0; Index--)
    {
        Range = vm->Ranges[Index - 1];
        if (Range->ChunkCount != 0)
            continue;
        for (Bar = 0; Bar < Count; Bar++)
        {
            if ((Bars[Bar].Flags & HV_PCI_BAR_IO) == 0 && Range->DeviceAddress - Bars[Bar].Address < Bars[Bar].Length)
            {
                HvpDropRange(vm, Range);
                break;
            }
        }
    }
    ExReleasePushLockExclusive(&vm->MapLock);
    KeLeaveCriticalRegion();
}

NTSTATUS
HvpUnmapGpaRange(
    struct vm *vm,
    ULONG64 Gpa,
    ULONG64 Size)
{
    ULONG64 End = Gpa + Size;
    PHV_GPA_RANGE Range;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    PAGED_CODE();

    if (Size == 0 || End < Gpa || BYTE_OFFSET(Gpa | Size) != 0)
        return STATUS_INVALID_PARAMETER;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&vm->MapLock);

    /* FIXME: part of a mapped range cannot be unmapped on its own; the request fails instead */
    for (Index = 0; Index < vm->RangeCount; Index++)
    {
        Range = vm->Ranges[Index];
        if (Range->Gpa >= End || Range->Gpa + Range->Size <= Gpa)
            continue;
        if (Range->Gpa < Gpa || Range->Gpa + Range->Size > End)
        {
            DPRINT1("Hypervisor: %I64x bytes at %I64x cut through a range of %I64x bytes at %I64x\n",
                    Size, Gpa, Range->Size, Range->Gpa);
            Status = STATUS_INVALID_PARAMETER;
            break;
        }
    }

    /* Nothing has to be mapped there at all */
    for (Index = vm->RangeCount; NT_SUCCESS(Status) && Index != 0; Index--)
    {
        Range = vm->Ranges[Index - 1];
        if (Range->Gpa >= Gpa && Range->Gpa < End)
            HvpDropRange(vm, Range);
    }

    ExReleasePushLockExclusive(&vm->MapLock);
    KeLeaveCriticalRegion();
    return Status;
}

static
NTSTATUS
HvpLockChunk(
    _In_ struct vm *vm,
    _In_ PHV_GPA_RANGE Range,
    _In_ ULONG Index)
{
    ULONG64 ChunkGpa = ((Range->Gpa >> HV_LARGE_PAGE_SHIFT) + Index) << HV_LARGE_PAGE_SHIFT;
    ULONG64 First = max(ChunkGpa, Range->Gpa);
    ULONG64 Last = min(ChunkGpa + HV_LARGE_PAGE_SIZE, Range->Gpa + Range->Size);
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL Mdl;

    /* Memory that nobody touched yet can come as one large page; looking for one is slow once they have run out */
    if (Last - First == HV_LARGE_PAGE_SIZE && vm->ContiguousFailures < HV_CONTIGUOUS_ATTEMPTS)
    {
        Status = MmPopulateContiguousUserPages((PVOID)(Range->Address + (ULONG_PTR)(First - Range->Gpa)),
                                               (ULONG)(HV_LARGE_PAGE_SIZE >> PAGE_SHIFT));
        if (Status == STATUS_INSUFFICIENT_RESOURCES)
            vm->ContiguousFailures++;
        Status = STATUS_SUCCESS;
    }

    Mdl = IoAllocateMdl((PVOID)(Range->Address + (ULONG_PTR)(First - Range->Gpa)),
                        (ULONG)(Last - First),
                        FALSE,
                        FALSE,
                        NULL);
    if (Mdl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, UserMode, (Range->Access & HV_ACCESS_WRITE) ? IoWriteAccess : IoReadAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(Mdl);
        return Status;
    }

    Status = HvpSlatMapPages(&vm->pmap, First, MmGetMdlPfnArray(Mdl), (ULONG)((Last - First) >> PAGE_SHIFT), Range->Access);
    if (NT_SUCCESS(Status))
        Status = HvpMapChunkForDevices(vm, Range, First, Mdl);
    if (!NT_SUCCESS(Status))
    {
        HvpSlatUnmap(&vm->pmap, First, Last - First);
        HvpFlushGuestMappings(vm);
        MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
        return Status;
    }

    vm->LockedPages += (Last - First) >> PAGE_SHIFT;
    Range->Chunks[Index] = Mdl;
    return STATUS_SUCCESS;
}

/* Devices do not fault, so everything they may touch is locked before they can */
static
NTSTATUS
HvpLockRange(
    _In_ struct vm *vm,
    _In_ PHV_GPA_RANGE Range)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    for (Index = 0; NT_SUCCESS(Status) && Index < Range->ChunkCount; Index++)
    {
        if (Range->Chunks[Index] == NULL)
            Status = HvpLockChunk(vm, Range, Index);
    }
    return Status;
}

NTSTATUS
HvpAttachGuestMemory(
    struct vm *vm)
{
    IOMMU_DMA_DOMAIN_CREATION_FLAGS Flags = { 0 };
    PIOMMU_DMA_DOMAIN Domain;
    ULONG Index, Chunk;
    NTSTATUS Status;

    PAGED_CODE();

    if (vm->DmaDomain != NULL)
        return STATUS_SUCCESS;

    Status = IoGetIommuInterfaceEx(DMA_IOMMU_INTERFACE_EX_VERSION_2, 0, &vm->Iommu);
    if (NT_SUCCESS(Status))
        Status = vm->Iommu.V2.CreateDomainEx(DomainTypeTranslate, Flags, NULL, NULL, &Domain);
    if (!NT_SUCCESS(Status))
        return Status;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&vm->MapLock);
    vm->DmaDomain = Domain;
    for (Index = 0; NT_SUCCESS(Status) && Index < vm->RangeCount; Index++)
    {
        PHV_GPA_RANGE Range = vm->Ranges[Index];

        for (Chunk = 0; NT_SUCCESS(Status) && Chunk < Range->ChunkCount; Chunk++)
        {
            if (Range->Chunks[Chunk] != NULL)
                Status = HvpMapChunkForDevices(vm, Range, HvpChunkGpa(Range, Chunk), Range->Chunks[Chunk]);
        }
        if (NT_SUCCESS(Status))
            Status = HvpLockRange(vm, Range);
    }
    if (!NT_SUCCESS(Status))
        vm->DmaDomain = NULL;
    ExReleasePushLockExclusive(&vm->MapLock);
    KeLeaveCriticalRegion();
    if (!NT_SUCCESS(Status))
        vm->Iommu.V2.DeleteDomain(Domain);
    return Status;
}

NTSTATUS
HvpMapGpaRange(
    struct vm *vm,
    ULONG_PTR Address,
    ULONG64 Gpa,
    ULONG64 Size,
    ULONG Access)
{
    PHV_GPA_RANGE Range;
    ULONG64 Physical;
    NTSTATUS Status;
    BOOLEAN Device;

    PAGED_CODE();

    if (PsGetCurrentProcess() != vm->Process)
        return STATUS_ACCESS_DENIED;
    if (Address + Size < Address || Address + Size > (ULONG_PTR)MmHighestUserAddress)
        return STATUS_INVALID_PARAMETER;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&vm->PciLock);
    Device = HvpPciTranslateView(vm, Address, Size, &Physical);
    if (Device)
        Status = HvpMapDeviceRange(vm, Physical, Gpa, Size, Access & ~HV_ACCESS_EXECUTE);
    ExReleasePushLockShared(&vm->PciLock);
    if (!Device)
    {
        ExAcquirePushLockExclusive(&vm->MapLock);
        Status = HvpCreateRange(vm, Address, 0, Gpa, Size, Access, &Range);
        if (NT_SUCCESS(Status) && vm->DmaDomain != NULL)
        {
            Status = HvpLockRange(vm, Range);
            if (!NT_SUCCESS(Status))
                HvpDropRange(vm, Range);
        }
        ExReleasePushLockExclusive(&vm->MapLock);
    }
    KeLeaveCriticalRegion();
    return Status;
}

/*
 * Returns STATUS_ACCESS_DENIED when the guest may not make this access, and STATUS_NOT_FOUND when
 * nothing is mapped there; both are for the owner of the virtual machine to handle.
 */
NTSTATUS
HvpResolveGuestFault(
    struct vm *vm,
    ULONG64 Gpa,
    ULONG Access)
{
    PHV_GPA_RANGE Range;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    if (PsGetCurrentProcess() != vm->Process)
        return STATUS_ACCESS_DENIED;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&vm->MapLock);
    Range = HvpFindRange(vm, Gpa);
    if (Range == NULL)
        Status = STATUS_NOT_FOUND;
    else if ((Access & ~Range->Access) != 0)
        Status = STATUS_ACCESS_DENIED;
    else if (Range->ChunkCount == 0)
        Status = STATUS_SUCCESS;
    else
    {
        Index = (ULONG)((Gpa >> HV_LARGE_PAGE_SHIFT) - (Range->Gpa >> HV_LARGE_PAGE_SHIFT));
        ASSERT(Index < Range->ChunkCount);
        Status = Range->Chunks[Index] != NULL ? STATUS_SUCCESS : HvpLockChunk(vm, Range, Index);
    }
    ExReleasePushLockExclusive(&vm->MapLock);
    KeLeaveCriticalRegion();
    return Status;
}

/* The chunk stays locked, and its system mapping valid, until its range is unmapped */
void *
vm_gpa_hold(
    struct vcpu *vcpu,
    uint64_t gpa,
    size_t len,
    int prot,
    void **cookie)
{
    struct vm *vm = vcpu->vm;
    PHV_GPA_RANGE Range;
    PCHAR Base = NULL;
    ULONG64 First;
    PMDL Mdl;

    *cookie = NULL;
    if (len == 0 || BYTE_OFFSET(gpa) + len > PAGE_SIZE)
        return NULL;
    if (!NT_SUCCESS(HvpResolveGuestFault(vm, gpa, HV_ACCESS_READ)))
        return NULL;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&vm->MapLock);
    Range = HvpFindRange(vm, gpa);
    if (Range != NULL && Range->ChunkCount != 0 && ((prot & VM_PROT_WRITE) == 0 || (Range->Access & HV_ACCESS_WRITE)))
    {
        Mdl = Range->Chunks[(gpa >> HV_LARGE_PAGE_SHIFT) - (Range->Gpa >> HV_LARGE_PAGE_SHIFT)];
        if (Mdl != NULL)
            Base = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute);
        if (Base != NULL)
        {
            First = max((gpa >> HV_LARGE_PAGE_SHIFT) << HV_LARGE_PAGE_SHIFT, Range->Gpa);
            Base += gpa - First;
        }
    }
    if (Base == NULL)
    {
        ExReleasePushLockShared(&vm->MapLock);
        KeLeaveCriticalRegion();
        return NULL;
    }
    *cookie = vm;
    return Base;
}

void
vm_gpa_release(
    void *cookie)
{
    struct vm *vm = cookie;

    if (vm == NULL)
        return;
    ExReleasePushLockShared(&vm->MapLock);
    KeLeaveCriticalRegion();
}

int
vm_map_mmio(
    struct vm *vm,
    uint64_t gpa,
    size_t len,
    uint64_t hpa)
{
    return NT_SUCCESS(HvpSlatMapDevice(&vm->pmap, gpa, hpa, len, HV_ACCESS_READ | HV_ACCESS_WRITE)) ? 0 : ENOMEM;
}

int
vm_unmap_mmio(
    struct vm *vm,
    uint64_t gpa,
    size_t len)
{
    HvpSlatUnmap(&vm->pmap, gpa, len);
    return 0;
}
