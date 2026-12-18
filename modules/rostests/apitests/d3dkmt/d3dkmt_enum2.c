/*
 * PROJECT:     LiberNT D3DKMT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3DKMTEnumAdapters2 / EnumAdapters3 enumeration tests
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 *
 * EnumAdapters2 (WDDM 1.2) and EnumAdapters3 (WDDM 2.7) are the modern
 * two-pass adapter enumeration entry points: call once with a NULL array to
 * learn the count, then again with a sized array. EnumAdapters3 adds a filter
 * (e.g. include compute-only or render-only adapters). Each enumerated entry
 * carries an opened adapter handle that the caller must close.
 *
 * Reference: Microsoft "D3DKMTEnumAdapters2", "D3DKMTEnumAdapters3".
 */

#include "precomp.h"
#include <winuser.h>

/* ---- NULL-argument contract ---- */
static void Test_EnumAdapters2_NullArg(void)
{
    LOADFN(PFND3DKMT_ENUMADAPTERS2, p, "D3DKMTEnumAdapters2");
    EXPECT_NULL_REJECTED(p, "D3DKMTEnumAdapters2");
}

static void Test_EnumAdapters3_NullArg(void)
{
    LOADFN(PFND3DKMT_ENUMADAPTERS3, p, "D3DKMTEnumAdapters3");
    EXPECT_NULL_REJECTED(p, "D3DKMTEnumAdapters3");
}

/* ---- Two-pass EnumAdapters2: count, enumerate, close ---- */
static void Test_EnumAdapters2_TwoPass(void)
{
    D3DKMT_ENUMADAPTERS2 ea;
    D3DKMT_ADAPTERINFO *pAdapters;
    NTSTATUS Status;
    ULONG Count, i, j;

    LOADFN(PFND3DKMT_ENUMADAPTERS2, p, "D3DKMTEnumAdapters2");
    LOAD_D3DKMT(D3DKMTCloseAdapter);
    LOAD_D3DKMT(D3DKMTOpenAdapterFromLuid);

    /* Pass 1: NULL array -> learn the count. */
    memset(&ea, 0, sizeof(ea));
    ea.pAdapters = NULL;
    ea.NumAdapters = 0;
    Status = p(&ea);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_TOO_SMALL)
    {
        skip("EnumAdapters2 count query failed 0x%08lX\n", (long)Status);
        return;
    }

    Count = ea.NumAdapters;
    ok(Count >= 1, "Expected at least one adapter, got %lu\n", Count);
    if (Count == 0 || Count > 1024)
        return;

    pAdapters = (D3DKMT_ADAPTERINFO *)LocalAlloc(LMEM_ZEROINIT, Count * sizeof(D3DKMT_ADAPTERINFO));
    if (!pAdapters) { skip("Out of memory for adapter array\n"); return; }

    /* Pass 2: enumerate into the sized array. */
    memset(&ea, 0, sizeof(ea));
    ea.pAdapters = pAdapters;
    ea.NumAdapters = Count;
    Status = p(&ea);
    ok_succeeded(Status, "EnumAdapters2 enumerate failed 0x%08lX\n", (long)Status);

    if (NT_SUCCESS(Status))
    {
        ok(ea.NumAdapters >= 1, "Enumerated %lu adapters\n", ea.NumAdapters);
        ok(ea.NumAdapters <= Count, "EnumAdapters2 returned %lu adapters into a %lu-entry array\n", ea.NumAdapters, Count);
        if (ea.NumAdapters > Count) ea.NumAdapters = Count;

        /* Every returned LUID is nonzero, unique, and independently reopenable. */
        for (i = 0; i < ea.NumAdapters; i++)
        {
            D3DKMT_OPENADAPTERFROMLUID OpenData;
            ok(pAdapters[i].hAdapter != 0, "EnumAdapters2 adapter[%lu] handle is zero\n", i);
            ok(pAdapters[i].AdapterLuid.LowPart != 0 || pAdapters[i].AdapterLuid.HighPart != 0, "EnumAdapters2 adapter[%lu] LUID is zero\n", i);
            for (j = i + 1; j < ea.NumAdapters; j++)
                ok(pAdapters[i].AdapterLuid.LowPart != pAdapters[j].AdapterLuid.LowPart || pAdapters[i].AdapterLuid.HighPart != pAdapters[j].AdapterLuid.HighPart, "EnumAdapters2 adapters[%lu] and [%lu] share a LUID\n", i, j);

            memset(&OpenData, 0, sizeof(OpenData));
            OpenData.AdapterLuid = pAdapters[i].AdapterLuid;
            Status = pfnD3DKMTOpenAdapterFromLuid(&OpenData);
            ok(NT_SUCCESS(Status) && OpenData.hAdapter != 0, "OpenAdapterFromLuid for EnumAdapters2 LUID[%lu] failed 0x%08lX\n", i, (long)Status);
            if (NT_SUCCESS(Status) && OpenData.hAdapter)
            {
                D3DKMT_CLOSEADAPTER CloseData;
                memset(&CloseData, 0, sizeof(CloseData));
                CloseData.hAdapter = OpenData.hAdapter;
                Status = pfnD3DKMTCloseAdapter(&CloseData);
                ok_succeeded(Status, "CloseAdapter for reopened EnumAdapters2 LUID[%lu] failed 0x%08lX\n", i, (long)Status);
            }

            /* EnumAdapters2 itself opens each adapter; close that handle too. */
            if (pAdapters[i].hAdapter)
            {
                D3DKMT_CLOSEADAPTER ca;
                memset(&ca, 0, sizeof(ca));
                ca.hAdapter = pAdapters[i].hAdapter;
                Status = pfnD3DKMTCloseAdapter(&ca);
                ok_succeeded(Status, "CloseAdapter for EnumAdapters2 handle[%lu] failed 0x%08lX\n", i, (long)Status);
            }
        }
    }

    LocalFree(pAdapters);
}

/* ---- The adapter that scans out the desktop reports the desktop size as its current mode ---- */
static void Test_EnumAdapters2_CurrentDisplayMode(void)
{
    D3DKMT_ENUMADAPTERS2 ea;
    D3DKMT_ADAPTERINFO *pAdapters;
    PFND3DKMT_QUERYADAPTERINFO pfnQuery;
    NTSTATUS Status;
    ULONG Count, i, Matches;
    HDC hdc;
    int Width, Height;

    LOADFN(PFND3DKMT_ENUMADAPTERS2, p, "D3DKMTEnumAdapters2");
    LOAD_D3DKMT(D3DKMTCloseAdapter);
    pfnQuery = (PFND3DKMT_QUERYADAPTERINFO)LoadD3DKMTProc("D3DKMTQueryAdapterInfo");
    if (!pfnQuery)
    {
        skip("D3DKMTQueryAdapterInfo not available\n");
        return;
    }

    hdc = GetDC(NULL);
    ok(hdc != NULL, "GetDC(NULL) failed\n");
    if (!hdc)
        return;
    Width = GetDeviceCaps(hdc, DESKTOPHORZRES);
    Height = GetDeviceCaps(hdc, DESKTOPVERTRES);
    ReleaseDC(NULL, hdc);
    ok(Width > 0 && Height > 0, "desktop size %dx%d\n", Width, Height);

    memset(&ea, 0, sizeof(ea));
    Status = p(&ea);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_TOO_SMALL)
    {
        skip("EnumAdapters2 count query failed 0x%08lX\n", (long)Status);
        return;
    }
    Count = ea.NumAdapters;
    ok(Count >= 1, "Expected at least one adapter, got %lu\n", Count);
    if (Count == 0 || Count > 1024)
        return;

    pAdapters = (D3DKMT_ADAPTERINFO *)LocalAlloc(LMEM_ZEROINIT, Count * sizeof(D3DKMT_ADAPTERINFO));
    if (!pAdapters) { skip("Out of memory for adapter array\n"); return; }

    memset(&ea, 0, sizeof(ea));
    ea.pAdapters = pAdapters;
    ea.NumAdapters = Count;
    Status = p(&ea);
    ok_succeeded(Status, "EnumAdapters2 enumerate failed 0x%08lX\n", (long)Status);
    if (!NT_SUCCESS(Status))
        ea.NumAdapters = 0;
    if (ea.NumAdapters > Count)
        ea.NumAdapters = Count;

    Matches = 0;
    for (i = 0; i < ea.NumAdapters; i++)
    {
        D3DKMT_CURRENTDISPLAYMODE Mode;
        D3DKMT_QUERYADAPTERINFO Query;
        D3DKMT_CLOSEADAPTER ca;

        memset(&Mode, 0, sizeof(Mode));
        Mode.VidPnSourceId = 0;
        memset(&Query, 0, sizeof(Query));
        Query.hAdapter = pAdapters[i].hAdapter;
        Query.Type = KMTQAITYPE_CURRENTDISPLAYMODE;
        Query.pPrivateDriverData = &Mode;
        Query.PrivateDriverDataSize = sizeof(Mode);
        Status = pfnQuery(&Query);
        trace("adapter[%lu] LUID %08lx:%08lx sources %lu: current mode 0x%08lX %ux%u\n", i,
              (ULONG)pAdapters[i].AdapterLuid.HighPart, pAdapters[i].AdapterLuid.LowPart, pAdapters[i].NumOfSources,
              (long)Status, Mode.DisplayMode.Width, Mode.DisplayMode.Height);
        if (NT_SUCCESS(Status) && Mode.DisplayMode.Width == (UINT)Width && Mode.DisplayMode.Height == (UINT)Height)
            Matches++;

        memset(&ca, 0, sizeof(ca));
        ca.hAdapter = pAdapters[i].hAdapter;
        Status = pfnD3DKMTCloseAdapter(&ca);
        ok_succeeded(Status, "CloseAdapter for EnumAdapters2 handle[%lu] failed 0x%08lX\n", i, (long)Status);
    }
    ok(Matches >= 1, "no adapter reports the %dx%d desktop as the current mode of source 0\n", Width, Height);

    LocalFree(pAdapters);
}

static NTSTATUS EnumAdapters3Filtered(PFND3DKMT_ENUMADAPTERS3 pfn, D3DKMT_ENUMADAPTERS_FILTER Filter, D3DKMT_ADAPTERINFO **ppAdapters, ULONG *pCount)
{
    D3DKMT_ENUMADAPTERS3 ea;
    D3DKMT_ADAPTERINFO *pAdapters;
    NTSTATUS Status;
    ULONG Capacity;

    *ppAdapters = NULL;
    *pCount = 0;
    memset(&ea, 0, sizeof(ea));
    ea.Filter = Filter;
    Status = pfn(&ea);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_TOO_SMALL)
        return Status;

    Capacity = ea.NumAdapters;
    if (Capacity == 0)
        return STATUS_SUCCESS;
    if (Capacity > 1024)
        return STATUS_INVALID_PARAMETER;

    pAdapters = (D3DKMT_ADAPTERINFO *)LocalAlloc(LMEM_ZEROINIT, Capacity * sizeof(*pAdapters));
    if (!pAdapters)
        return STATUS_NO_MEMORY;

    memset(&ea, 0, sizeof(ea));
    ea.Filter = Filter;
    ea.NumAdapters = Capacity;
    ea.pAdapters = pAdapters;
    Status = pfn(&ea);
    if (!NT_SUCCESS(Status))
    {
        LocalFree(pAdapters);
        return Status;
    }
    if (ea.NumAdapters > Capacity)
    {
        LocalFree(pAdapters);
        return STATUS_BUFFER_TOO_SMALL;
    }

    *ppAdapters = pAdapters;
    *pCount = ea.NumAdapters;
    return STATUS_SUCCESS;
}

static void CloseAdapterArray(PFN_D3DKMTCloseAdapter pfnClose, D3DKMT_ADAPTERINFO *pAdapters, ULONG Count)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        D3DKMT_CLOSEADAPTER CloseData;
        NTSTATUS Status;
        if (!pAdapters[i].hAdapter)
            continue;
        memset(&CloseData, 0, sizeof(CloseData));
        CloseData.hAdapter = pAdapters[i].hAdapter;
        Status = pfnClose(&CloseData);
        ok_succeeded(Status, "CloseAdapter for EnumAdapters3 handle[%lu] failed 0x%08lX\n", i, (long)Status);
    }
}

/* ---- EnumAdapters3 filter comparison (WDDM 2.7; optional on WDDM 2.0) ---- */
static void Test_EnumAdapters3_Filters(void)
{
    PFND3DKMT_ENUMADAPTERS3 pfn3 = (PFND3DKMT_ENUMADAPTERS3)LoadD3DKMTProc("D3DKMTEnumAdapters3");
    PFND3DKMT_ENUMADAPTERS2 pfn2 = (PFND3DKMT_ENUMADAPTERS2)LoadD3DKMTProc("D3DKMTEnumAdapters2");
    PFN_D3DKMTCloseAdapter pfnClose = (PFN_D3DKMTCloseAdapter)LoadD3DKMTProc("D3DKMTCloseAdapter");
    D3DKMT_ADAPTERINFO *pDefault = NULL, *pInclusive = NULL;
    D3DKMT_ENUMADAPTERS_FILTER Filter;
    ULONG DefaultCount = 0, InclusiveCount = 0;
    NTSTATUS Status;

    if (!pfn3)
    {
        skip("D3DKMTEnumAdapters3 not exported; WDDM 2.7 filtering is outside the WDDM 2.0 runtime contract\n");
        return;
    }
    if (!pfnClose)
    {
        skip("D3DKMTCloseAdapter not exported\n");
        return;
    }

    Filter.Value = 0;
    Status = EnumAdapters3Filtered(pfn3, Filter, &pDefault, &DefaultCount);
    if (Status == STATUS_NOT_IMPLEMENTED || Status == STATUS_NOT_SUPPORTED || Status == STATUS_PROCEDURE_NOT_FOUND)
    {
        skip("D3DKMTEnumAdapters3 is unavailable on this WDDM 2.0 runtime (0x%08lX)\n", (long)Status);
        return;
    }
    ok_succeeded(Status, "EnumAdapters3 default-filter enumeration failed 0x%08lX\n", (long)Status);
    if (!NT_SUCCESS(Status))
        return;
    ok(DefaultCount > 0, "EnumAdapters3 default filter returned no adapters\n");

    Filter.Value = 0;
    Filter.IncludeComputeOnly = 1;
    Filter.IncludeDisplayOnly = 1;
    Status = EnumAdapters3Filtered(pfn3, Filter, &pInclusive, &InclusiveCount);
    ok_succeeded(Status, "EnumAdapters3 inclusive-filter enumeration failed 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
    {
        ok(InclusiveCount >= DefaultCount, "EnumAdapters3 inclusive count %lu is smaller than default count %lu\n", InclusiveCount, DefaultCount);

        if (pfn2)
        {
            D3DKMT_ENUMADAPTERS2 Enum2;
            memset(&Enum2, 0, sizeof(Enum2));
            Status = pfn2(&Enum2);
            ok(NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL, "EnumAdapters2 count query failed 0x%08lX\n", (long)Status);
            if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL)
                ok(DefaultCount <= Enum2.NumAdapters, "EnumAdapters3 default count %lu exceeds EnumAdapters2 capacity %lu\n", DefaultCount, Enum2.NumAdapters);
        }
    }

    if (pDefault)
    {
        CloseAdapterArray(pfnClose, pDefault, DefaultCount);
        LocalFree(pDefault);
    }
    if (pInclusive)
    {
        CloseAdapterArray(pfnClose, pInclusive, InclusiveCount);
        LocalFree(pInclusive);
    }
}

#define ENUM2_EXITING_CHILD_ARG "exiting_child"

typedef struct _ENUM2_EXIT_RESULT
{
    LONG Done;
    LONG TerminateStatus;
    DWORD ExitCode;
    LONG CountStatus;
    ULONG Count;
    LONG EnumStatus;
    ULONG Enumerated;
    ULONG Handles;
    LONG OpenStatus;
    ULONG OpenHandle;
} ENUM2_EXIT_RESULT;

typedef NTSTATUS (NTAPI *PFN_NT_TERMINATE_PROCESS)(HANDLE, NTSTATUS);

static void Enum2ExitingChild(const char *MappingName)
{
    HANDLE Mapping;
    ENUM2_EXIT_RESULT *Result;
    PFN_NT_TERMINATE_PROCESS pTerminate;
    D3DKMT_ENUMADAPTERS2 ea;
    D3DKMT_ADAPTERINFO Adapters[16];
    D3DKMT_OPENADAPTERFROMLUID OpenData;
    PFND3DKMT_ENUMADAPTERS2 pEnum;
    PFND3DKMT_OPENADAPTERFROMLUID pOpen;
    ULONG i;

    Mapping = OpenFileMappingA(FILE_MAP_WRITE, FALSE, MappingName);
    if (!Mapping)
        ExitProcess(2);
    Result = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Result));
    pTerminate = (PFN_NT_TERMINATE_PROCESS)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtTerminateProcess");
    pEnum = (PFND3DKMT_ENUMADAPTERS2)LoadD3DKMTProc("D3DKMTEnumAdapters2");
    pOpen = (PFND3DKMT_OPENADAPTERFROMLUID)LoadD3DKMTProc("D3DKMTOpenAdapterFromLuid");
    if (!Result || !pTerminate || !pEnum || !pOpen)
        ExitProcess(3);

    Result->TerminateStatus = pTerminate(NULL, 0x1234);
    if (!GetExitCodeProcess(GetCurrentProcess(), &Result->ExitCode))
        Result->ExitCode = 0xFFFFFFFF;

    memset(&ea, 0, sizeof(ea));
    Result->CountStatus = pEnum(&ea);
    Result->Count = ea.NumAdapters;

    memset(Adapters, 0, sizeof(Adapters));
    memset(&ea, 0, sizeof(ea));
    ea.pAdapters = Adapters;
    ea.NumAdapters = ARRAYSIZE(Adapters);
    Result->EnumStatus = pEnum(&ea);
    Result->Enumerated = NT_SUCCESS(Result->EnumStatus) ? ea.NumAdapters : 0;
    for (i = 0; i < Result->Enumerated && i < ARRAYSIZE(Adapters); i++)
    {
        if (Adapters[i].hAdapter != 0)
            Result->Handles++;
    }

    Result->OpenStatus = STATUS_NOT_FOUND;
    if (Result->Enumerated != 0)
    {
        memset(&OpenData, 0, sizeof(OpenData));
        OpenData.AdapterLuid = Adapters[0].AdapterLuid;
        Result->OpenStatus = pOpen(&OpenData);
        Result->OpenHandle = OpenData.hAdapter;
    }
    InterlockedExchange(&Result->Done, 1);
    UnmapViewOfFile(Result);
    CloseHandle(Mapping);
    ExitProcess(0x1234);
}

/* A program's own cleanup runs after ExitProcess has ended its other threads,
 * and graphics libraries enumerate and open adapters from there. */
static void Test_EnumAdapters2_WhileExiting(void)
{
    char MappingName[64];
    WCHAR Path[MAX_PATH];
    WCHAR Command[MAX_PATH + 128];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    HANDLE Mapping;
    ENUM2_EXIT_RESULT *Result;
    DWORD ExitCode = 0;

    sprintf(MappingName, "Local\\d3dkmt_enum2_exiting_%lu", GetCurrentProcessId());
    Mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Result), MappingName);
    ok(Mapping != NULL, "CreateFileMapping failed %lu\n", GetLastError());
    if (!Mapping)
        return;
    Result = MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, sizeof(*Result));
    ok(Result != NULL, "MapViewOfFile failed %lu\n", GetLastError());
    if (!Result || !GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)))
    {
        CloseHandle(Mapping);
        return;
    }
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%s\" enum2 %S %S", Path, ENUM2_EXITING_CHILD_ARG, MappingName);
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(&pi, 0, sizeof(pi));
    ok(CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi), "CreateProcess failed %lu\n", GetLastError());
    if (pi.hProcess)
    {
        ok(WaitForSingleObject(pi.hProcess, INFINITE) == WAIT_OBJECT_0, "the child did not end\n");
        ok(GetExitCodeProcess(pi.hProcess, &ExitCode), "GetExitCodeProcess failed %lu\n", GetLastError());
        ok(ExitCode == 0x1234, "the child ended with %lu\n", ExitCode);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }

    ok(Result->Done == 1, "the exiting child did not finish its calls\n");
    ok(Result->TerminateStatus == STATUS_SUCCESS, "ending the other threads returned 0x%08lX\n", Result->TerminateStatus);
    trace("exit code seen while exiting: 0x%lX\n", Result->ExitCode);
    ok(NT_SUCCESS(Result->CountStatus) && Result->Count >= 1, "the count query while exiting returned 0x%08lX with %lu adapters\n", Result->CountStatus, Result->Count);
    ok(Result->EnumStatus == STATUS_SUCCESS, "enumerating while exiting returned 0x%08lX\n", Result->EnumStatus);
    ok(Result->Enumerated >= 1, "enumerating while exiting returned %lu adapters\n", Result->Enumerated);
    ok(Result->Handles == Result->Enumerated, "%lu of %lu adapters came back with a handle while exiting\n", Result->Handles, Result->Enumerated);
    ok(Result->OpenStatus == STATUS_SUCCESS && Result->OpenHandle != 0, "opening an adapter while exiting returned 0x%08lX handle 0x%lX\n", Result->OpenStatus, Result->OpenHandle);

    UnmapViewOfFile(Result);
    CloseHandle(Mapping);
}

START_TEST(enum2)
{
    int argc;
    char **argv;

    argc = winetest_get_mainargs(&argv);
    if (argc > 3 && strcmp(argv[2], ENUM2_EXITING_CHILD_ARG) == 0)
    {
        Enum2ExitingChild(argv[3]);
        return;
    }

    Test_EnumAdapters2_NullArg();
    Test_EnumAdapters3_NullArg();
    Test_EnumAdapters2_TwoPass();
    Test_EnumAdapters2_CurrentDisplayMode();
    Test_EnumAdapters3_Filters();
    Test_EnumAdapters2_WhileExiting();
}
