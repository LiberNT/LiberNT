/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntci.c
 * PURPOSE:     Process image signing policy at image section creation
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>
#include <libernt/ci.h>
#include "catalog.h"

#include <debug.h>

#define TAG_CODE_INTEGRITY 'gImM'
#define MI_CI_CHUNK (64 * 1024)
#define MI_CI_LISTING (16 * 1024)
#define MI_CI_MAX_CATALOG (64 * 1024 * 1024)

typedef struct _MI_CI_FILE
{
    PFILE_OBJECT File;
    PUCHAR Bounce;
    NTSTATUS Status;
} MI_CI_FILE, *PMI_CI_FILE;

void *
CiAllocate(size_t Count, size_t Size)
{
    PVOID Buffer;

    if (!Count || !Size || Count > (SIZE_T)-1 / Size)
        return NULL;

    Buffer = ExAllocatePoolWithTag(PagedPool, Count * Size, TAG_CODE_INTEGRITY);
    if (Buffer)
        RtlZeroMemory(Buffer, Count * Size);

    return Buffer;
}

void
CiFree(void *Allocation)
{
    if (Allocation)
        ExFreePoolWithTag(Allocation, TAG_CODE_INTEGRITY);
}

static int
MiCiReadFile(void *Context, uint64_t Offset, void *Buffer, size_t Length)
{
    PMI_CI_FILE File = Context;
    PUCHAR Output = Buffer;

    if (Length > MAXULONG - 2 * PAGE_SIZE || Offset > MAXLONGLONG - Length)
    {
        File->Status = STATUS_INVALID_PARAMETER;
        return 0;
    }

    while (Length != 0)
    {
        ULONG Adjustment = (ULONG)(Offset & (PAGE_SIZE - 1));
        ULONG Chunk = (ULONG)min(Length, (size_t)(MI_CI_CHUNK - Adjustment));
        ULONG Transferred;

        File->Status = MiPagingIo(File->File, Offset - Adjustment, ROUND_TO_PAGES(Chunk + Adjustment), File->Bounce,
                                  FALSE, &Transferred);
        if (!NT_SUCCESS(File->Status))
            return 0;

        if (Transferred < Chunk + Adjustment)
        {
            File->Status = STATUS_END_OF_FILE;
            return 0;
        }

        RtlCopyMemory(Output, File->Bounce + Adjustment, Chunk);
        Output += Chunk;
        Offset += Chunk;
        Length -= Chunk;
    }

    return 1;
}

static
BOOLEAN
MiCatalogListsImage(
    _In_ HANDLE Directory,
    _In_ PFILE_DIRECTORY_INFORMATION Entry,
    _In_reads_(32) const UCHAR *Sha256,
    _In_reads_(20) const UCHAR *Sha1,
    _In_ ULONGLONG Now)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    LARGE_INTEGER Offset;
    BOOLEAN Listed = FALSE;
    PUCHAR Catalog;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Size;

    PAGED_CODE();
    ASSERT(Entry->EndOfFile.QuadPart > 0);
    ASSERT(Entry->EndOfFile.QuadPart <= MI_CI_MAX_CATALOG);
    ASSERT(Entry->FileNameLength <= MAXUSHORT);
    ASSERT((Entry->FileNameLength & 1) == 0);

    Size = (ULONG)Entry->EndOfFile.QuadPart;
    Name.Buffer = Entry->FileName;
    Name.Length = Name.MaximumLength = (USHORT)Entry->FileNameLength;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Directory, NULL);
    Status = ZwOpenFile(&Handle, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &IoStatus, FILE_SHARE_READ,
                        FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return FALSE;

    Catalog = ExAllocatePoolWithTag(PagedPool, Size, TAG_CODE_INTEGRITY);
    if (Catalog)
    {
        Offset.QuadPart = 0;
        Status = ZwReadFile(Handle, NULL, NULL, NULL, &IoStatus, Catalog, Size, &Offset, NULL);
        if (NT_SUCCESS(Status) && IoStatus.Information == Size)
            Listed = CiCatalogListsImage(Catalog, Size, Sha256, Sha1, Now) != 0;
        ExFreePoolWithTag(Catalog, TAG_CODE_INTEGRITY);
    }

    ZwClose(Handle);
    return Listed;
}

static
BOOLEAN
MiImageInDriverCatalogs(
    _In_ PMI_CI_FILE File,
    _In_ ULONGLONG Size,
    _In_ ULONGLONG Now)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\CatRoot\\{F750E6C3-38EE-11D1-85E5-00C04FC295EE}");
    UNICODE_STRING Pattern = RTL_CONSTANT_STRING(L"*.cat");
    PFILE_DIRECTORY_INFORMATION Entry;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UCHAR Sha256[64], Sha1[64];
    BOOLEAN Listed = FALSE, First = TRUE;
    PUCHAR Listing;
    HANDLE Directory;
    NTSTATUS Status;

    PAGED_CODE();

    if (!CiImageDigest(MiCiReadFile, File, Size, 0, Sha256) || !CiImageDigest(MiCiReadFile, File, Size, 1, Sha1))
        return FALSE;

    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&Directory, FILE_LIST_DIRECTORY | SYNCHRONIZE, &Attributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return FALSE;

    /* TODO: look the digest up in an index of the installed catalogs instead of reading each one */
    Listing = ExAllocatePoolWithTag(PagedPool, MI_CI_LISTING, TAG_CODE_INTEGRITY);
    while (Listing && !Listed)
    {
        Status = ZwQueryDirectoryFile(Directory, NULL, NULL, NULL, &IoStatus, Listing, MI_CI_LISTING,
                                      FileDirectoryInformation, FALSE, First ? &Pattern : NULL, First);
        First = FALSE;
        if (!NT_SUCCESS(Status))
            break;

        Entry = (PFILE_DIRECTORY_INFORMATION)Listing;
        for (;;)
        {
            if (!(Entry->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) && Entry->EndOfFile.QuadPart > 0 &&
                Entry->EndOfFile.QuadPart <= MI_CI_MAX_CATALOG && Entry->FileNameLength <= MAXUSHORT &&
                !(Entry->FileNameLength & 1))
            {
                Listed = MiCatalogListsImage(Directory, Entry, Sha256, Sha1, Now);
            }
            if (Listed || !Entry->NextEntryOffset)
                break;
            Entry = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)Entry + Entry->NextEntryOffset);
        }
    }

    if (Listing)
        ExFreePoolWithTag(Listing, TAG_CODE_INTEGRITY);
    ZwClose(Directory);
    return Listed;
}

NTSTATUS
MiVerifyImageSigning(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN VerifyEmbedded,
    _Out_ MI_IMAGE_SIGNING_STATE *Result)
{
    MI_CI_FILE File = { FileObject, NULL, STATUS_SUCCESS };
    SIZE_T Low = 0, High = RTL_NUMBER_OF(MiSystemImageCatalog), Middle;
    LARGE_INTEGER Size, Time;
    MI_IMAGE_SIGNING_STATE State = MiImageSigningNotInBuildCatalog;
    ULONGLONG Extent = 0;
    UCHAR Digest[32];
    NTSTATUS Status;

    PAGED_CODE();

    *Result = MiImageSigningUnknown;

    Status = FsRtlGetFileSize(FileObject, &Size);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Size.QuadPart <= 0)
        return STATUS_INVALID_IMAGE_FORMAT;

    File.Bounce = ExAllocatePoolWithTag(NonPagedPool, MI_CI_CHUNK, TAG_CODE_INTEGRITY);
    if (File.Bounce == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (!CiCatalogImage(MiCiReadFile, &File, Size.QuadPart, &Extent, NULL))
    {
        if (!NT_SUCCESS(File.Status))
        {
            ExFreePoolWithTag(File.Bounce, TAG_CODE_INTEGRITY);
            return File.Status;
        }
        Extent = 0;
    }

    while (Low < High)
    {
        Middle = Low + (High - Low) / 2;
        if (MiSystemImageCatalog[Middle].Size < Extent)
            Low = Middle + 1;
        else
            High = Middle;
    }

    if (Extent != 0 && Low < RTL_NUMBER_OF(MiSystemImageCatalog) && MiSystemImageCatalog[Low].Size == Extent)
    {
        if (!CiCatalogImage(MiCiReadFile, &File, Size.QuadPart, &Extent, Digest))
        {
            ExFreePoolWithTag(File.Bounce, TAG_CODE_INTEGRITY);
            return NT_SUCCESS(File.Status) ? STATUS_INSUFFICIENT_RESOURCES : File.Status;
        }

        while (Low < RTL_NUMBER_OF(MiSystemImageCatalog) && MiSystemImageCatalog[Low].Size == Extent)
        {
            if (RtlCompareMemory(Digest, MiSystemImageCatalog[Low].Hash, sizeof(Digest)) == sizeof(Digest))
            {
                State = MiImageSigningBuildCatalog;
                break;
            }
            ++Low;
        }
    }

    if (State == MiImageSigningNotInBuildCatalog && VerifyEmbedded)
    {
        State = MiImageSigningUnverified;
        KeQuerySystemTime(&Time);
        if (CiVerifyMicrosoftImage(MiCiReadFile, &File, Size.QuadPart,
                                   Time.QuadPart / 10000000ULL - 11644473600ULL))
        {
            State = MiImageSigningEmbeddedMicrosoft;
        }
        else if (NT_SUCCESS(File.Status) &&
                 MiImageInDriverCatalogs(&File, (ULONGLONG)Size.QuadPart,
                                         Time.QuadPart / 10000000ULL - 11644473600ULL))
        {
            State = MiImageSigningEmbeddedMicrosoft;
        }
    }

    ExFreePoolWithTag(File.Bounce, TAG_CODE_INTEGRITY);

    if (!NT_SUCCESS(File.Status))
        return File.Status;

    *Result = State;
    return STATUS_SUCCESS;
}

NTSTATUS
MiQueryImageSigningState(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PLONG SigningState,
    _Out_ MI_IMAGE_SIGNING_STATE *Result)
{
    MI_IMAGE_SIGNING_STATE VerifiedState;
    LONG PublishedState, ObservedState;
    NTSTATUS Status;

    PAGED_CODE();

    PublishedState = ReadAcquire(SigningState);
    if (PublishedState == MiImageSigningUnknown || PublishedState >= MiImageSigningObservedBuildCatalog)
    {
        Status = MiVerifyImageSigning(FileObject, TRUE, &VerifiedState);
        if (!NT_SUCCESS(Status))
        {
            *Result = MiImageSigningUnknown;
            return Status;
        }

        do
        {
            ObservedState = InterlockedCompareExchange(SigningState, VerifiedState, PublishedState);
            if (ObservedState == PublishedState)
            {
                PublishedState = VerifiedState;
                break;
            }
            PublishedState = ObservedState;
        } while (PublishedState == MiImageSigningUnknown || PublishedState >= MiImageSigningObservedBuildCatalog);
    }

    ASSERT(PublishedState >= MiImageSigningBuildCatalog && PublishedState <= MiImageSigningUnverified);
    *Result = (MI_IMAGE_SIGNING_STATE)PublishedState;
    return STATUS_SUCCESS;
}

VOID
MiCacheImageBuildCatalog(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PLONG SigningState)
{
    MI_IMAGE_SIGNING_STATE State;

    PAGED_CODE();

    if (ReadAcquire(SigningState) != MiImageSigningUnknown)
        return;

    if (NT_SUCCESS(MiVerifyImageSigning(FileObject, FALSE, &State)))
    {
        ASSERT(State == MiImageSigningBuildCatalog || State == MiImageSigningNotInBuildCatalog);
        if (State == MiImageSigningBuildCatalog)
            State = MiImageSigningObservedBuildCatalog;
        InterlockedCompareExchange(SigningState, State, MiImageSigningUnknown);
    }
}


NTSTATUS
MiValidateImageSigningPolicy(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PLONG SigningState)
{
    ULONG Policy = PsGetProcessMitigationPolicyFlags(PsGetCurrentProcess(), PSP_SIGNATURE_POLICY);
    MI_IMAGE_SIGNING_STATE State;
    NTSTATUS Status;

    PAGED_CODE();

    if (!(Policy & 9) || ExGetPreviousMode() != UserMode)
        return STATUS_SUCCESS;

    Status = MiQueryImageSigningState(FileObject, SigningState, &State);
    if (!NT_SUCCESS(Status))
        return Status;

    if (State == MiImageSigningBuildCatalog || State == MiImageSigningEmbeddedMicrosoft || !(Policy & 1))
        return STATUS_SUCCESS;

    DPRINT1("%s (process %lu) loads only Microsoft-signed images: %wZ is refused\n",
            PsGetProcessImageFileName(PsGetCurrentProcess()),
            HandleToUlong(PsGetCurrentProcessId()),
            &FileObject->FileName);
    return STATUS_INVALID_IMAGE_HASH;
}
