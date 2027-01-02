/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     With Secure Boot on, the loader maps only the images that the shim accepts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/uefi/platform.c"
#include <bl.h>
#include <hostcheck.h>

#define FILE_SIZE   1024
#define IMAGE_SIZE  8192
#define BODY        512
#define BODY_RVA    4096

/* From shim.h and lib/guid.c of shim 16.1 */
static const EFI_GUID ShimGuid = {0x605DAB50, 0xE046, 0x4300, {0xAB, 0xB6, 0x3D, 0xD8, 0x10, 0xDD, 0x8B, 0x23}};
static const EFI_GUID GlobalGuid = EFI_GLOBAL_VARIABLE;

static UCHAR File[FILE_SIZE] __attribute__((aligned(16)));
static UCHAR Mapped[IMAGE_SIZE] __attribute__((aligned(4096)));
static ULONG Verified, FilesFreed, Allocations;
static EFI_STATUS SecureBootStatus, VerifyStatus;
static UINT8 SecureBoot;
static BOOLEAN ShimPresent;

static EFI_RUNTIME_SERVICES RuntimeServices;
static EFI_BOOT_SERVICES BootServices;
static EFI_SYSTEM_TABLE SystemTable = {.RuntimeServices = &RuntimeServices, .BootServices = &BootServices};

EFI_SYSTEM_TABLE* GlobalSystemTable = &SystemTable;
volatile BOOLEAN BootServicesExitedFlag;

static EFI_STATUS FW_SHIM_API Verify(VOID *Buffer, UINT32 Size)
{
    HOST_CHECK(Buffer == File && Size == sizeof(File));
    HOST_CHECK(Allocations == 0);
    Verified++;
    return VerifyStatus;
}

static FW_SHIM_LOCK ShimLock = {Verify};

static EFI_STATUS EFIAPI GetVariable(CHAR16 *Name, EFI_GUID *Guid, UINT32 *Attributes, UINTN *Size, VOID *Data)
{
    HOST_CHECK(!memcmp(Name, L"SecureBoot", sizeof(L"SecureBoot")) && !memcmp(Guid, &GlobalGuid, sizeof(*Guid)));
    HOST_CHECK(*Size >= 1);
    if (SecureBootStatus == EFI_SUCCESS)
    {
        *Size = 1;
        *(UINT8 *)Data = SecureBoot;
    }
    return SecureBootStatus;
}

static EFI_STATUS EFIAPI LocateProtocol(EFI_GUID *Guid, VOID *Registration, VOID **Interface)
{
    HOST_CHECK(!memcmp(Guid, &ShimGuid, sizeof(*Guid)) && Registration == NULL);
    if (!ShimPresent)
        return EFI_NOT_FOUND;
    *Interface = &ShimLock;
    return EFI_SUCCESS;
}

PVOID FsReadFileA(PDK_DEVICE Device, PCSTR Path, PULONG Size)
{
    *Size = sizeof(File);
    return File;
}

VOID FwFreePages(PVOID Memory, SIZE_T Size)
{
    HOST_CHECK(Memory == File && Size == sizeof(File));
    FilesFreed++;
}

PVOID MmAllocateMemoryWithType(SIZE_T Size, TYPE_OF_MEMORY Type)
{
    HOST_CHECK(Size == sizeof(Mapped));
    Allocations++;
    return Mapped;
}

VOID MmFreeMemory(PVOID Memory) { Allocations--; }
PVOID PaToVa(PVOID Pa) { return Pa; }
VOID FwPrint(PCWSTR Format, ...) { }

PIMAGE_NT_HEADERS NTAPI RtlImageNtHeader(PVOID Base)
{
    return (PIMAGE_NT_HEADERS)((PUCHAR)Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
}

NTSTATUS NTAPI RtlImageNtHeaderEx(ULONG Flags, PVOID Base, ULONG64 Size, PIMAGE_NT_HEADERS *Headers)
{
    *Headers = RtlImageNtHeader(Base);
    return STATUS_SUCCESS;
}

static PVOID Load(EFI_STATUS VariableStatus, UINT8 Mode, BOOLEAN Shim, EFI_STATUS Verdict)
{
    memset(Mapped, 0, sizeof(Mapped));
    Verified = FilesFreed = Allocations = 0;
    SecureBootStatus = VariableStatus;
    SecureBoot = Mode;
    ShimPresent = Shim;
    VerifyStatus = Verdict;
    return PeLoadImage(NULL, "ntoskrnl.exe", LoaderSystemCode);
}

static void Build(void)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)File;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(File + sizeof(*Dos));
    PIMAGE_SECTION_HEADER Section;

    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = sizeof(*Dos);
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_NATIVE;
    Nt->FileHeader.NumberOfSections = 1;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(Nt->OptionalHeader);
    Nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE;
    Nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Nt->OptionalHeader.ImageBase = (ULONG_PTR)Mapped;
    Nt->OptionalHeader.SizeOfImage = sizeof(Mapped);
    Nt->OptionalHeader.SizeOfHeaders = BODY;
    Nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Section = IMAGE_FIRST_SECTION(Nt);
    Section->Misc.VirtualSize = BODY;
    Section->VirtualAddress = BODY_RVA;
    Section->SizeOfRawData = BODY;
    Section->PointerToRawData = BODY;
    File[BODY] = 0x5A;
}

int main(void)
{
    RuntimeServices.GetVariable = GetVariable;
    BootServices.LocateProtocol = LocateProtocol;
    Build();

    HOST_CHECK_MSG(Load(EFI_SUCCESS, 1, TRUE, EFI_SECURITY_VIOLATION) == NULL, "a refused image is not loaded");
    HOST_CHECK(Verified == 1 && FilesFreed == 1 && Allocations == 0 && Mapped[BODY_RVA] == 0);

    HOST_CHECK_MSG(Load(EFI_SUCCESS, 1, TRUE, EFI_SUCCESS) == Mapped, "an accepted image is loaded");
    HOST_CHECK(Verified == 1 && FilesFreed == 1 && Mapped[BODY_RVA] == 0x5A);

    HOST_CHECK_MSG(Load(EFI_DEVICE_ERROR, 0, TRUE, EFI_SECURITY_VIOLATION) == NULL, "an unreadable mode counts as on");
    HOST_CHECK(Verified == 1 && FilesFreed == 1 && Allocations == 0);

    HOST_CHECK_MSG(Load(EFI_SUCCESS, 0, TRUE, EFI_SECURITY_VIOLATION) == Mapped, "nothing is asked with Secure Boot off");
    HOST_CHECK(Verified == 0 && FilesFreed == 1);

    HOST_CHECK_MSG(Load(EFI_NOT_FOUND, 0, TRUE, EFI_SECURITY_VIOLATION) == Mapped, "nothing is asked without Secure Boot");
    HOST_CHECK(Verified == 0 && FilesFreed == 1);

    HOST_CHECK_MSG(Load(EFI_SUCCESS, 1, FALSE, EFI_SUCCESS) == Mapped, "a start without a shim keeps working");
    HOST_CHECK(Verified == 0 && FilesFreed == 1);
    return HOST_CHECK_DONE();
}
