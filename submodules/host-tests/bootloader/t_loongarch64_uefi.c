/*
 * PROJECT:     LiberNT boot loader host tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Exercise the firmware handoff and memory map failure paths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <string.h>
#define EfiMain BootManagerMain
#include "bootmgr.c"
#undef EfiMain
#define EfiMain WinloadMain
#include "winload.c"
#undef EfiMain

_Static_assert(EFI_IMAGE_MACHINE_TYPE_SUPPORTED(0x6264), "UEFI must accept LoongArch64 images");
_Static_assert(!EFI_IMAGE_MACHINE_TYPE_SUPPORTED(EFI_IMAGE_MACHINE_IA32), "IA32 is not native");
_Static_assert(!EFI_IMAGE_MACHINE_CROSS_TYPE_SUPPORTED(EFI_IMAGE_MACHINE_X64), "No x64 cross-loading");
_Static_assert(CPU_STACK_ALIGNMENT == 16, "LoongArch64 stack alignment");

typedef UINTN ULONG_PTR, *PULONG_PTR;
#define NTAPI
#define _In_reads_(n)
#define _Out_
typedef INT32 NTSTATUS;
typedef UINT32 ULONG;
typedef struct _TIME_FIELDS *PTIME_FIELDS;
typedef struct _LOADER_PARAMETER_BLOCK *PLOADER_PARAMETER_BLOCK;
#define ASSERT(expr) assert(expr)
#define C_ASSERT(expr) _Static_assert(expr, #expr)
#include <halefi.h>
#include "la64_efi_call.h"

static ULONG_PTR
TestRuntimeService(ULONG_PTR First, ULONG_PTR Second, ULONG_PTR Third, ULONG_PTR Fourth, ULONG_PTR Fifth)
{
    assert(First == 0x100000001ULL);
    assert(Second == 2);
    assert(Third == 3);
    assert(Fourth == 4);
    assert(Fifth == 0x500000005ULL);
    return EFI_DEVICE_ERROR;
}

static VOID
CheckRuntimeCall(VOID)
{
    const ULONG_PTR Arguments[HALP_EFI_ARGUMENTS] = {0x100000001ULL, 2, 3, 4, 0x500000005ULL};
    ULONG_PTR Status = EFI_SUCCESS;
    BOOLEAN Returned = HalpArchCallEfiRuntime(TestRuntimeService, Arguments, &Status);

    assert(Returned);
    assert(Status == EFI_DEVICE_ERROR);
}

const UINT8 __ImageBase = 0;
static EFI_DEVICE_PATH_PROTOCOL Volume[] = {{1, 1, {4, 0}}, {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, {4, 0}}};
static UINT64 Buffer[128];
static UINTN Calls, Outstanding, Starts, Unloads;
static EFI_STATUS LoadResult, ReleaseResult, StartResult;
static BOOLEAN FailAllocation;
static EFI_STATUS LoaderResult;
static UINTN LoaderStarts;

EFI_STATUS
OslStart(EFI_HANDLE Handle, EFI_SYSTEM_TABLE *System)
{
    assert(Handle && System && !Outstanding && Calls == 3);
    ++LoaderStarts;
    return LoaderResult;
}

static EFI_MEMORY_DESCRIPTOR Region;
static UINTN ExtraSize;
static UINT32 MapVersion;
static EFI_LOADED_IMAGE_PROTOCOL Application, Manager;

static EFI_STATUS
Print(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Output, CHAR16 *Text)
{
    assert(Output && Text);
    return EFI_SUCCESS;
}

static EFI_STATUS
Allocate(EFI_MEMORY_TYPE Type, UINTN Size, VOID **Pool)
{
    assert(Type == EfiLoaderData && !Outstanding && Size <= sizeof(Buffer));
    if (FailAllocation)
        return EFI_OUT_OF_RESOURCES;
    *Pool = Buffer;
    ++Outstanding;
    return EFI_SUCCESS;
}

static EFI_STATUS
Release(VOID *Pool)
{
    assert(Pool == Buffer && Outstanding == 1);
    if (EFI_ERROR(ReleaseResult))
        return ReleaseResult;
    --Outstanding;
    return EFI_SUCCESS;
}

static EFI_STATUS
ReadMap(UINTN *Size, EFI_MEMORY_DESCRIPTOR *Map, UINTN *Key, UINTN *Stride, UINT32 *Version)
{
    UINTN Capacity = *Size;

    ++Calls;
    assert(Calls <= 3);
    *Key = Calls;
    *Version = MapVersion;
    *Stride = sizeof(Region) + 8;
    *Size = (Calls == 1 ? 1 : 4) * *Stride + ExtraSize;
    if (*Size > Capacity)
        return EFI_BUFFER_TOO_SMALL;

    assert(Map && Outstanding);
    for (UINTN Index = 0; Index < 4; ++Index)
    {
        EFI_MEMORY_DESCRIPTOR *Entry = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Index * *Stride);
        *Entry = Region;
        if (Index != 0)
        {
            Entry->Type = EfiReservedMemoryType;
            Entry->PhysicalStart = Index * EFI_PAGE_SIZE;
            Entry->NumberOfPages = 1;
        }
    }
    return EFI_SUCCESS;
}

static EFI_STATUS
HandleProtocol(EFI_HANDLE Handle, EFI_GUID *Guid, VOID **Result)
{
    if (OslEqualGuid(Guid, &LoadedImageGuid))
    {
        if (Handle != &Application && Handle != &Manager)
            return EFI_INVALID_PARAMETER;
        *Result = Handle;
        return EFI_SUCCESS;
    }

    assert(Handle == Volume && OslEqualGuid(Guid, &DevicePathGuid));
    *Result = Volume;
    return EFI_SUCCESS;
}

static VOID
Copy(VOID *Destination, VOID *Source, UINTN Length)
{
    memcpy(Destination, Source, Length);
}

static EFI_STATUS
Load(BOOLEAN Policy, EFI_HANDLE Parent, EFI_DEVICE_PATH_PROTOCOL *Path,
     VOID *Source, UINTN Size, EFI_HANDLE *Child)
{
    EFI_DEVICE_PATH_PROTOCOL *File = Path + 1;
    UINTN Bytes = sizeof(*File) + sizeof(LoaderName);

    assert(!Policy && Parent == &__ImageBase && !Source && !Size);
    assert(memcmp(Path, Volume, sizeof(*Path)) == 0);
    assert(File->Type == MEDIA_DEVICE_PATH && File->SubType == MEDIA_FILEPATH_DP);
    assert(File->Length[0] == Bytes && !File->Length[1]);
    assert(memcmp(File + 1, LoaderName, sizeof(LoaderName)) == 0);
    assert(memcmp((UINT8 *)File + Bytes, Volume + 1, sizeof(*File)) == 0);
    if (LoadResult != EFI_NOT_FOUND)
        *Child = Volume;
    return LoadResult;
}

static EFI_STATUS
Start(EFI_HANDLE Child, UINTN *Size, CHAR16 **Data)
{
    assert(Child == Volume && !Size && !Data && !Outstanding);
    ++Starts;
    return StartResult;
}

static EFI_STATUS
Unload(EFI_HANDLE Child)
{
    assert(Child == Volume);
    ++Unloads;
    return EFI_SUCCESS;
}

int
main(void)
{
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL Console = {.OutputString = Print};
    EFI_BOOT_SERVICES Boot = {.AllocatePool = Allocate, .FreePool = Release, .GetMemoryMap = ReadMap,
                              .HandleProtocol = HandleProtocol, .CopyMem = Copy, .LoadImage = Load,
                              .StartImage = Start, .UnloadImage = Unload};
    EFI_SYSTEM_TABLE System = {.BootServices = &Boot, .ConOut = &Console};
    EFI_CONFIGURATION_TABLE Table = {.VendorGuid = EFI_ACPI_20_TABLE_GUID, .VendorTable = Buffer};
    EFI_GUID FdtGuid = FDT_TABLE_GUID;
    EFI_HANDLE Parent = (VOID *)&__ImageBase;
    const CHAR16 BootPath[] = L"\\EFI\\BOOT\\BOOTLOONGARCH64.EFI";

    CheckRuntimeCall();
    assert(sizeof(BootPath) == sizeof(EFI_REMOVABLE_MEDIA_FILE_NAME));
    assert(memcmp(BootPath, EFI_REMOVABLE_MEDIA_FILE_NAME, sizeof(BootPath)) == 0);
    assert(OslFindTables(&System) == EFI_COMPROMISED_DATA);
    System.ConfigurationTable = &Table;
    assert(OslFindTables(&System) == EFI_NOT_FOUND);
    System.NumberOfTableEntries = 1;
    assert(OslFindTables(&System) == EFI_SUCCESS);
    Table.VendorGuid = FdtGuid;
    assert(OslFindTables(&System) == EFI_SUCCESS);
    for (UINTN Index = 0; Index < sizeof(FdtGuid); ++Index)
    {
        ((UINT8 *)&Table.VendorGuid)[Index] ^= 1;
        assert(OslFindTables(&System) == EFI_NOT_FOUND);
        Table.VendorGuid = FdtGuid;
    }

    Region.Type = EfiConventionalMemory;
    Region.NumberOfPages = 1;
    MapVersion = EFI_MEMORY_DESCRIPTOR_VERSION;
    Application.ImageBase = Buffer;
    Application.ImageSize = sizeof(__ImageBase);
    Application.SystemTable = &System;
    Application.DeviceHandle = Volume;
    Application.ParentHandle = &Manager;
    Manager.ImageBase = Buffer;
    assert(WinloadMain(&Application, &System) == EFI_INVALID_PARAMETER);
    System.Hdr.Signature = EFI_SYSTEM_TABLE_SIGNATURE;
    assert(WinloadMain(&Application, &System) == EFI_INVALID_PARAMETER);
    Boot.Hdr.Signature = EFI_BOOT_SERVICES_SIGNATURE;
    assert(WinloadMain(&Application, &System) == EFI_LOAD_ERROR);
    Application.ImageBase = Parent;
    Manager.DeviceHandle = Buffer;
    assert(WinloadMain(&Application, &System) == EFI_LOAD_ERROR);
    Manager.DeviceHandle = Volume;
    Manager.ImageBase = Parent;
    assert(WinloadMain(&Application, &System) == EFI_LOAD_ERROR);
    assert(Calls == 0 && !LoaderStarts);
    Manager.ImageBase = Buffer;
    assert(WinloadMain(&Application, &System) == EFI_SUCCESS);
    assert(Calls == 3 && !Outstanding && LoaderStarts == 1);
    Calls = 0;
    LoaderResult = EFI_LOAD_ERROR;
    assert(WinloadMain(&Application, &System) == EFI_LOAD_ERROR);
    assert(Calls == 3 && !Outstanding && LoaderStarts == 2);
    Calls = 0;
    ExtraSize = 1;
    assert(OslReadMemoryMap(&System) == EFI_COMPROMISED_DATA && !Outstanding);
    ExtraSize = 0;
    Calls = 0;
    ++MapVersion;
    assert(OslReadMemoryMap(&System) == EFI_COMPROMISED_DATA && !Outstanding);
    MapVersion = EFI_MEMORY_DESCRIPTOR_VERSION;
    Calls = 0;
    Region.PhysicalStart = 1;
    assert(OslReadMemoryMap(&System) == EFI_COMPROMISED_DATA && !Outstanding);
    Calls = 0;
    Region.PhysicalStart = MAX_ADDRESS & ~(UINT64)EFI_PAGE_MASK;
    Region.NumberOfPages = 2;
    assert(OslReadMemoryMap(&System) == EFI_COMPROMISED_DATA && !Outstanding);
    Calls = 0;
    Region.NumberOfPages = 1;
    Region.Type = EfiReservedMemoryType;
    assert(OslReadMemoryMap(&System) == EFI_OUT_OF_RESOURCES && !Outstanding);
    Calls = 0;
    FailAllocation = 1;
    assert(OslReadMemoryMap(&System) == EFI_OUT_OF_RESOURCES && !Outstanding);
    assert(BlStartLoader(Parent, &System, Volume) == EFI_OUT_OF_RESOURCES && !Outstanding);
    FailAllocation = 0;

    Volume[0].Length[0] = 0;
    assert(BlStartLoader(Parent, &System, Volume) == EFI_COMPROMISED_DATA);
    Volume[0].Length[0] = 4;
    LoadResult = EFI_NOT_FOUND;
    assert(BlStartLoader(Parent, &System, Volume) == EFI_NOT_FOUND && !Outstanding);
    LoadResult = EFI_SECURITY_VIOLATION;
    assert(BlStartLoader(Parent, &System, Volume) == EFI_SECURITY_VIOLATION && !Outstanding);
    assert(Unloads == 1 && !Starts);
    LoadResult = EFI_SUCCESS;
    assert(BlStartLoader(Parent, &System, Volume) == EFI_SUCCESS);
    assert(Starts == 1 && Unloads == 1 && !Outstanding);
    StartResult = EFI_LOAD_ERROR;
    assert(BlStartLoader(Parent, &System, Volume) == EFI_LOAD_ERROR);
    assert(Starts == 2 && Unloads == 1 && !Outstanding);
    ReleaseResult = EFI_INVALID_PARAMETER;
    assert(BlStartLoader(Parent, &System, Volume) == EFI_INVALID_PARAMETER);
    assert(Starts == 2 && Unloads == 2 && Outstanding == 1);
    ReleaseResult = EFI_SUCCESS;
    assert(Release(Buffer) == EFI_SUCCESS);
    assert(!Outstanding);
    return 0;
}
