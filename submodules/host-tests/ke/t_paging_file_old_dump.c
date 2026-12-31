/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A new paging file on clusters of an old crash dump does not start with that dump's header
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntpagefile.c"
#include <libernt/dump.h>
#include <hostrt.h>

#define DISK_PAGES 4

static DECLSPEC_ALIGN(PAGE_SIZE) UCHAR Disk[DISK_PAGES * PAGE_SIZE];
static DEVICE_OBJECT VolumeDevice;
static FILE_OBJECT PagingFileObject;
static ULONG Armed, Closes, Writes;
static BOOLEAN WriteFails, ArmedWithOldDump;
POBJECT_TYPE IoFileObjectType;
MI_SYSTEM MiSystem;
SIZE_T MmTotalCommitLimit, MmTotalCommitLimitMaximum, MmtotalCommitLimitMaximum;

static BOOLEAN StartsWithDump(VOID)
{
    PDUMP_HEADER64 Header = (PDUMP_HEADER64)Disk;

    return Header->Signature == DUMP_SIGNATURE64 && Header->ValidDump == DUMP_VALID_DUMP64;
}

static BOOLEAN IsFilledWith(PUCHAR Bytes, SIZE_T Length, UCHAR Value)
{
    SIZE_T Index;

    for (Index = 0; Index < Length && Bytes[Index] == Value; Index++);
    return Index == Length;
}

static VOID LeaveOldDump(VOID)
{
    PDUMP_HEADER64 Header = (PDUMP_HEADER64)Disk;

    memset(Disk, 0x5A, sizeof(Disk));
    Header->Signature = DUMP_SIGNATURE64;
    Header->ValidDump = DUMP_VALID_DUMP64;
    Armed = Closes = Writes = 0;
    ArmedWithOldDump = FALSE;
}

static NTSTATUS WriteDisk(ULONG64 Offset, PVOID Buffer, ULONG Length)
{
    Writes++;
    HOST_CHECK(Offset + Length <= sizeof(Disk));
    if (WriteFails)
        return STATUS_IO_DEVICE_ERROR;
    memcpy(Disk + Offset, Buffer, Length);
    return STATUS_SUCCESS;
}

NTSTATUS MiPagingIo(PFILE_OBJECT FileObject, ULONG64 Offset, ULONG Length, PVOID Buffer, BOOLEAN Write, PULONG Transferred)
{
    NTSTATUS Status;

    HOST_CHECK(FileObject == &PagingFileObject && Write);
    Status = WriteDisk(Offset, Buffer, Length);
    *Transferred = NT_SUCCESS(Status) ? Length : 0;
    return Status;
}

NTSTATUS NTAPI ZwWriteFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID ApcContext, PIO_STATUS_BLOCK Io, PVOID Buffer,
                           ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    Io->Status = WriteDisk(Offset->QuadPart, Buffer, Length);
    Io->Information = NT_SUCCESS(Io->Status) ? Length : 0;
    return Io->Status;
}

/* Pool blocks of a page and more start on a page boundary */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag)
{
    PVOID Block = Bytes >= PAGE_SIZE ? aligned_alloc(PAGE_SIZE, ROUND_TO_PAGES(Bytes)) : malloc(Bytes);

    HOST_CHECK(Block != NULL);
    memset(Block, 0xA5, Bytes);
    HostPoolAllocations++;
    return Block;
}

KPROCESSOR_MODE NTAPI (ExGetPreviousMode)(VOID) { return KernelMode; }

NTSTATUS NTAPI IoCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io,
                            PLARGE_INTEGER Size, ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea,
                            ULONG EaLength, CREATE_FILE_TYPE Type, PVOID Parameters, ULONG CreateOptions)
{
    *Handle = (HANDLE)(ULONG_PTR)4;
    Io->Information = FILE_CREATED;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetInformationFile(HANDLE File, PIO_STATUS_BLOCK Io, PVOID Information, ULONG Length, FILE_INFORMATION_CLASS Class)
{
    HOST_CHECK(Class == FileEndOfFileInformation);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION Information)
{
    ObfReferenceObject(&PagingFileObject);
    *Object = &PagingFileObject;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { Closes++; return STATUS_SUCCESS; }

NTSTATUS MiPageFileInitialize(PMI_PAGEFILE PageFile, PMI_PAGEFILE_OPS Ops, PVOID Context, ULONG64 SlotCount)
{
    RtlZeroMemory(PageFile, sizeof(*PageFile));
    PageFile->SlotCount = SlotCount;
    PageFile->Ops = *Ops;
    PageFile->Context = Context;
    return STATUS_SUCCESS;
}

ULONG64 MiPageFileSlotCount(PMI_PAGEFILE PageFile) { return PageFile->SlotCount; }

BOOLEAN NTAPI IoInitializeCrashDump(HANDLE File)
{
    Armed++;
    ArmedWithOldDump = StartsWithDump();
    return TRUE;
}

VOID NTAPI PopHiberPagingFileCreated(VOID) { }

int main(void)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\P");
    LARGE_INTEGER Size;
    LONG References, Allocations;
    NTSTATUS Status;

    MiPageFileCreationInitialize();
    VolumeDevice.Flags = DO_SYSTEM_BOOT_PARTITION;
    PagingFileObject.DeviceObject = &VolumeDevice;
    Size.QuadPart = 0x1000000;

    LeaveOldDump();
    WriteFails = TRUE;
    References = HostObjectReferences;
    Allocations = (LONG)(HostPoolAllocations - HostPoolFrees);
    Status = NtCreatePagingFile(&Name, &Size, &Size, 0);
    HOST_CHECK_MSG(Status == STATUS_IO_DEVICE_ERROR, "a paging file whose start cannot be written returned %#x", (ULONG)Status);
    HOST_CHECK_MSG(Armed == 0 && MmNumberOfPagingFiles == 0, "a paging file that still holds an old dump is in use");
    HOST_CHECK_MSG(Closes == 1 && HostObjectReferences == References, "the refused paging file stays open");
    HOST_CHECK_MSG((LONG)(HostPoolAllocations - HostPoolFrees) == Allocations, "the refused paging file leaks memory");
    if (!NT_SUCCESS(Status))
    {
        LeaveOldDump();
        WriteFails = FALSE;
        Status = NtCreatePagingFile(&Name, &Size, &Size, 0);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "creating the paging file returned %#x", (ULONG)Status);
    }
    HOST_CHECK_MSG(Armed == 1 && !ArmedWithOldDump, "the dump target is armed while the file still starts with an old dump");
    HOST_CHECK_MSG(!StartsWithDump(), "the next start would save the old dump again");
    HOST_CHECK_MSG(Writes == 1, "the new paging file was written %u times", Writes);
    HOST_CHECK_MSG(IsFilledWith(Disk, PAGE_SIZE, 0), "the first page is not all zeros");
    HOST_CHECK_MSG(IsFilledWith(Disk + PAGE_SIZE, sizeof(Disk) - PAGE_SIZE, 0x5A), "more than the first page was cleared");
    return HOST_CHECK_DONE();
}
