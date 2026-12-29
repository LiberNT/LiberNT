/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The addresses at which the kernel and the drivers are loaded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

extern IMAGE_DOS_HEADER __ImageBase;

#define TOP_LEVEL_BLOCK(Address) ((ULONG64)(ULONG_PTR)(Address) & ~((1ULL << 39) - 1))

START_TEST(MmDriverImageAddress)
{
    static const UNICODE_STRING Win32k = RTL_CONSTANT_STRING(L"win32k.sys");
    PLIST_ENTRY Head = KmtGetSystemRoutineAddress(L"PsLoadedModuleList");
    PERESOURCE Lock = KmtGetSystemRoutineAddress(L"PsLoadedModuleResource");
    ULONG64 Lowest = MAXULONG64, Highest = 0, Base, Kernel, Session = 0;
    PKLDR_DATA_TABLE_ENTRY Module;
    PLIST_ENTRY Link;
    ULONG Count = 0;
    BOOLEAN Own = FALSE;

    if (!Head || !Lock)
    {
        skip(FALSE, "Loaded module list unavailable\n");
        return;
    }

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(Lock, TRUE);
    Kernel = (ULONG64)(ULONG_PTR)CONTAINING_RECORD(Head->Flink, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks)->DllBase;
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Module = CONTAINING_RECORD(Link, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        if (TOP_LEVEL_BLOCK(Module->DllBase) != TOP_LEVEL_BLOCK(Kernel) &&
            RtlEqualUnicodeString(&Win32k, &Module->BaseDllName, TRUE))
        {
            Session = TOP_LEVEL_BLOCK(Module->DllBase);
        }
    }

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Module = CONTAINING_RECORD(Link, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        Base = (ULONG64)(ULONG_PTR)Module->DllBase;

        /* TODO: session images have an address range of their own instead of the one of the kernel */
        if (Session != 0 && TOP_LEVEL_BLOCK(Base) == Session)
        {
            trace("session image %wZ at %I64x\n", &Module->BaseDllName, Base);
            continue;
        }

        Count++;
        Lowest = min(Lowest, Base);
        Highest = max(Highest, Base + Module->SizeOfImage - 1);
        if (Base == (ULONG64)(ULONG_PTR)&__ImageBase)
            Own = TRUE;
#ifdef _WIN64
        ok(Base >= 0xFFFFF80000000000ULL && Base < 0xFFFFF88000000000ULL, "%wZ is loaded at %I64x\n",
           &Module->BaseDllName, Base);
#endif
    }
    ExReleaseResourceLite(Lock);
    KeLeaveCriticalRegion();

    trace("%lu images from %I64x to %I64x, the kernel at %I64x, this driver at %I64x\n",
          Count, Lowest, Highest, Kernel, (ULONG64)(ULONG_PTR)&__ImageBase);
    ok(Count > 3, "only %lu images\n", Count);
    ok(Own, "this driver is not in the list\n");
}
