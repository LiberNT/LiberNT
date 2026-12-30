/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Order in which the filter engine's driver is loaded
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <ndk/exfuncs.h>
#include <ndk/ldrtypes.h>

static
ULONG
FindDriver(
    _In_ PRTL_PROCESS_MODULES Modules,
    _In_ PCSTR Name)
{
    ULONG Index;

    for (Index = 0; Index < Modules->NumberOfModules; Index++)
    {
        PRTL_PROCESS_MODULE_INFORMATION Module = &Modules->Modules[Index];

        if (_stricmp((PCSTR)Module->FullPathName + Module->OffsetToFileName, Name) == 0)
            return Index;
    }
    return MAXULONG;
}

START_TEST(DriverOrder)
{
    static const PCSTR SystemStart[] = { "null.sys", "npfs.sys" };
    PRTL_PROCESS_MODULES Modules = NULL;
    ULONG Length = 0x40000, Returned, Engine, Other, Index;
    NTSTATUS Status = STATUS_NO_MEMORY;

    Modules = HeapAlloc(GetProcessHeap(), 0, Length);
    if (Modules != NULL)
        Status = NtQuerySystemInformation(SystemModuleInformation, Modules, Length, &Returned);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        HeapFree(GetProcessHeap(), 0, Modules);
        return;
    }

    Engine = FindDriver(Modules, "netio.sys");
    ok(Engine != MAXULONG, "netio.sys is not loaded\n");
    for (Index = 0; Index < RTL_NUMBER_OF(SystemStart); Index++)
    {
        Other = FindDriver(Modules, SystemStart[Index]);
        ok(Other != MAXULONG, "%s is not loaded\n", SystemStart[Index]);
        ok(Engine < Other, "netio.sys is module %lu, %s is module %lu\n", Engine, SystemStart[Index], Other);
    }
    HeapFree(GetProcessHeap(), 0, Modules);
}
