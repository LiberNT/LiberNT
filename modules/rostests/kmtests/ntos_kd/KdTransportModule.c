/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The debugger transport among the loaded modules: its sections, relocations and packet routines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#include <ndk/exfuncs.h>
#include <ndk/ldrtypes.h>
#include <ndk/rtlfuncs.h>

static
BOOLEAN
HasExport(
    _In_ PUCHAR Base,
    _In_ PCSTR Name)
{
    PIMAGE_EXPORT_DIRECTORY Exports;
    PULONG Names;
    ULONG Size, i;

    Exports = RtlImageDirectoryEntryToData(Base, TRUE, IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
    if (Exports == NULL)
        return FALSE;

    Names = (PULONG)(Base + Exports->AddressOfNames);
    for (i = 0; i < Exports->NumberOfNames; i++)
    {
        if (strcmp((PCSTR)Base + Names[i], Name) == 0)
            return TRUE;
    }
    return FALSE;
}

static
VOID
CheckTransport(
    _In_ PRTL_PROCESS_MODULE_INFORMATION Module)
{
    const ULONG DataAccess = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    const ULONG Checked = DataAccess | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_DISCARDABLE;
    PUCHAR Base = Module->ImageBase;
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(Base);
    PIMAGE_SECTION_HEADER Section, Data = NULL;
    ULONG i;

    ok(Headers != NULL, "%s has no headers\n", Module->FullPathName);
    if (Headers == NULL)
        return;

    Section = IMAGE_FIRST_SECTION(Headers);
    for (i = 0; i < Headers->FileHeader.NumberOfSections; i++)
    {
        if (strncmp((PCSTR)Section[i].Name, ".data", IMAGE_SIZEOF_SHORT_NAME) == 0)
            Data = &Section[i];
    }

    ok(Data != NULL, "%s has no data section\n", Module->FullPathName);
    if (Data != NULL)
    {
        ok(Data->Misc.VirtualSize != 0, "%s has an empty data section\n", Module->FullPathName);
        ok(Data->VirtualAddress + Data->Misc.VirtualSize <= Module->ImageSize, "%s ends inside its data section\n",
           Module->FullPathName);
        ok_eq_hex(Data->Characteristics & Checked, DataAccess);
        ok(MmIsAddressValid(Base + Data->VirtualAddress), "%s has no data in memory\n", Module->FullPathName);
    }

    ok(Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size != 0, "%s has no relocations\n",
       Module->FullPathName);
    ok(HasExport(Base, "KdSendPacket"), "%s does not export KdSendPacket\n", Module->FullPathName);
    ok(HasExport(Base, "KdReceivePacket"), "%s does not export KdReceivePacket\n", Module->FullPathName);
}

START_TEST(KdTransportModule)
{
    static const PCSTR Transports[] = { "kdcom.dll", "kd.dll", "kdnet.dll", "kdusb.dll", "kdhvcom.dll" };
    PRTL_PROCESS_MODULES Modules;
    ULONG Size = 0, Found = 0, i, k;
    NTSTATUS Status;
    PCSTR Name;

    Status = ZwQuerySystemInformation(SystemModuleInformation, NULL, 0, &Size);
    ok_eq_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    Size += 16 * sizeof(RTL_PROCESS_MODULE_INFORMATION);
    Modules = ExAllocatePoolWithTag(PagedPool, Size, 'mTdK');
    if (skip(Modules != NULL, "No memory for the module list\n"))
        return;

    Status = ZwQuerySystemInformation(SystemModuleInformation, Modules, Size, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (i = 0; NT_SUCCESS(Status) && i < Modules->NumberOfModules; i++)
    {
        Name = (PCSTR)Modules->Modules[i].FullPathName + Modules->Modules[i].OffsetToFileName;
        for (k = 0; k < RTL_NUMBER_OF(Transports); k++)
        {
            if (_stricmp(Name, Transports[k]) != 0)
                continue;
            trace("%s\n", Modules->Modules[i].FullPathName);
            Found++;
            CheckTransport(&Modules->Modules[i]);
            break;
        }
    }
    ok_eq_ulong(Found, 1UL);
    ExFreePoolWithTag(Modules, 'mTdK');
}
