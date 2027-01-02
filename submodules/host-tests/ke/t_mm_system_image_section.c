/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A loaded system image keeps its image section until it is unloaded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntimgload.c"
#include <hostrt.h>

#define TEST_IMAGE_SIZE 0x2000
#define TEST_FILE_HANDLE ((HANDLE)(ULONG_PTR)0x10)
#define TEST_SECTION_HANDLE ((HANDLE)(ULONG_PTR)0x20)

MI_SYSTEM MiSystem;
KMUTANT MmSystemLoadLock;
PVOID MmUnloadedDrivers;
PVOID MmLastUnloadedDrivers;
BOOLEAN KdDebuggerEnabled, KdDebuggerNotPresent = TRUE;
BOOLEAN PsImageNotifyEnabled;
ULONG NtGlobalFlag;
POBJECT_TYPE MmSectionObjectType;
static UCHAR SourceImage[TEST_IMAGE_SIZE] __attribute__((aligned(4096)));
static UCHAR TargetImage[TEST_IMAGE_SIZE] __attribute__((aligned(4096)));
static UCHAR FakeSection[64];
static LONG SectionReferences;
static ULONG FileCloses;
static LIST_ENTRY Published;
static NTSTATUS RelocateStatus, BindStatus;

static VOID BuildImage(VOID)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)SourceImage;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(SourceImage + 0x80);

    RtlZeroMemory(SourceImage, sizeof(SourceImage));
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = 0x80;
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_NATIVE;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Nt->OptionalHeader.AddressOfEntryPoint = 0x1000;
    Nt->OptionalHeader.SizeOfImage = TEST_IMAGE_SIZE;
    Nt->OptionalHeader.SizeOfHeaders = 0x1000;
    Nt->OptionalHeader.MajorOperatingSystemVersion = 10;
    Nt->OptionalHeader.MajorImageVersion = 10;
}

PIMAGE_NT_HEADERS NTAPI RtlImageNtHeader(PVOID BaseAddress)
{
    PIMAGE_DOS_HEADER Dos = BaseAddress;

    HOST_CHECK(BaseAddress == SourceImage || BaseAddress == TargetImage);
    return (PIMAGE_NT_HEADERS)((PUCHAR)BaseAddress + Dos->e_lfanew);
}

PVOID NTAPI RtlImageDirectoryEntryToData(PVOID BaseAddress, BOOLEAN MappedAsImage, USHORT Directory, PULONG Size)
{
    (void)BaseAddress; (void)MappedAsImage; (void)Directory;
    *Size = 0;
    return NULL;
}

PVOID NTAPI RtlFindExportedRoutineByName(PVOID BaseAddress, PCSTR Name)
{
    (void)BaseAddress; (void)Name;
    return NULL;
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                          PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
{
    (void)DesiredAccess; (void)ObjectAttributes; (void)IoStatusBlock; (void)ShareAccess; (void)OpenOptions;
    *FileHandle = TEST_FILE_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateSection(PHANDLE SectionHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                               PLARGE_INTEGER MaximumSize, ULONG SectionPageProtection, ULONG AllocationAttributes,
                               HANDLE FileHandle)
{
    (void)DesiredAccess; (void)ObjectAttributes; (void)MaximumSize; (void)SectionPageProtection;
    HOST_CHECK(AllocationAttributes == SEC_IMAGE && FileHandle == TEST_FILE_HANDLE);
    *SectionHandle = TEST_SECTION_HANDLE;
    return STATUS_SUCCESS;
}

/* The image check maps its own view; refusing it leaves the load to the prepared section */
NTSTATUS NTAPI ZwMapViewOfSection(HANDLE SectionHandle, HANDLE ProcessHandle, PVOID *BaseAddress, ULONG_PTR ZeroBits,
                                  SIZE_T CommitSize, PLARGE_INTEGER SectionOffset, PSIZE_T ViewSize,
                                  SECTION_INHERIT InheritDisposition, ULONG AllocationType, ULONG Win32Protect)
{
    (void)SectionHandle; (void)ProcessHandle; (void)BaseAddress; (void)ZeroBits; (void)CommitSize;
    (void)SectionOffset; (void)ViewSize; (void)InheritDisposition; (void)AllocationType; (void)Win32Protect;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    if (Handle == TEST_FILE_HANDLE)
        FileCloses++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION HandleInformation)
{
    (void)DesiredAccess; (void)ObjectType; (void)AccessMode; (void)HandleInformation;
    HOST_CHECK(Handle == TEST_SECTION_HANDLE);
    SectionReferences++;
    *Object = FakeSection;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == FakeSection);
    HOST_CHECK(SectionReferences > 0);
    return --SectionReferences;
}

NTSTATUS NTAPI MmGetSectionImageInformation(PSECTION SectionObject, PSECTION_IMAGE_INFORMATION ImageInformation)
{
    HOST_CHECK(SectionObject == (PSECTION)FakeSection);
    RtlZeroMemory(ImageInformation, sizeof(*ImageInformation));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MmMapViewInSystemSpace(PVOID SectionObject, PVOID *MappedBase, PSIZE_T ViewSize)
{
    HOST_CHECK(SectionObject == FakeSection);
    *MappedBase = SourceImage;
    *ViewSize = TEST_IMAGE_SIZE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MmUnmapViewInSystemSpace(PVOID MappedBase)
{
    HOST_CHECK(MappedBase == SourceImage);
    return STATUS_SUCCESS;
}

NTSTATUS MiValidateDriverSigning(PSECTION Section, PCUNICODE_STRING FileName)
{
    HOST_CHECK(Section == (PSECTION)FakeSection && FileName->Length != 0);
    return STATUS_SUCCESS;
}

NTSTATUS MiReserveSystemImage(PMI_SYSTEM System, ULONG PageCount, PULONG64 Base)
{
    (void)System;
    HOST_CHECK(PageCount == TEST_IMAGE_SIZE >> PAGE_SHIFT);
    *Base = (ULONG64)(ULONG_PTR)TargetImage;
    return STATUS_SUCCESS;
}

NTSTATUS MiSystemCommitPages(PMI_SYSTEM System, ULONG64 VirtualAddress, ULONG Count, ULONG Protection)
{
    (void)System; (void)Protection;
    HOST_CHECK(VirtualAddress == (ULONG64)(ULONG_PTR)TargetImage && Count == TEST_IMAGE_SIZE >> PAGE_SHIFT);
    return STATUS_SUCCESS;
}

NTSTATUS MiWaitForMemory(NTSTATUS Status, PULONG Attempts)
{
    (void)Attempts;
    HOST_CHECK(Status != STATUS_NO_MEMORY);
    return STATUS_UNSUCCESSFUL;
}

BOOLEAN MiSystemImagesContain(PMI_SYSTEM System, ULONG64 VirtualAddress, ULONG64 PageCount)
{
    (void)System; (void)VirtualAddress; (void)PageCount;
    return FALSE;
}

ULONG NTAPI LdrRelocateImageWithBias(PVOID BaseAddress, LONGLONG AdditionalBias, PCSTR LoaderName, ULONG Success,
                                     ULONG Conflict, ULONG Invalid)
{
    (void)AdditionalBias; (void)LoaderName; (void)Success; (void)Conflict; (void)Invalid;
    HOST_CHECK(BaseAddress == TargetImage);
    return RelocateStatus;
}

VOID NTAPI KeStackAttachProcess(PRKPROCESS Process, PRKAPC_STATE ApcState) { (void)Process; (void)ApcState; }
VOID NTAPI KeUnstackDetachProcess(PRKAPC_STATE ApcState) { (void)ApcState; }
NTSTATUS NTAPI ZwUnmapViewOfSection(HANDLE ProcessHandle, PVOID BaseAddress)
{
    (void)ProcessHandle; (void)BaseAddress;
    return STATUS_SUCCESS;
}
BOOLEAN NTAPI MmIsSessionAddress(PVOID Address) { (void)Address; return FALSE; }
VOID NTAPI DbgLoadImageSymbols(PSTRING Name, PVOID Base, ULONG_PTR ProcessId) { (void)Name; (void)Base; (void)ProcessId; }
VOID NTAPI DbgUnLoadImageSymbols(PSTRING Name, PVOID Base, ULONG_PTR ProcessId) { (void)Name; (void)Base; (void)ProcessId; }

VOID MiLockSystemImages(VOID)
{
    HOST_CHECK(MmSystemLoadLock.OwnerThread == NULL);
    (KeEnterCriticalRegion)();
    MmSystemLoadLock.OwnerThread = KeGetCurrentThread();
}

VOID MiUnlockSystemImages(VOID)
{
    HOST_CHECK(MmSystemLoadLock.OwnerThread == KeGetCurrentThread());
    MmSystemLoadLock.OwnerThread = NULL;
    (KeLeaveCriticalRegion)();
}

PKLDR_DATA_TABLE_ENTRY MiFindSystemImage(PCUNICODE_STRING Name, BOOLEAN MatchFullName)
{
    (void)Name; (void)MatchFullName;
    return NULL;
}

VOID MiPublishSystemImage(PKLDR_DATA_TABLE_ENTRY Entry)
{
    InsertTailList(&Published, &Entry->InLoadOrderLinks);
}

VOID MiWithdrawSystemImage(PKLDR_DATA_TABLE_ENTRY Entry)
{
    RemoveEntryList(&Entry->InLoadOrderLinks);
    Entry->InLoadOrderLinks.Flink = NULL;
    Entry->InLoadOrderLinks.Blink = NULL;
}

NTSTATUS MiBindImports(PVOID ImageBase, PCUNICODE_STRING ImageName, PCUNICODE_STRING Directory, PVOID *ImportList)
{
    (void)ImageBase; (void)ImageName; (void)Directory;
    *ImportList = MM_SYSLDR_NO_IMPORTS;
    return BindStatus;
}

VOID MiDropImportReferences(PVOID ImportList) { (void)ImportList; }
VOID MiFreeImportList(PVOID ImportList) { (void)ImportList; }

static NTSTATUS Load(PVOID *Module)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\??\\C:\\test\\image.sys");
    PVOID Base = NULL;

    BuildImage();
    SectionReferences = 0;
    FileCloses = 0;
    *Module = NULL;
    return MmLoadSystemImage(&Name, NULL, NULL, 0, Module, &Base);
}

#include "../mm/unloaded.h"

int main(void)
{
    PKLDR_DATA_TABLE_ENTRY Entry;
    PVOID Module;
    NTSTATUS Status;

    InitializeListHead(&Published);
    MmEnforceWriteProtection = FALSE;

    RelocateStatus = STATUS_SUCCESS;
    BindStatus = STATUS_SUCCESS;
    UnloadWithoutRecord(TRUE);
    UnloadWithoutRecord(FALSE);
    HostSetSystemTime(0x1234567887654321ULL);
    HostSetInterruptTime(0x100000001ULL);
    Status = Load(&Module);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "load failed with %#x", Status);
    Entry = Module;
    HOST_CHECK(Entry != NULL && Entry->DllBase == TargetImage);
    HOST_CHECK_MSG(Entry != NULL && Entry->SectionPointer == FakeSection, "the loaded image has no section");
    HOST_CHECK_MSG(SectionReferences == 1, "the loaded image holds %d section references", SectionReferences);
    HOST_CHECK(FileCloses == 1);
    if (NT_SUCCESS(Status) && Entry != NULL)
    {
        Entry->LoadCount++;
        HOST_CHECK(MmUnloadSystemImage(Module) == STATUS_SUCCESS);
        HOST_CHECK(Entry->LoadCount == 1 && SectionReferences == 1);
        HOST_CHECK(MmUnloadedDrivers == NULL && MmLastUnloadedDrivers == NULL);
        HOST_CHECK(MmUnloadSystemImage(Module) == STATUS_SUCCESS);
        HOST_CHECK(MmUnloadedDrivers != NULL);
    }
    HOST_CHECK_MSG(SectionReferences == 0, "the unloaded image left %d section references", SectionReferences);
    HOST_CHECK(IsListEmpty(&Published));

    RelocateStatus = STATUS_INVALID_IMAGE_FORMAT;
    Status = Load(&Module);
    HOST_CHECK(Status == STATUS_INVALID_IMAGE_FORMAT && Module == NULL);
    HOST_CHECK_MSG(SectionReferences == 0, "a failed relocation left %d section references", SectionReferences);
    HOST_CHECK(FileCloses == 1);

    RelocateStatus = STATUS_SUCCESS;
    BindStatus = STATUS_DLL_NOT_FOUND;
    Status = Load(&Module);
    HOST_CHECK(Status == STATUS_DLL_NOT_FOUND && Module == NULL);
    HOST_CHECK_MSG(SectionReferences == 0, "a failed import left %d section references", SectionReferences);
    HOST_CHECK(IsListEmpty(&Published));
    BindStatus = STATUS_SUCCESS;
    CheckUnloadedDrivers();
    return HOST_CHECK_DONE();
}
