/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     File control blocks of the opened files, directories and the volume
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

static
PUDFS_FCB
UdfsAllocateFcb(
    _In_ PUDFS_VCB Vcb)
{
    PUDFS_FCB Fcb;

    Fcb = ExAllocatePoolZero(NonPagedPool, sizeof(UDFS_FCB), TAG_UDFS);
    if (Fcb == NULL) return NULL;

    Fcb->Signature = UDFS_FCB_SIGNATURE;
    Fcb->Vcb = Vcb;
    Fcb->References = 1;
    ExInitializeFastMutex(&Fcb->HeaderMutex);
    ExInitializeResourceLite(&Fcb->MainResource);
    ExInitializeResourceLite(&Fcb->PagingIoResource);
    FsRtlSetupAdvancedHeader(&Fcb->Header, &Fcb->HeaderMutex);
    Fcb->Header.NodeTypeCode = 0x0901;
    Fcb->Header.NodeByteSize = sizeof(UDFS_FCB);
    Fcb->Header.IsFastIoPossible = FastIoIsPossible;
    Fcb->Header.Resource = &Fcb->MainResource;
    Fcb->Header.PagingIoResource = &Fcb->PagingIoResource;
    FsRtlInitializeFileLock(&Fcb->FileLock, NULL, NULL);
    return Fcb;
}

static
VOID
UdfsFreeFcb(
    _In_ PUDFS_FCB Fcb)
{
    ASSERT(Fcb->References == 0);
    FsRtlUninitializeFileLock(&Fcb->FileLock);
    FsRtlTeardownPerStreamContexts(&Fcb->Header);
    UdfsFreeIcb(&Fcb->Icb);
    ExDeleteResourceLite(&Fcb->PagingIoResource);
    ExDeleteResourceLite(&Fcb->MainResource);
    Fcb->Signature = 0;
    ExFreePoolWithTag(Fcb, TAG_UDFS);
}

NTSTATUS
UdfsGetFcb(
    _In_ PUDFS_VCB Vcb,
    _In_ const UDF_LB_ADDR *Location,
    _In_ const UDF_LB_ADDR *Parent,
    _In_ UCHAR Characteristics,
    _Out_ PUDFS_FCB *Fcb)
{
    PLIST_ENTRY Entry;
    PUDFS_FCB New;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&Vcb->Resource));
    *Fcb = NULL;

    for (Entry = Vcb->FcbList.Flink; Entry != &Vcb->FcbList; Entry = Entry->Flink)
    {
        PUDFS_FCB Candidate = CONTAINING_RECORD(Entry, UDFS_FCB, VcbLinks);

        if (Candidate->Icb.Location.Block == Location->Block && Candidate->Icb.Location.Partition == Location->Partition)
        {
            UdfsReferenceFcb(Candidate);
            *Fcb = Candidate;
            return STATUS_SUCCESS;
        }
    }

    New = UdfsAllocateFcb(Vcb);
    if (New == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = UdfsLoadIcb(Vcb, Location, &New->Icb);
    if (NT_SUCCESS(Status)) Status = UdfsCheckExtents(Vcb, &New->Icb);
    if (!NT_SUCCESS(Status))
    {
        New->References = 0;
        UdfsFreeFcb(New);
        return Status;
    }

    New->Parent = *Parent;
    New->Directory = (New->Icb.FileType == UDF_ICB_FILE_TYPE_DIRECTORY);
    New->Attributes = UdfsAttributes(&New->Icb, Characteristics);
    if (!New->Directory)
    {
        New->Header.FileSize.QuadPart = (LONGLONG)New->Icb.InformationLength;
        New->Header.ValidDataLength.QuadPart = (LONGLONG)New->Icb.InformationLength;
        New->Header.AllocationSize.QuadPart =
            (LONGLONG)((New->Icb.InformationLength + Vcb->BlockSize - 1) & ~((ULONGLONG)Vcb->BlockSize - 1));
    }

    InsertTailList(&Vcb->FcbList, &New->VcbLinks);
    UdfsReferenceVcb(Vcb);
    *Fcb = New;
    return STATUS_SUCCESS;
}

PUDFS_FCB
UdfsCreateVolumeFcb(
    _In_ PUDFS_VCB Vcb)
{
    PUDFS_FCB Fcb = UdfsAllocateFcb(Vcb);

    if (Fcb == NULL) return NULL;
    Fcb->Volume = TRUE;
    Fcb->Header.FileSize.QuadPart = (LONGLONG)Vcb->Sectors * Vcb->SectorSize;
    Fcb->Header.ValidDataLength = Fcb->Header.FileSize;
    Fcb->Header.AllocationSize = Fcb->Header.FileSize;
    return Fcb;
}

VOID
UdfsReferenceFcb(
    _In_ PUDFS_FCB Fcb)
{
    ASSERT(Fcb->Signature == UDFS_FCB_SIGNATURE);
    ASSERT(Fcb->References > 0);
    InterlockedIncrement(&Fcb->References);
}

VOID
UdfsDereferenceFcb(
    _In_ PUDFS_FCB Fcb)
{
    PUDFS_VCB Vcb = Fcb->Vcb;

    ASSERT(Fcb->Signature == UDFS_FCB_SIGNATURE);

    ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
    ASSERT(Fcb->References > 0);
    if (InterlockedDecrement(&Fcb->References) != 0)
    {
        ExReleaseResourceLite(&Vcb->Resource);
        return;
    }

    if (!Fcb->Volume)
        RemoveEntryList(&Fcb->VcbLinks);
    else if (Vcb->VolumeFcb == Fcb)
        Vcb->VolumeFcb = NULL;
    ExReleaseResourceLite(&Vcb->Resource);

    UdfsFreeFcb(Fcb);
    UdfsDereferenceVcb(Vcb);
}
