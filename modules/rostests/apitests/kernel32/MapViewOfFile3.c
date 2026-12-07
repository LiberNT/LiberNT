/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the section offsets and address ranges MapViewOfFile3 accepts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#ifndef MEM_RESERVE_PLACEHOLDER
#define MEM_RESERVE_PLACEHOLDER 0x00040000
#endif
#ifndef MEM_REPLACE_PLACEHOLDER
#define MEM_REPLACE_PLACEHOLDER 0x00004000
#endif
#ifndef MEM_PRESERVE_PLACEHOLDER
#define MEM_PRESERVE_PLACEHOLDER 0x00000002
#endif

typedef PVOID (WINAPI *PFN_VIRTUAL_ALLOC2)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, PVOID, ULONG);
typedef PVOID (WINAPI *PFN_MAP_VIEW_OF_FILE3)(HANDLE, HANDLE, PVOID, ULONG64, SIZE_T, ULONG, ULONG, PVOID, ULONG);
typedef BOOL (WINAPI *PFN_UNMAP_VIEW_OF_FILE2)(HANDLE, PVOID, ULONG);
typedef PVOID (WINAPI *PFN_MAP_VIEW_OF_FILE_NUMA2)(HANDLE, HANDLE, ULONG64, PVOID, SIZE_T, ULONG, ULONG, ULONG);

#define SECTION_SIZE 0x40000
#define RANGE_HALF 0x40000000ULL

static
void
CheckAddressRange(PFN_MAP_VIEW_OF_FILE3 pMapViewOfFile3, PFN_UNMAP_VIEW_OF_FILE2 pUnmapViewOfFile2,
                  HANDLE Section, HANDLE Process, PCSTR Which)
{
    MEM_ADDRESS_REQUIREMENTS Requirements = { 0 };
    MEM_EXTENDED_PARAMETER Parameter = { 0 };
    MEMORY_BASIC_INFORMATION Info;
    ULONG_PTR Anchor, Lowest, Highest;
    PUCHAR View;

    Anchor = (ULONG_PTR)GetModuleHandleW(NULL) & ~(ULONG_PTR)0xFFFF;
    if (Anchor >= (ULONG_PTR)RANGE_HALF)
    {
        Lowest = Anchor - (ULONG_PTR)RANGE_HALF;
        Highest = Anchor + (ULONG_PTR)RANGE_HALF - 1;
    }
    else
    {
        Lowest = (ULONG_PTR)RANGE_HALF / 4;
        Highest = Lowest + (ULONG_PTR)RANGE_HALF - 1;
    }
    Requirements.LowestStartingAddress = (PVOID)Lowest;
    Requirements.HighestEndingAddress = (PVOID)Highest;
    Parameter.Type = MemExtendedParameterAddressRequirements;
    Parameter.Pointer = &Requirements;

    SetLastError(0xdeadbeef);
    View = pMapViewOfFile3(Section, Process, NULL, 0, 0x10000, 0, PAGE_READONLY, &Parameter, 1);
    ok(View != NULL, "%s: range %p-%p not mapped, error %lu\n", Which, (PVOID)Lowest, (PVOID)Highest,
       GetLastError());
    if (!View)
        return;
    ok((ULONG_PTR)View >= Lowest && (ULONG_PTR)View + 0x10000 - 1 <= Highest,
       "%s: view %p outside %p-%p\n", Which, View, (PVOID)Lowest, (PVOID)Highest);
    ok(VirtualQueryEx(Process, View, &Info, sizeof(Info)) == sizeof(Info), "%s: VirtualQueryEx failed %lu\n",
       Which, GetLastError());
    ok(Info.AllocationBase == View, "%s: allocation base %p, view %p\n", Which, Info.AllocationBase, View);
    ok_long(Info.Type, MEM_MAPPED);
    ok(pUnmapViewOfFile2(Process, View, 0), "%s: UnmapViewOfFile2 failed %lu\n", Which, GetLastError());

    Requirements.LowestStartingAddress = (PVOID)(Lowest + 0x1000);
    SetLastError(0xdeadbeef);
    View = pMapViewOfFile3(Section, Process, NULL, 0, 0x10000, 0, PAGE_READONLY, &Parameter, 1);
    ok(View == NULL, "%s: unaligned lowest address mapped at %p\n", Which, View);
    ok_long(GetLastError(), ERROR_INVALID_PARAMETER);
    if (View)
        pUnmapViewOfFile2(Process, View, 0);
}

static
void
CheckNtdllExports(void)
{
    static const PCSTR Names[] =
    {
        "NtAllocateVirtualMemoryEx", "ZwAllocateVirtualMemoryEx",
        "NtMapViewOfSectionEx", "ZwMapViewOfSectionEx",
        "NtUnmapViewOfSectionEx", "ZwUnmapViewOfSectionEx",
    };
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
        ok(GetProcAddress(Ntdll, Names[i]) != NULL, "ntdll does not export %s\n", Names[i]);
}

static
void
CheckFromAppAndNuma(HMODULE KernelBase, PFN_MAP_VIEW_OF_FILE3 pMapViewOfFile3, HANDLE Section)
{
    static const struct
    {
        ULONG Protection;
        BOOL FromAppMaps;
    } ExecProtections[] =
    {
        { PAGE_EXECUTE, TRUE },
        { PAGE_EXECUTE_READ, TRUE },
        { PAGE_EXECUTE_READWRITE, FALSE },
        { PAGE_EXECUTE_WRITECOPY, FALSE },
    };
    PFN_MAP_VIEW_OF_FILE3 pMapViewOfFile3FromApp;
    PFN_MAP_VIEW_OF_FILE_NUMA2 pMapViewOfFileNuma2;
    PFN_VIRTUAL_ALLOC2 pVirtualAlloc2FromApp;
    MEM_EXTENDED_PARAMETER Parameter = { 0 };
    HANDLE ExecSection;
    PUCHAR View;
    ULONG i;

    pMapViewOfFile3FromApp = (PFN_MAP_VIEW_OF_FILE3)GetProcAddress(KernelBase, "MapViewOfFile3FromApp");
    pMapViewOfFileNuma2 = (PFN_MAP_VIEW_OF_FILE_NUMA2)GetProcAddress(KernelBase, "MapViewOfFileNuma2");
    pVirtualAlloc2FromApp = (PFN_VIRTUAL_ALLOC2)GetProcAddress(KernelBase, "VirtualAlloc2FromApp");
    ok(pMapViewOfFile3FromApp != NULL, "kernelbase does not export MapViewOfFile3FromApp\n");
    ok(pMapViewOfFileNuma2 != NULL, "kernelbase does not export MapViewOfFileNuma2\n");
    ok(pVirtualAlloc2FromApp != NULL, "kernelbase does not export VirtualAlloc2FromApp\n");

    if (pMapViewOfFileNuma2)
    {
        SetLastError(0xdeadbeef);
        View = pMapViewOfFileNuma2(Section, GetCurrentProcess(), 0x10000, NULL, 0x1000, 0, PAGE_READONLY,
                                   NUMA_NO_PREFERRED_NODE);
        ok(View != NULL, "MapViewOfFileNuma2 without a node failed %lu\n", GetLastError());
        if (View)
        {
            ok(View[0] == 0x50, "view holds %#x, expected 0x50\n", View[0]);
            ok(UnmapViewOfFile(View), "UnmapViewOfFile failed %lu\n", GetLastError());
        }

        SetLastError(0xdeadbeef);
        View = pMapViewOfFileNuma2(Section, GetCurrentProcess(), 0x20000, NULL, 0x1000, 0, PAGE_READONLY, 0);
        ok(View != NULL, "MapViewOfFileNuma2 on node 0 failed %lu\n", GetLastError());
        if (View)
        {
            ok(View[0] == 0x60, "view holds %#x, expected 0x60\n", View[0]);
            ok(UnmapViewOfFile(View), "UnmapViewOfFile failed %lu\n", GetLastError());
        }

        SetLastError(0xdeadbeef);
        View = pMapViewOfFileNuma2(Section, GetCurrentProcess(), 0x20000, NULL, 0x1000, 0, PAGE_READONLY, 0x3f);
        ok(View == NULL, "MapViewOfFileNuma2 on node 0x3f mapped at %p\n", View);
        ok_long(GetLastError(), ERROR_INVALID_PARAMETER);
        if (View)
            UnmapViewOfFile(View);
    }

    Parameter.Type = MemExtendedParameterNumaNode;
    Parameter.ULong64 = 0x100000000ULL;
    SetLastError(0xdeadbeef);
    View = pMapViewOfFile3(Section, GetCurrentProcess(), NULL, 0x20000, 0x1000, 0, PAGE_READONLY, &Parameter, 1);
    ok(View == NULL, "node 0x100000000 mapped at %p\n", View);
    ok_long(GetLastError(), ERROR_INVALID_PARAMETER);
    if (View)
        UnmapViewOfFile(View);

    if (pMapViewOfFile3FromApp)
    {
        SetLastError(0xdeadbeef);
        View = pMapViewOfFile3FromApp(Section, GetCurrentProcess(), NULL, 0x10000, 0x1000, 0, PAGE_READONLY, NULL, 0);
        ok(View != NULL, "MapViewOfFile3FromApp failed %lu\n", GetLastError());
        if (View)
        {
            ok(View[0] == 0x50, "view holds %#x, expected 0x50\n", View[0]);
            ok(UnmapViewOfFile(View), "UnmapViewOfFile failed %lu\n", GetLastError());
        }

        ExecSection = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_EXECUTE_READWRITE, 0, 0x10000, NULL);
        ok(ExecSection != NULL, "CreateFileMappingW failed %lu\n", GetLastError());
        if (ExecSection)
        {
            for (i = 0; i < RTL_NUMBER_OF(ExecProtections); i++)
            {
                SetLastError(0xdeadbeef);
                View = pMapViewOfFile3FromApp(ExecSection, GetCurrentProcess(), NULL, 0, 0x1000, 0,
                                              ExecProtections[i].Protection, NULL, 0);
                if (ExecProtections[i].FromAppMaps)
                {
                    ok(View != NULL, "MapViewOfFile3FromApp(%#lx) failed %lu\n", ExecProtections[i].Protection,
                       GetLastError());
                }
                else
                {
                    ok(View == NULL, "MapViewOfFile3FromApp(%#lx) mapped at %p\n", ExecProtections[i].Protection, View);
                    ok_long(GetLastError(), ERROR_INVALID_PARAMETER);
                }
                if (View)
                    UnmapViewOfFile(View);

                SetLastError(0xdeadbeef);
                View = pMapViewOfFile3(ExecSection, GetCurrentProcess(), NULL, 0, 0x1000, 0,
                                       ExecProtections[i].Protection, NULL, 0);
                ok(View != NULL, "MapViewOfFile3(%#lx) failed %lu\n", ExecProtections[i].Protection, GetLastError());
                if (View)
                    UnmapViewOfFile(View);
            }
            CloseHandle(ExecSection);
        }
    }

    if (pVirtualAlloc2FromApp)
    {
        for (i = 0; i < RTL_NUMBER_OF(ExecProtections); i++)
        {
            SetLastError(0xdeadbeef);
            View = pVirtualAlloc2FromApp(GetCurrentProcess(), NULL, 0x1000, MEM_RESERVE | MEM_COMMIT,
                                         ExecProtections[i].Protection, NULL, 0);
            ok(View == NULL, "VirtualAlloc2FromApp(%#lx) allocated %p\n", ExecProtections[i].Protection, View);
            ok_long(GetLastError(), ERROR_INVALID_PARAMETER);
            if (View)
                VirtualFree(View, 0, MEM_RELEASE);
        }
    }
}

START_TEST(MapViewOfFile3)
{
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");
    PFN_VIRTUAL_ALLOC2 pVirtualAlloc2;
    PFN_MAP_VIEW_OF_FILE3 pMapViewOfFile3;
    PFN_UNMAP_VIEW_OF_FILE2 pUnmapViewOfFile2;
    HANDLE Section;
    PUCHAR Writer, Placeholder, View;
    ULONG i;

    pVirtualAlloc2 = (PFN_VIRTUAL_ALLOC2)GetProcAddress(KernelBase, "VirtualAlloc2");
    pMapViewOfFile3 = (PFN_MAP_VIEW_OF_FILE3)GetProcAddress(KernelBase, "MapViewOfFile3");
    pUnmapViewOfFile2 = (PFN_UNMAP_VIEW_OF_FILE2)GetProcAddress(KernelBase, "UnmapViewOfFile2");
    ok(pVirtualAlloc2 != NULL, "kernelbase does not export VirtualAlloc2\n");
    ok(pMapViewOfFile3 != NULL, "kernelbase does not export MapViewOfFile3\n");
    ok(pUnmapViewOfFile2 != NULL, "kernelbase does not export UnmapViewOfFile2\n");
    CheckNtdllExports();
    if (!pVirtualAlloc2 || !pMapViewOfFile3 || !pUnmapViewOfFile2)
        return;

    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, SECTION_SIZE, NULL);
    ok(Section != NULL, "CreateFileMappingW failed %lu\n", GetLastError());
    if (!Section)
        return;
    Writer = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, SECTION_SIZE);
    ok(Writer != NULL, "MapViewOfFile failed %lu\n", GetLastError());
    if (!Writer)
    {
        CloseHandle(Section);
        return;
    }
    for (i = 0; i < SECTION_SIZE / 0x1000; i++)
        Writer[i * 0x1000] = (UCHAR)(0x40 + i);

    SetLastError(0xdeadbeef);
    View = pMapViewOfFile3(Section, GetCurrentProcess(), NULL, 0x3000, 0x2000, 0, PAGE_READONLY, NULL, 0);
    ok(View == NULL, "page-aligned offset without a placeholder mapped at %p\n", View);
    ok_long(GetLastError(), ERROR_MAPPED_ALIGNMENT);
    if (View)
        UnmapViewOfFile(View);

    Placeholder = pVirtualAlloc2(GetCurrentProcess(), NULL, 0x2000, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER,
                                 PAGE_NOACCESS, NULL, 0);
    ok(Placeholder != NULL, "VirtualAlloc2 failed %lu\n", GetLastError());
    if (Placeholder)
    {
        SetLastError(0xdeadbeef);
        View = pMapViewOfFile3(Section, GetCurrentProcess(), Placeholder, 0x800, 0x2000, MEM_REPLACE_PLACEHOLDER,
                               PAGE_READONLY, NULL, 0);
        ok(View == NULL, "unaligned offset replaced the placeholder at %p\n", View);
        ok_long(GetLastError(), ERROR_MAPPED_ALIGNMENT);

        SetLastError(0xdeadbeef);
        View = pMapViewOfFile3(Section, GetCurrentProcess(), Placeholder, 0x3000, 0x2000, MEM_REPLACE_PLACEHOLDER,
                               PAGE_READONLY, NULL, 0);
        ok(View == Placeholder, "view %p, placeholder %p, error %lu\n", View, Placeholder, GetLastError());
        if (View == Placeholder)
        {
            ok(View[0] == 0x43, "first page holds %#x, expected 0x43\n", View[0]);
            ok(View[0x1000] == 0x44, "second page holds %#x, expected 0x44\n", View[0x1000]);
            ok(pUnmapViewOfFile2(GetCurrentProcess(), View, MEM_PRESERVE_PLACEHOLDER),
               "UnmapViewOfFile2 failed %lu\n", GetLastError());
        }
        ok(VirtualFree(Placeholder, 0, MEM_RELEASE), "VirtualFree failed %lu\n", GetLastError());
    }

    CheckFromAppAndNuma(KernelBase, pMapViewOfFile3, Section);
    CheckAddressRange(pMapViewOfFile3, pUnmapViewOfFile2, Section, GetCurrentProcess(), "current");
    {
        WCHAR Path[MAX_PATH];
        STARTUPINFOW Startup = { sizeof(Startup) };
        PROCESS_INFORMATION Child;

        GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
        if (CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Child))
        {
            CheckAddressRange(pMapViewOfFile3, pUnmapViewOfFile2, Section, Child.hProcess, "child");
            TerminateProcess(Child.hProcess, 0);
            CloseHandle(Child.hThread);
            CloseHandle(Child.hProcess);
        }
        else
        {
            ok(0, "CreateProcessW failed %lu\n", GetLastError());
        }
    }

    UnmapViewOfFile(Writer);
    CloseHandle(Section);
}
