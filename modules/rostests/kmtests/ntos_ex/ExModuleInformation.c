/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SystemModuleInformation compared with the loaded kernel and three drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#include <ndk/exfuncs.h>
#include <ndk/ldrtypes.h>
#include <ndk/rtltypes.h>

static
VOID
CheckModule(
    _In_ PRTL_PROCESS_MODULE_INFORMATION Info,
    _In_ PKLDR_DATA_TABLE_ENTRY Module,
    _In_ ULONG Index)
{
    CHAR Buffer[sizeof(Info->FullPathName)];
    ANSI_STRING Path;
    PCHAR Separator;
    UCHAR Unwritten[sizeof(PVOID)];
    NTSTATUS Status;

    RtlFillMemory(Unwritten, sizeof(Unwritten), 0x55);
    ok(RtlEqualMemory(&Info->Section, Unwritten, sizeof(Unwritten)), "Section overwritten for %wZ\n", &Module->BaseDllName);
    ok(RtlEqualMemory(&Info->MappedBase, Unwritten, sizeof(Unwritten)), "MappedBase overwritten for %wZ\n", &Module->BaseDllName);
    ok_eq_pointer(Info->ImageBase, Module->DllBase);
    ok_eq_ulong(Info->ImageSize, Module->SizeOfImage);
    ok_eq_hex(Info->Flags, Module->Flags);
    ok_eq_uint(Info->LoadOrderIndex, Index);
    ok_eq_uint(Info->InitOrderIndex, 0);
    ok_eq_uint(Info->LoadCount, Module->LoadCount);

    Path.Buffer = Buffer;
    Path.Length = 0;
    Path.MaximumLength = sizeof(Buffer);
    Status = RtlUnicodeStringToAnsiString(&Path, &Module->FullDllName, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ok(RtlEqualMemory(Info->FullPathName, Buffer, Path.Length + 1), "Incorrect path for %wZ\n", &Module->BaseDllName);
    Separator = strrchr(Buffer, '\\');
    ok_eq_uint(Info->OffsetToFileName, Separator ? (USHORT)(Separator + 1 - Buffer) : 0);
}

START_TEST(ExModuleInformation)
{
    static const UNICODE_STRING Names[] =
    {
        RTL_CONSTANT_STRING(L"acpi.sys"),
        RTL_CONSTANT_STRING(L"pci.sys"),
        RTL_CONSTANT_STRING(L"disk.sys")
    };
    PLIST_ENTRY Head = KmtGetSystemRoutineAddress(L"PsLoadedModuleList");
    PERESOURCE Lock = KmtGetSystemRoutineAddress(L"PsLoadedModuleResource");
    PLIST_ENTRY Link;
    PKLDR_DATA_TABLE_ENTRY Module;
    PRTL_PROCESS_MODULES Modules;
    ULONG Length = 0, Returned, Index, Driver, Seen = 0;
    NTSTATUS Status;

    if (!ok(Head && Lock, "Loaded module list unavailable\n"))
        return;

    Status = ZwQuerySystemInformation(SystemModuleInformation, NULL, 0, &Length);
    ok_eq_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    if (!ok(Length >= sizeof(*Modules), "Invalid query size %lu\n", Length))
        return;

    Length += 16 * sizeof(Modules->Modules[0]);
    Modules = ExAllocatePoolWithTag(PagedPool, Length, 'oMxE');
    if (!ok(Modules != NULL, "No module buffer\n"))
        return;
    RtlFillMemory(Modules, Length, 0x55);
    Status = ZwQuerySystemInformation(SystemModuleInformation, Modules, Length, &Returned);
    ok_irql(PASSIVE_LEVEL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && ok(Modules->NumberOfModules <= (Length - FIELD_OFFSET(RTL_PROCESS_MODULES, Modules)) /
                                                           sizeof(Modules->Modules[0]), "Invalid module count\n"))
    {
        ok_eq_ulong(Returned, FIELD_OFFSET(RTL_PROCESS_MODULES, Modules) + Modules->NumberOfModules * sizeof(Modules->Modules[0]));
        KeEnterCriticalRegion();
        ExAcquireResourceSharedLite(Lock, TRUE);
        for (Index = 0, Link = Head->Flink; Link != Head && Index < Modules->NumberOfModules; Link = Link->Flink, Index++)
        {
            Module = CONTAINING_RECORD(Link, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
            if (Index == 0)
            {
                CheckModule(&Modules->Modules[Index], Module, Index);
                continue;
            }
            for (Driver = 0; Driver < RTL_NUMBER_OF(Names); Driver++)
            {
                if (RtlEqualUnicodeString(&Module->BaseDllName, &Names[Driver], TRUE))
                {
                    CheckModule(&Modules->Modules[Index], Module, Index);
                    Seen |= 1UL << Driver;
                    break;
                }
            }
        }
        ExReleaseResourceLite(Lock);
        KeLeaveCriticalRegion();
        ok_eq_hex(Seen, (1UL << RTL_NUMBER_OF(Names)) - 1);
    }
    ExFreePoolWithTag(Modules, 'oMxE');
}
