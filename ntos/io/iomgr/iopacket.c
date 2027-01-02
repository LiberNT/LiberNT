/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Where an I/O request packet comes from and how it is given back
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

GENERAL_LOOKASIDE IoSmallIrpLookaside;
GENERAL_LOOKASIDE IoLargeIrpLookaside;
GENERAL_LOOKASIDE IoCompletionPacketLookaside;
GENERAL_LOOKASIDE IopMdlLookasideList;

RESERVE_IRP_ALLOCATOR IopReserveIrpAllocator;

ULONG IoPageReadIrpAllocationFailure = 0;
ULONG IoPageReadNonPagefileIrpAllocationFailure = 0;

/* PRIVATE FUNCTIONS **********************************************************/

static
PIRP
IopAllocateIrpFromLookaside(
    _In_ CCHAR StackSize,
    _Out_ PUCHAR AllocationFlags)
{
    PGENERAL_LOOKASIDE Lookaside;
    PVOID Entry;
    USHORT Size;

    if (StackSize <= 1)
    {
        Lookaside = &IoSmallIrpLookaside;
        Size = IoSizeOfIrp(1);
    }
    else
    {
        Lookaside = &IoLargeIrpLookaside;
        Size = IoSizeOfIrp(IOP_FIXED_STACK_SIZE);
    }

    InterlockedIncrement((PLONG)&Lookaside->TotalAllocates);
    Entry = InterlockedPopEntrySList(&Lookaside->ListHead);

    if (Entry == NULL)
    {
        InterlockedIncrement((PLONG)&Lookaside->AllocateMisses);
        Entry = ExAllocatePoolWithTag(Lookaside->Type, Size, TAG_IRP);
        if (Entry == NULL) return NULL;
        *AllocationFlags = IRP_ALLOCATED_FIXED_SIZE;
        return (PIRP)Entry;
    }

    *AllocationFlags = IRP_ALLOCATED_FIXED_SIZE | IRP_LOOKASIDE_ALLOCATION;
    return (PIRP)Entry;
}

static
VOID
IopFreeIrpToLookaside(
    _In_ PIRP Irp)
{
    PGENERAL_LOOKASIDE Lookaside;

    Lookaside = (Irp->StackCount <= 1) ? &IoSmallIrpLookaside
                                       : &IoLargeIrpLookaside;

    InterlockedIncrement((PLONG)&Lookaside->TotalFrees);

    if (ExQueryDepthSList(&Lookaside->ListHead) >= Lookaside->Depth)
    {
        InterlockedIncrement((PLONG)&Lookaside->FreeMisses);
        ExFreePoolWithTag(Irp, TAG_IRP);
        return;
    }

    InterlockedPushEntrySList(&Lookaside->ListHead, (PSLIST_ENTRY)Irp);
}

PIOP_IRP_EXTENSION
IopGetIrpExtension(
    _In_ PIRP Irp,
    _In_ BOOLEAN Allocate)
{
    PIOP_IRP_EXTENSION Extension;

    Extension = Irp->Tail.Overlay.IrpExtension;
    if (Extension != NULL || !Allocate) return Extension;

    Extension = ExAllocatePoolZero(NonPagedPool,
                                   sizeof(IOP_IRP_EXTENSION),
                                   TAG_IRP_EXTENSION);
    if (Extension == NULL) return NULL;

    Extension->Allocated = TRUE;
    Irp->Tail.Overlay.IrpExtension = Extension;

    return Extension;
}

VOID
NTAPI
IopFreeIrpExtension(
    _Inout_ PIRP Irp)
{
    PIOP_IRP_EXTENSION Extension = Irp->Tail.Overlay.IrpExtension;

    if (Extension == NULL) return;

    Irp->Tail.Overlay.IrpExtension = NULL;

    if (Extension->Allocated)
    {
        ExFreePoolWithTag(Extension, TAG_IRP_EXTENSION);
    }
}

/* PUBLIC FUNCTIONS ***********************************************************/

VOID
NTAPI
IoInitializeIrp(
    _Inout_ PIRP Irp,
    _In_ USHORT PacketSize,
    _In_ CCHAR StackSize)
{
    ASSERT(Irp != NULL);
    ASSERT(StackSize >= 0);

    RtlZeroMemory(Irp, PacketSize);
    InitializeListHead(&Irp->ThreadListEntry);

    /* The locations follow the packet, and a new packet stands one past the last of them */
    Irp->Tail.Overlay.CurrentStackLocation = (PIO_STACK_LOCATION)(Irp + 1) + StackSize;
    Irp->CurrentLocation = StackSize + 1;
    Irp->StackCount = StackSize;

    Irp->ApcEnvironment = KeGetCurrentThread()->ApcStateIndex;
    Irp->Size = PacketSize;
    Irp->Type = IO_TYPE_IRP;
}

PIRP
NTAPI
IoAllocateIrp(
    _In_ CCHAR StackSize,
    _In_ BOOLEAN ChargeQuota)
{
    UCHAR AllocationFlags = 0;
    USHORT PacketSize;
    PIRP Irp;

    if (StackSize < 0) return NULL;

    if (StackSize <= IOP_FIXED_STACK_SIZE && !ChargeQuota)
    {
        Irp = IopAllocateIrpFromLookaside(StackSize, &AllocationFlags);
        if (Irp != NULL)
        {
            PacketSize = (StackSize <= 1) ? IoSizeOfIrp(1)
                                          : IoSizeOfIrp(IOP_FIXED_STACK_SIZE);
            IoInitializeIrp(Irp, PacketSize, StackSize);
            Irp->AllocationFlags = AllocationFlags;
            return Irp;
        }

        return NULL;
    }

    PacketSize = IoSizeOfIrp(StackSize);

    /* A packet charged to its caller comes from the pool, but in the same two sizes as any other */
    if (StackSize <= IOP_FIXED_STACK_SIZE)
    {
        PacketSize = (StackSize <= 1) ? IoSizeOfIrp(1)
                                      : IoSizeOfIrp(IOP_FIXED_STACK_SIZE);
        AllocationFlags = IRP_ALLOCATED_FIXED_SIZE;
    }

    if (ChargeQuota)
    {
        Irp = ExAllocatePoolWithQuotaTag(NonPagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE,
                                         PacketSize,
                                         TAG_IRP);
        if (Irp == NULL) return NULL;
        AllocationFlags |= IRP_QUOTA_CHARGED;
    }
    else
    {
        Irp = ExAllocatePoolWithTag(NonPagedPool, PacketSize, TAG_IRP);
        if (Irp == NULL) return NULL;
    }

    IoInitializeIrp(Irp, PacketSize, StackSize);
    Irp->AllocationFlags = AllocationFlags;

    return Irp;
}

PIRP
NTAPI
IoAllocateIrpEx(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ CCHAR StackSize,
    _In_ BOOLEAN ChargeQuota)
{
    PIRP Irp = IoAllocateIrp(StackSize, ChargeQuota);

    if (Irp == NULL || DeviceObject != DEVICE_WITH_IRP_EXTENSION) return Irp;

    if (IopGetIrpExtension(Irp, TRUE) == NULL)
    {
        IoFreeIrp(Irp);
        return NULL;
    }

    ASSERT(Irp->Tail.Overlay.IrpExtension != NULL);
    return Irp;
}

VOID
NTAPI
IoFreeIrp(
    _In_ PIRP Irp)
{
    ASSERT(Irp != NULL);
    ASSERT(Irp->Type == IO_TYPE_IRP);
    ASSERT(IsListEmpty(&Irp->ThreadListEntry));
    ASSERT(Irp->CurrentLocation >= Irp->StackCount);

    if (Irp->Tail.Overlay.IrpExtension != NULL) IopFreeIrpExtension(Irp);

    if (Irp == IopReserveIrpAllocator.ReserveIrp)
    {
        IopFreeReserveIrp(IO_NO_INCREMENT);
        return;
    }

    if ((Irp->AllocationFlags & (IRP_ALLOCATED_FIXED_SIZE | IRP_QUOTA_CHARGED)) == IRP_ALLOCATED_FIXED_SIZE)
    {
        IopFreeIrpToLookaside(Irp);
        return;
    }

    if (Irp->AllocationFlags & IRP_QUOTA_CHARGED)
    {
        ExFreePoolWithTag(Irp, TAG_IRP);
        return;
    }

    ExFreePoolWithTag(Irp, TAG_IRP);
}

VOID
NTAPI
IoReuseIrp(
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    UCHAR AllocationFlags;
    USHORT PacketSize;
    CCHAR StackSize;
    PVOID Extension;

    ASSERT(Irp != NULL);
    ASSERT(Irp->Type == IO_TYPE_IRP);

    AllocationFlags = Irp->AllocationFlags;
    PacketSize = Irp->Size;
    StackSize = Irp->StackCount;
    Extension = Irp->Tail.Overlay.IrpExtension;

    IoInitializeIrp(Irp, PacketSize, StackSize);

    /* What the packet carries beside its stack goes on to its next use */
    Irp->Tail.Overlay.IrpExtension = Extension;
    Irp->AllocationFlags = AllocationFlags;
    Irp->IoStatus.Status = Status;
}

VOID
NTAPI
IoCleanupIrp(
    _Inout_ PIRP Irp)
{
    PMDL Mdl;

    if (Irp->Flags & IRP_DEALLOCATE_BUFFER)
    {
        ExFreePool(Irp->AssociatedIrp.SystemBuffer);
        Irp->AssociatedIrp.SystemBuffer = NULL;
        Irp->Flags &= ~IRP_DEALLOCATE_BUFFER;
    }

    while (Irp->MdlAddress != NULL)
    {
        Mdl = Irp->MdlAddress;
        Irp->MdlAddress = Mdl->Next;

        if (Mdl->MdlFlags & MDL_PAGES_LOCKED) MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }

    if (Irp->Tail.Overlay.AuxiliaryBuffer != NULL)
    {
        ExFreePool(Irp->Tail.Overlay.AuxiliaryBuffer);
        Irp->Tail.Overlay.AuxiliaryBuffer = NULL;
    }

    if (Irp->Tail.Overlay.IrpExtension != NULL) IopFreeIrpExtension(Irp);
}

VOID
NTAPI
IopCleanupIrp(
    _In_ PIRP Irp,
    _In_opt_ PFILE_OBJECT FileObject)
{
    IoCleanupIrp(Irp);

    if (FileObject != NULL) ObDereferenceObject(FileObject);

    IoFreeIrp(Irp);
}

PIRP
NTAPI
IoMakeAssociatedIrp(
    _In_ PIRP Irp,
    _In_ CCHAR StackSize)
{
    PIRP AssociatedIrp;

    AssociatedIrp = IoAllocateIrp(StackSize, FALSE);
    if (AssociatedIrp == NULL) return NULL;

    AssociatedIrp->Flags |= IRP_ASSOCIATED_IRP;
    AssociatedIrp->AssociatedIrp.MasterIrp = Irp;
    AssociatedIrp->Tail.Overlay.Thread = Irp->Tail.Overlay.Thread;
    AssociatedIrp->RequestorMode = KernelMode;

    return AssociatedIrp;
}

PIRP
NTAPI
IopAllocateIrpMustSucceed(
    IN CCHAR StackSize)
{
    LARGE_INTEGER Interval;
    PIRP Irp;

    Irp = IoAllocateIrp(StackSize, FALSE);
    if (Irp != NULL) return Irp;

    Interval.QuadPart = -10 * 1000 * 10;

    while (TRUE)
    {
        Irp = IoAllocateIrp(StackSize, FALSE);
        if (Irp != NULL)
        {
            Irp->AllocationFlags |= IRP_ALLOCATED_MUST_SUCCEED;
            return Irp;
        }

        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }
}

/* RESERVE IRP ****************************************************************/

CODE_SEG("INIT")
BOOLEAN
NTAPI
IopInitializeReserveIrp(
    IN PRESERVE_IRP_ALLOCATOR ReserveIrpAllocator)
{
    ReserveIrpAllocator->StackSize = IOP_FIXED_STACK_SIZE;

    ReserveIrpAllocator->ReserveIrp =
        IoAllocateIrp(ReserveIrpAllocator->StackSize, FALSE);
    if (ReserveIrpAllocator->ReserveIrp == NULL) return FALSE;

    ReserveIrpAllocator->ReserveIrpInUse = 0;
    KeInitializeEvent(&ReserveIrpAllocator->WaitEvent,
                      SynchronizationEvent,
                      FALSE);

    return TRUE;
}

PIRP
NTAPI
IopAllocateReserveIrp(
    IN CCHAR StackSize)
{
    if (StackSize > IopReserveIrpAllocator.StackSize) return NULL;

    while (InterlockedCompareExchange(&IopReserveIrpAllocator.ReserveIrpInUse,
                                      1,
                                      0) != 0)
    {
        KeWaitForSingleObject(&IopReserveIrpAllocator.WaitEvent,
                              Executive,
                              KernelMode,
                              FALSE,
                              NULL);
    }

    IoInitializeIrp(IopReserveIrpAllocator.ReserveIrp,
                    IoSizeOfIrp(IopReserveIrpAllocator.StackSize),
                    StackSize);

    return IopReserveIrpAllocator.ReserveIrp;
}

VOID
IopFreeReserveIrp(
    _In_ CCHAR PriorityBoost)
{
    InterlockedExchange(&IopReserveIrpAllocator.ReserveIrpInUse, 0);
    KeSetEvent(&IopReserveIrpAllocator.WaitEvent, PriorityBoost, FALSE);
}

/* MEMORY DESCRIPTOR LISTS ****************************************************/

PMDL
NTAPI
IoAllocateMdl(
    _In_opt_ PVOID VirtualAddress,
    _In_ ULONG Length,
    _In_ BOOLEAN SecondaryBuffer,
    _In_ BOOLEAN ChargeQuota,
    _Inout_opt_ PIRP Irp)
{
    ULONG PageCount;
    ULONG Size;
    PMDL Mdl;
    PMDL Tail;

    PageCount = ADDRESS_AND_SIZE_TO_SPAN_PAGES(VirtualAddress, Length);

    Size = (ULONG)(sizeof(MDL) + PageCount * sizeof(PFN_NUMBER));

    if (Size <= IopMdlLookasideList.Size)
    {
        Mdl = (PMDL)InterlockedPopEntrySList(&IopMdlLookasideList.ListHead);
        InterlockedIncrement((PLONG)&IopMdlLookasideList.TotalAllocates);

        if (Mdl == NULL)
        {
            InterlockedIncrement((PLONG)&IopMdlLookasideList.AllocateMisses);
            Mdl = ExAllocatePoolWithTag(NonPagedPool,
                                        IopMdlLookasideList.Size,
                                        TAG_MDL);
        }
    }
    else if (ChargeQuota)
    {
        Mdl = ExAllocatePoolWithQuotaTag(NonPagedPool | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE,
                                         Size,
                                         TAG_MDL);
    }
    else
    {
        Mdl = ExAllocatePoolWithTag(NonPagedPool, Size, TAG_MDL);
    }

    if (Mdl == NULL) return NULL;

    MmInitializeMdl(Mdl, VirtualAddress, Length);

    if (Size <= IopMdlLookasideList.Size)
    {
        Mdl->MdlFlags |= MDL_ALLOCATED_FIXED_SIZE;
    }

    if (Irp == NULL) return Mdl;

    if (!SecondaryBuffer)
    {
        Irp->MdlAddress = Mdl;
        return Mdl;
    }

    Tail = Irp->MdlAddress;
    if (Tail == NULL)
    {
        Irp->MdlAddress = Mdl;
        return Mdl;
    }

    while (Tail->Next != NULL) Tail = Tail->Next;
    Tail->Next = Mdl;

    return Mdl;
}

VOID
NTAPI
IoFreeMdl(
    _In_ PMDL Mdl)
{
    ASSERT(Mdl != NULL);

    /* Only a partial MDL's own mapping is released here; any other one is its owner's to release */
    ASSERT(!(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA) ||
           (Mdl->MdlFlags & MDL_PARTIAL_HAS_BEEN_MAPPED));

    if (Mdl->MdlFlags & MDL_PARTIAL_HAS_BEEN_MAPPED)
    {
        MmUnmapLockedPages(Mdl->MappedSystemVa, Mdl);
    }

    if (Mdl->MdlFlags & MDL_ALLOCATED_FIXED_SIZE)
    {
        InterlockedIncrement((PLONG)&IopMdlLookasideList.TotalFrees);

        if (ExQueryDepthSList(&IopMdlLookasideList.ListHead) <
            IopMdlLookasideList.Depth)
        {
            InterlockedPushEntrySList(&IopMdlLookasideList.ListHead,
                                      (PSLIST_ENTRY)Mdl);
            return;
        }

        InterlockedIncrement((PLONG)&IopMdlLookasideList.FreeMisses);
    }

    ExFreePoolWithTag(Mdl, TAG_MDL);
}

VOID
NTAPI
IoBuildPartialMdl(
    _In_ PMDL SourceMdl,
    _Inout_ PMDL TargetMdl,
    _In_ PVOID VirtualAddress,
    _In_ ULONG Length)
{
    PPFN_NUMBER SourcePages;
    PPFN_NUMBER TargetPages;
    ULONG_PTR SourceBase;
    ULONG_PTR Offset;
    ULONG PageCount;
    ULONG Available;
    ULONG Index;

    SourceBase = (ULONG_PTR)MmGetMdlVirtualAddress(SourceMdl);
    Offset = (ULONG_PTR)VirtualAddress - SourceBase;

    ASSERT((ULONG_PTR)VirtualAddress >= SourceBase);
    ASSERT(Offset < MmGetMdlByteCount(SourceMdl));

    Available = MmGetMdlByteCount(SourceMdl) - (ULONG)Offset;
    if (Length == 0 || Length > Available) Length = Available;

    TargetMdl->StartVa = (PVOID)PAGE_ALIGN(VirtualAddress);
    TargetMdl->ByteOffset = BYTE_OFFSET(VirtualAddress);
    TargetMdl->ByteCount = Length;
    TargetMdl->Process = SourceMdl->Process;
    TargetMdl->MdlFlags &= ~(MDL_MAPPED_TO_SYSTEM_VA |
                             MDL_PARTIAL_HAS_BEEN_MAPPED |
                             MDL_SOURCE_IS_NONPAGED_POOL |
                             MDL_ALLOCATED_MUST_SUCCEED);
    TargetMdl->MdlFlags |= MDL_PARTIAL;
    TargetMdl->MappedSystemVa = (PVOID)((ULONG_PTR)SourceMdl->MappedSystemVa + Offset);

    if (SourceMdl->MdlFlags & MDL_IO_SPACE)
    {
        TargetMdl->MdlFlags |= MDL_IO_SPACE;
    }

    SourcePages = MmGetMdlPfnArray(SourceMdl);
    TargetPages = MmGetMdlPfnArray(TargetMdl);

    SourcePages += ((ULONG_PTR)TargetMdl->StartVa -
                    (ULONG_PTR)SourceMdl->StartVa) >> PAGE_SHIFT;

    PageCount = ADDRESS_AND_SIZE_TO_SPAN_PAGES(VirtualAddress, Length);

    for (Index = 0; Index < PageCount; Index++)
    {
        TargetPages[Index] = SourcePages[Index];
    }
}

/* PRIORITY AND ACTIVITY ******************************************************/

IO_PAGING_PRIORITY
FASTCALL
IoGetPagingIoPriority(
    _In_ PIRP Irp)
{
    if (!(Irp->Flags & IRP_PAGING_IO)) return IoPagingPriorityInvalid;

    if (Irp->Flags & IRP_SYNCHRONOUS_PAGING_IO) return IoPagingPriorityHigh;

    return IoPagingPriorityNormal;
}

NTSTATUS
NTAPI
IoRetrievePriorityInfo(
    _In_opt_ PIRP Irp,
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PETHREAD Thread,
    _Inout_ PIO_PRIORITY_INFO PriorityInfo)
{
    if (PriorityInfo == NULL) return STATUS_INVALID_PARAMETER;
    if (PriorityInfo->Size < sizeof(IO_PRIORITY_INFO))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    PriorityInfo->ThreadPriority = MAXULONG;
    PriorityInfo->PagePriority = MAXULONG;
    PriorityInfo->IoPriority = IoPriorityNormal;

    if (Thread != NULL)
    {
        PriorityInfo->ThreadPriority = (ULONG)Thread->Tcb.BasePriority;
        PriorityInfo->PagePriority = Thread->ThreadPagePriority;
        PriorityInfo->IoPriority = (IO_PRIORITY_HINT)Thread->ThreadIoPriority;
    }

    if (FileObject != NULL && (FileObject->Flags & FO_FILE_OBJECT_HAS_EXTENSION))
    {
        PFILE_OBJECT_EXTENSION Extension = FileObject->FileObjectExtension;

        if (Extension != NULL && (Extension->FoExtFlags & IOP_FILE_OBJECT_EXT_PRIORITY_HINT))
            PriorityInfo->IoPriority = Extension->PriorityHint;
    }

    if (Irp != NULL)
    {
        if (Irp->Flags & IOP_IRP_PRIORITY_HINT_MASK)
        {
            PriorityInfo->IoPriority =
                (IO_PRIORITY_HINT)(((Irp->Flags & IOP_IRP_PRIORITY_HINT_MASK) >> IOP_IRP_PRIORITY_HINT_SHIFT) - 1);
        }
        else if (Irp->Flags & IRP_PAGING_IO)
        {
            PriorityInfo->IoPriority =
                (Irp->Flags & IRP_SYNCHRONOUS_PAGING_IO) ? IoPriorityHigh
                                                         : IoPriorityNormal;
        }
    }

    ASSERT((ULONG)PriorityInfo->IoPriority < MaxIoPriorityTypes);
    return STATUS_SUCCESS;
}

USHORT
NTAPI
IoSizeofGenericIrpExtension(VOID)
{
    return sizeof(((PIOP_IRP_EXTENSION)NULL)->GenericExtension);
}

NTSTATUS
NTAPI
IoGetGenericIrpExtension(
    _In_ PIRP Irp,
    _Out_writes_bytes_(GenericExtensionDataSize) PUCHAR GenericExtensionData,
    _In_ USHORT GenericExtensionDataSize)
{
    PIOP_IRP_EXTENSION Extension;

    ASSERT(Irp != NULL);

    if (GenericExtensionDataSize > IoSizeofGenericIrpExtension())
        return STATUS_INVALID_PARAMETER;

    Extension = IopGetIrpExtension(Irp, FALSE);
    if (Extension == NULL || !(Extension->TypesAllocated & IOP_IRP_EXTENSION_GENERIC))
        return STATUS_NOT_FOUND;

    RtlCopyMemory(GenericExtensionData, Extension->GenericExtension, GenericExtensionDataSize);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoSetGenericIrpExtension(
    _Inout_ PIRP Irp,
    _In_reads_bytes_(GenericExtensionDataSize) PUCHAR GenericExtensionData,
    _In_ USHORT GenericExtensionDataSize,
    _In_ BOOLEAN OverwriteIfPresent)
{
    PIOP_IRP_EXTENSION Extension;

    ASSERT(Irp != NULL);

    if (GenericExtensionDataSize > IoSizeofGenericIrpExtension())
        return STATUS_INVALID_PARAMETER;

    Extension = IopGetIrpExtension(Irp, FALSE);
    if (!OverwriteIfPresent && Extension != NULL && (Extension->TypesAllocated & IOP_IRP_EXTENSION_GENERIC))
        return STATUS_ALREADY_COMMITTED;

    /* FIXME: Windows keeps a generic extension inline in the packet, so its absence of an extension never fails */
    Extension = IopGetIrpExtension(Irp, TRUE);
    if (Extension == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(Extension->GenericExtension, GenericExtensionData, GenericExtensionDataSize);
    Extension->TypesAllocated |= IOP_IRP_EXTENSION_GENERIC;
    return STATUS_SUCCESS;
}

/* TODO: no trace session can enable I/O activity tracing, so it is never on */
BOOLEAN
NTAPI
IoIsActivityTracingEnabled(VOID)
{
    return FALSE;
}

NTSTATUS
NTAPI
IoGetActivityIdIrp(
    _In_ PIRP Irp,
    _Out_ LPGUID Guid)
{
    PIOP_IRP_EXTENSION Extension;

    Extension = IopGetIrpExtension(Irp, FALSE);
    if (Extension == NULL ||
        !(Extension->TypesAllocated & IOP_IRP_EXTENSION_ACTIVITY_ID))
    {
        return STATUS_NOT_FOUND;
    }

    *Guid = Extension->ActivityId;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoSetActivityIdIrp(
    _Inout_ PIRP Irp,
    _In_opt_ LPCGUID Guid)
{
    PIOP_IRP_EXTENSION Extension;

    if (Guid == NULL)
    {
        Extension = IopGetIrpExtension(Irp, FALSE);
        if (Extension != NULL)
        {
            Extension->TypesAllocated &= ~IOP_IRP_EXTENSION_ACTIVITY_ID;
            RtlZeroMemory(&Extension->ActivityId, sizeof(GUID));

            if (Extension->TypesAllocated == 0) IopFreeIrpExtension(Irp);
        }

        /* FIXME: the identifier of the caller's thread is never taken; the packet is left without one, as Windows 11 leaves it where measured */
        return STATUS_NOT_SUPPORTED;
    }

    Extension = IopGetIrpExtension(Irp, TRUE);
    if (Extension == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Extension->ActivityId = *Guid;
    Extension->TypesAllocated |= IOP_IRP_EXTENSION_ACTIVITY_ID;

    return STATUS_SUCCESS;
}

LPCGUID
NTAPI
IoSetActivityIdThread(
    _In_ LPCGUID ActivityId)
{
    PETHREAD Thread = PsGetCurrentThread();
    LPCGUID Previous;

    Previous = Thread->ActivityId;
    Thread->ActivityId = ActivityId;

    return Previous;
}

VOID
NTAPI
IoClearActivityIdThread(
    _In_ LPCGUID OriginalId)
{
    PsGetCurrentThread()->ActivityId = OriginalId;
}

LPCGUID
NTAPI
IoGetActivityIdThread(VOID)
{
    return PsGetCurrentThread()->ActivityId;
}

NTSTATUS
NTAPI
IoPropagateActivityIdToThread(
    _In_ PIRP Irp,
    _Out_ LPGUID PropagatedId,
    _Outptr_ LPCGUID *OriginalId)
{
    NTSTATUS Status;
    GUID Stored;

    Status = IoGetActivityIdIrp(Irp, &Stored);
    if (!NT_SUCCESS(Status)) return Status;

    *PropagatedId = Stored;
    *OriginalId = IoSetActivityIdThread(PropagatedId);

    return STATUS_SUCCESS;
}

IO_PRIORITY_HINT
NTAPI
IoGetIoPriorityHint(
    _In_ PIRP Irp)
{
    PFILE_OBJECT_EXTENSION Extension;
    PFILE_OBJECT FileObject;

    if (Irp == NULL) return IoPriorityNormal;

    if (Irp->Flags & IOP_IRP_PRIORITY_HINT_MASK)
        return (IO_PRIORITY_HINT)(((Irp->Flags & IOP_IRP_PRIORITY_HINT_MASK) >> IOP_IRP_PRIORITY_HINT_SHIFT) - 1);

    if (Irp->Flags & IRP_PAGING_IO)
    {
        return (Irp->Flags & IRP_SYNCHRONOUS_PAGING_IO) ? IoPriorityHigh
                                                        : IoPriorityNormal;
    }

    FileObject = Irp->Tail.Overlay.OriginalFileObject;
    if (FileObject == NULL) return IoPriorityNormal;
    if (!(FileObject->Flags & FO_FILE_OBJECT_HAS_EXTENSION))
    {
        return IoPriorityNormal;
    }

    Extension = FileObject->FileObjectExtension;
    if (Extension == NULL) return IoPriorityNormal;
    if (!(Extension->FoExtFlags & IOP_FILE_OBJECT_EXT_PRIORITY_HINT))
    {
        return IoPriorityNormal;
    }

    return Extension->PriorityHint;
}

/* The severity the status code declares about itself, 0 through 3 */
static
ULONG
IopStatusSeverity(
    _In_ NTSTATUS Status)
{
    return ((ULONG)Status >> 30) & 3;
}

VOID
NTAPI
IoSetMasterIrpStatus(
    _Inout_ PIRP MasterIrp,
    _In_ NTSTATUS Status)
{
    NTSTATUS Current;

    if (MasterIrp == NULL) return;

    Current = MasterIrp->IoStatus.Status;

    /* TODO: no published ordering inside one severity class; the first wins */
    if (IopStatusSeverity(Status) <= IopStatusSeverity(Current)) return;

    MasterIrp->IoStatus.Status = Status;
}

static
PIOP_IRP_EXTENSION
IopIrpExtensionOfType(
    _In_ PIRP Irp,
    _In_ USHORT Type)
{
    PIOP_IRP_EXTENSION Extension = IopGetIrpExtension(Irp, FALSE);

    if (Extension == NULL || !(Extension->TypesAllocated & Type))
        return NULL;
    return Extension;
}

NTSTATUS
NTAPI
IoSetIoPriorityHint(
    _In_ PIRP Irp,
    _In_ IO_PRIORITY_HINT PriorityHint)
{
    if (Irp == NULL || (ULONG)PriorityHint >= MaxIoPriorityTypes)
        return STATUS_INVALID_PARAMETER;
    Irp->Flags = (Irp->Flags & ~IOP_IRP_PRIORITY_HINT_MASK) |
                 (((ULONG)PriorityHint + 1) << IOP_IRP_PRIORITY_HINT_SHIFT);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoSetIoPriorityHintIntoThread(
    _In_ PETHREAD Thread,
    _In_ IO_PRIORITY_HINT PriorityHint)
{
    if ((ULONG)PriorityHint >= MaxIoPriorityTypes)
        return STATUS_INVALID_PARAMETER;
    PspSetThreadIoPriority(Thread, PriorityHint);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoSetIoPriorityHintIntoFileObject(
    _In_ PFILE_OBJECT FileObject,
    _In_ IO_PRIORITY_HINT PriorityHint)
{
    PFILE_OBJECT_EXTENSION Extension;
    NTSTATUS Status;

    if ((ULONG)PriorityHint >= MaxIoPriorityTypes)
        return STATUS_INVALID_PARAMETER;

    Status = IopAllocateFileObjectExtension(FileObject);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = FileObject->FileObjectExtension;
    ASSERT(Extension != NULL);
    Extension->PriorityHint = PriorityHint;
    InterlockedOr((PLONG)&Extension->FoExtFlags, IOP_FILE_OBJECT_EXT_PRIORITY_HINT);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoSetFsZeroingOffsetRequired(
    _Inout_ PIRP Irp)
{
    PIOP_IRP_EXTENSION Extension = IopGetIrpExtension(Irp, FALSE);

    if (Extension != NULL && (Extension->TypesAllocated & IOP_IRP_EXTENSION_ZEROING_REQUIRED))
        return STATUS_ALREADY_COMMITTED;
    if (Extension != NULL && (Extension->TypesAllocated & IOP_IRP_EXTENSION_TRACK_OFFSET))
        return STATUS_NOT_SUPPORTED;
    Extension = IopGetIrpExtension(Irp, TRUE);
    if (Extension == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Extension->ZeroingOffset = 0;
    Extension->TypesAllocated |= IOP_IRP_EXTENSION_ZEROING_REQUIRED;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoSetFsZeroingOffset(
    _Inout_ PIRP Irp,
    _In_ ULONG ZeroingOffset)
{
    PIOP_IRP_EXTENSION Extension = IopIrpExtensionOfType(Irp, IOP_IRP_EXTENSION_ZEROING_REQUIRED);

    if (Extension == NULL)
        return STATUS_NOT_FOUND;
    Extension->ZeroingOffset = ZeroingOffset;
    Extension->TypesAllocated |= IOP_IRP_EXTENSION_ZEROING_OFFSET;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoGetFsZeroingOffset(
    _In_ PIRP Irp,
    _Out_ PULONG ZeroingOffset)
{
    PIOP_IRP_EXTENSION Extension = IopIrpExtensionOfType(Irp, IOP_IRP_EXTENSION_ZEROING_OFFSET);

    if (ZeroingOffset == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Extension == NULL)
        return STATUS_NOT_FOUND;
    *ZeroingOffset = Extension->ZeroingOffset;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoSetFsTrackOffsetState(
    _Inout_ PIRP Irp,
    _In_ PIO_IRP_EXT_TRACK_OFFSET_HEADER FsTrackOffsetBlob,
    _In_ LONGLONG TrackedOffset)
{
    PIOP_IRP_EXTENSION Extension;

    Extension = IopGetIrpExtension(Irp, FALSE);
    if (Extension != NULL &&
        (Extension->TypesAllocated & (IOP_IRP_EXTENSION_ZEROING_REQUIRED | IOP_IRP_EXTENSION_ZEROING_OFFSET)))
        return STATUS_NOT_SUPPORTED;
    Extension = IopGetIrpExtension(Irp, TRUE);
    if (Extension == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Extension->FsTrackOffsetBlob = FsTrackOffsetBlob;
    Extension->FsTrackedOffset = TrackedOffset;
    Extension->TypesAllocated |= IOP_IRP_EXTENSION_TRACK_OFFSET;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoGetFsTrackOffsetState(
    _In_ PIRP Irp,
    _Out_ PIO_IRP_EXT_TRACK_OFFSET_HEADER *RetFsTrackOffsetBlob,
    _Out_ LONGLONG *RetTrackedOffset)
{
    PIOP_IRP_EXTENSION Extension = IopIrpExtensionOfType(Irp, IOP_IRP_EXTENSION_TRACK_OFFSET);

    if (RetFsTrackOffsetBlob == NULL || RetTrackedOffset == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Extension == NULL)
        return STATUS_NOT_FOUND;
    *RetFsTrackOffsetBlob = Extension->FsTrackOffsetBlob;
    *RetTrackedOffset = Extension->FsTrackedOffset;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoClearFsTrackOffsetState(
    _Inout_ PIRP Irp)
{
    PIOP_IRP_EXTENSION Extension = IopIrpExtensionOfType(Irp, IOP_IRP_EXTENSION_TRACK_OFFSET);

    if (Extension == NULL)
        return STATUS_NOT_FOUND;
    Extension->FsTrackOffsetBlob = NULL;
    Extension->FsTrackedOffset = 0;
    Extension->TypesAllocated &= ~IOP_IRP_EXTENSION_TRACK_OFFSET;
    if (Extension->TypesAllocated == 0)
        IopFreeIrpExtension(Irp);
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
IoIrpHasFsTrackOffsetExtensionType(
    _In_ PIRP Irp)
{
    return IopIrpExtensionOfType(Irp, IOP_IRP_EXTENSION_TRACK_OFFSET) != NULL;
}

NTSTATUS
NTAPI
IoSetIoAttributionIrp(
    _Inout_ PIRP Irp,
    _In_ PVOID AttributionSource,
    _In_ ULONG Flags)
{
    if (Irp == NULL || AttributionSource == NULL ||
        (Flags != IO_SET_IRP_IO_ATTRIBUTION_FROM_THREAD && Flags != IO_SET_IRP_IO_ATTRIBUTION_FROM_PROCESS))
        return STATUS_INVALID_PARAMETER;
    /* FIXME: no I/O attribution context exists for a process; Windows 11 answers STATUS_NOT_FOUND without one */
    return STATUS_NOT_FOUND;
}

NTSTATUS
NTAPI
IoGetIoAttributionHandle(
    _In_ PIRP Irp,
    _Out_ PVOID *IoAttributionHandle)
{
    PIOP_IRP_EXTENSION Extension = IopIrpExtensionOfType(Irp, IOP_IRP_EXTENSION_ATTRIBUTION);

    if (IoAttributionHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Extension == NULL)
        return STATUS_NOT_FOUND;
    *IoAttributionHandle = (PVOID)(ULONG_PTR)Extension->DiskIoAttributionHandle;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoPropagateIrpExtensionEx(
    _In_ PIRP SourceIrp,
    _Inout_ PIRP TargetIrp,
    _In_ LONGLONG Offset,
    _In_ ULONG Flags)
{
    PIOP_IRP_EXTENSION Source = IopGetIrpExtension(SourceIrp, FALSE);
    PIO_IRP_EXT_TRACK_OFFSET_HEADER Header;
    NTSTATUS Status;

    if (Source == NULL)
        return STATUS_SUCCESS;

    if ((Flags & IOP_PROPAGATE_ACTIVITY_ID) && (Source->TypesAllocated & IOP_IRP_EXTENSION_ACTIVITY_ID))
    {
        Status = IoSetActivityIdIrp(TargetIrp, &Source->ActivityId);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if ((Flags & IOP_PROPAGATE_TRACK_OFFSET) && (Source->TypesAllocated & IOP_IRP_EXTENSION_TRACK_OFFSET))
    {
        Header = Source->FsTrackOffsetBlob;
        Status = IoSetFsTrackOffsetState(TargetIrp, Header, Source->FsTrackedOffset + Offset);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Header != NULL && Header->TrackedOffsetCallback != NULL)
            Header->TrackedOffsetCallback(Header, Header, Offset);
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoPropagateIrpExtension(
    _In_ PIRP SourceIrp,
    _Inout_ PIRP TargetIrp,
    _In_ ULONG Flags)
{
    return IoPropagateIrpExtensionEx(SourceIrp, TargetIrp, 0, Flags);
}

NTSTATUS
NTAPI
IoRecordIoAttribution(
    _Inout_ PVOID OpaqueHandle,
    _In_ PIO_ATTRIBUTION_INFORMATION AttributionInformation)
{
    UNREFERENCED_PARAMETER(OpaqueHandle);
    ASSERT(AttributionInformation != NULL);
    if (AttributionInformation->Version != IO_ATTRIBUTION_INFO_V1)
        return STATUS_REVISION_MISMATCH;
    /* TODO: no I/O attribution context exists, so no handle is ever valid to charge */
    return STATUS_INVALID_HANDLE;
}

NTSTATUS
NTAPI
IoGetCopyInformationExtension(
    _In_ PIRP Irp,
    _Out_ PCOPY_INFORMATION CopyInformation)
{
    PIOP_IRP_EXTENSION Extension = IopIrpExtensionOfType(Irp, IOP_IRP_EXTENSION_COPY_INFORMATION);

    if (CopyInformation == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Extension == NULL)
        return STATUS_NOT_FOUND;
    *CopyInformation = Extension->CopyInformation;
    return STATUS_SUCCESS;
}

VOID
NTAPI
IoInitializeIrpEx(
    _Inout_ PIRP Irp,
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_ USHORT PacketSize,
    _In_ CCHAR StackSize)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    IoInitializeIrp(Irp, PacketSize, StackSize);
}

USHORT
NTAPI
IoSizeOfIrpEx(
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_ CCHAR StackSize)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    return (USHORT)(sizeof(IRP) + (ULONG)StackSize * sizeof(IO_STACK_LOCATION));
}

PIRP
NTAPI
IoMakeAssociatedIrpEx(
    _In_ PIRP Irp,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ CCHAR StackSize)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    return IoMakeAssociatedIrp(Irp, StackSize);
}

LOGICAL
NTAPI
IoIsValidIrpStatus(
    _In_ NTSTATUS Status)
{
    ULONG Value = (ULONG)Status;
    ULONG Code = Value & 0xFFFF;
    ULONG Facility = Value & 0x0FFF0000;

    if (Value & 0x20000000)
        return TRUE;
    if (Facility > 0x00EF0000)
        return FALSE;
    switch (Value >> 30)
    {
        case STATUS_SEVERITY_SUCCESS:
            return Code <= 0x24F;
        case STATUS_SEVERITY_INFORMATIONAL:
            return Code <= 0x3FF;
        case STATUS_SEVERITY_WARNING:
            return Facility == 0x00070000 || Code <= 0x3FF;
        default:
            return TRUE;
    }
}

BOOLEAN
NTAPI
IoIsInitiator32bitProcess(
    _In_ PIRP Irp)
{
    return IoIs32bitProcess(Irp);
}

VOID
NTAPI
IoTransferActivityId(
    _In_ LPCGUID ActivityId,
    _In_ LPCGUID RelatedActivityId)
{
    UNREFERENCED_PARAMETER(ActivityId);
    UNREFERENCED_PARAMETER(RelatedActivityId);
    /* TODO: no I/O trace provider records the activity transfer */
}

LONG
NTAPI
KeSetActualBasePriorityThread(
    _Inout_ PKTHREAD Thread,
    _In_ LONG Priority);

NTSTATUS
NTAPI
IoApplyPriorityInfoThread(
    _In_ PIO_PRIORITY_INFO InputPriorityInfo,
    _Out_opt_ PIO_PRIORITY_INFO OutputPriorityInfo,
    _In_ PETHREAD Thread)
{
    ULONG OldIo, OldPage;
    LONG OldThread = -1;

    ASSERT(InputPriorityInfo != NULL && Thread != NULL);

    if (InputPriorityInfo->ThreadPriority == 0xFFFF)
        return STATUS_INVALID_PARAMETER_1;

    OldIo = PspSetCrossThreadField(Thread, CT_THREAD_IO_PRIORITY_SHIFT, (ULONG)InputPriorityInfo->IoPriority & 7);
    OldPage = Thread->ThreadPagePriority;
    if (InputPriorityInfo->PagePriority != MAXULONG)
        OldPage = PspSetCrossThreadField(Thread, CT_THREAD_PAGE_PRIORITY_SHIFT, InputPriorityInfo->PagePriority & 7);
    ASSERT(Thread->ThreadIoPriority == ((ULONG)InputPriorityInfo->IoPriority & 7));

    if (InputPriorityInfo->ThreadPriority != MAXULONG)
        OldThread = KeSetActualBasePriorityThread(&Thread->Tcb, (LONG)InputPriorityInfo->ThreadPriority);

    if (OutputPriorityInfo != NULL)
    {
        OutputPriorityInfo->Size = sizeof(IO_PRIORITY_INFO);
        OutputPriorityInfo->ThreadPriority = (ULONG)OldThread;
        OutputPriorityInfo->PagePriority = OldPage;
        OutputPriorityInfo->IoPriority = (IO_PRIORITY_HINT)OldIo;
    }
    return STATUS_SUCCESS;
}
