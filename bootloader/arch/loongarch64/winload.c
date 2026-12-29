/*
 * PROJECT:     LiberNT boot loader
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Discover the LoongArch64 firmware tables and physical memory map
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "firmware.h"
#include <Acpi.h>
#include <Fdt.h>

static BOOLEAN
OslEqualGuid(const EFI_GUID *Left, const EFI_GUID *Right)
{
    UINTN Index;

    for (Index = 0; Index < sizeof(*Left); ++Index)
    {
        if (((const UINT8 *)Left)[Index] != ((const UINT8 *)Right)[Index])
            return 0;
    }
    return 1;
}

static EFI_STATUS
OslFindTables(EFI_SYSTEM_TABLE *System)
{
    static const EFI_GUID AcpiGuid = EFI_ACPI_20_TABLE_GUID;
    static const EFI_GUID FdtGuid = FDT_TABLE_GUID;
    VOID *Acpi = NULL, *Fdt = NULL;
    UINTN Index;

    if (!System->ConfigurationTable || System->NumberOfTableEntries > MAX_ADDRESS / sizeof(EFI_CONFIGURATION_TABLE))
        return EFI_COMPROMISED_DATA;

    for (Index = 0; Index < System->NumberOfTableEntries; ++Index)
    {
        EFI_CONFIGURATION_TABLE *Entry = &System->ConfigurationTable[Index];

        if (OslEqualGuid(&Entry->VendorGuid, &AcpiGuid))
            Acpi = Entry->VendorTable;
        else if (OslEqualGuid(&Entry->VendorGuid, &FdtGuid))
            Fdt = Entry->VendorTable;
    }

    if (!Acpi && !Fdt)
        return EFI_NOT_FOUND;

    BlPrint(System, L"LA64 firmware tables ACPI=");
    BlPrintHex(System, (UINTN)Acpi);
    BlPrint(System, L" FDT=");
    BlPrintHex(System, (UINTN)Fdt);
    BlPrint(System, L"\r\n");
    return EFI_SUCCESS;
}

static EFI_STATUS
OslReadMemoryMap(EFI_SYSTEM_TABLE *System)
{
    EFI_BOOT_SERVICES *Boot = System->BootServices;
    EFI_MEMORY_DESCRIPTOR *Map = NULL;
    UINTN Size = 0, Key, Stride = 0, Offset, Capacity = 0;
    UINT32 Version;
    UINT64 FreePages = 0;
    EFI_STATUS Status;

    for (;;)
    {
        Size = Capacity;
        Status = Boot->GetMemoryMap(&Size, Map, &Key, &Stride, &Version);
        if (Status != EFI_BUFFER_TOO_SMALL)
            break;

        if (Map)
        {
            Status = Boot->FreePool(Map);
            if (EFI_ERROR(Status))
                return Status;
            Map = NULL;
        }

        if (Size <= Capacity || Stride < sizeof(*Map) || Stride > (MAX_ADDRESS - Size) / 2)
            return EFI_COMPROMISED_DATA;

        Capacity = Size + 2 * Stride;
        Status = Boot->AllocatePool(EfiLoaderData, Capacity, (VOID **)&Map);
        if (EFI_ERROR(Status))
            return Status;
    }

    if (EFI_ERROR(Status))
        goto Done;

    if (!Map || Size > Capacity || !Size || Stride < sizeof(*Map) ||
        Stride % _Alignof(EFI_MEMORY_DESCRIPTOR) || Size % Stride ||
        Version != EFI_MEMORY_DESCRIPTOR_VERSION)
    {
        Status = EFI_COMPROMISED_DATA;
        goto Done;
    }

    for (Offset = 0; Offset < Size; Offset += Stride)
    {
        EFI_MEMORY_DESCRIPTOR *Entry = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Offset);

        if (!Entry->NumberOfPages || (Entry->PhysicalStart & EFI_PAGE_MASK) ||
            Entry->NumberOfPages - 1 > ((MAX_ADDRESS - Entry->PhysicalStart) >> EFI_PAGE_SHIFT))
        {
            Status = EFI_COMPROMISED_DATA;
            goto Done;
        }

        if (Entry->Type == EfiConventionalMemory)
        {
            if (Entry->NumberOfPages > (MAX_ADDRESS >> EFI_PAGE_SHIFT) - FreePages)
            {
                Status = EFI_COMPROMISED_DATA;
                goto Done;
            }
            FreePages += Entry->NumberOfPages;
        }
    }

    if (!FreePages)
    {
        Status = EFI_OUT_OF_RESOURCES;
        goto Done;
    }

    BlPrint(System, L"LA64 memory map descriptors=");
    BlPrintHex(System, Size / Stride);
    BlPrint(System, L" free pages=");
    BlPrintHex(System, FreePages);
    BlPrint(System, L"\r\n");

Done:
    if (Map)
    {
        EFI_STATUS FreeStatus = Boot->FreePool(Map);
        if (!EFI_ERROR(Status))
            Status = FreeStatus;
    }
    return Status;
}

EFI_STATUS
EFIAPI
EfiMain(EFI_HANDLE Handle, EFI_SYSTEM_TABLE *System)
{
    EFI_LOADED_IMAGE_PROTOCOL *Image, *Parent;
    EFI_STATUS Status;

    Status = BlCheckImage(Handle, System, &Image);
    if (EFI_ERROR(Status))
        return Status;

    Status = System->BootServices->HandleProtocol(Image->ParentHandle, &LoadedImageGuid, (VOID **)&Parent);
    if (EFI_ERROR(Status))
        return Status;
    if (!Parent || Parent->DeviceHandle != Image->DeviceHandle || Parent->ImageBase == Image->ImageBase)
        return EFI_LOAD_ERROR;

    BlPrint(System, L"LA64 winload LiberNT base=");
    BlPrintHex(System, (UINTN)Image->ImageBase);
    BlPrint(System, L"\r\n");
    Status = OslFindTables(System);
    if (EFI_ERROR(Status))
        return Status;
    Status = OslReadMemoryMap(System);
    if (EFI_ERROR(Status))
        return Status;

    Status = OslStart(Handle, System);
    if (EFI_ERROR(Status))
        return Status;

    BlPrint(System, L"LA64 loader ready\r\n");
    return EFI_SUCCESS;
}
