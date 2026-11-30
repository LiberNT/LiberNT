/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The full crash dump left by the previous stop describes its own size
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <kmt_test.h>
#ifndef PAGE_SIZE
#define PAGE_SIZE 0x1000
#endif
#include <libernt/dump.h>

static BOOL KmtQueryDumpFilePath(_Out_writes_(Count) PWSTR Path, _In_ DWORD Count)
{
    WCHAR Source[MAX_PATH];
    DWORD Size = sizeof(Source);
    LSTATUS Error;

    Error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\CrashControl", L"DumpFile",
                         RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, Source, &Size);
    if (Error != ERROR_SUCCESS)
        wcscpy(Source, L"%SystemRoot%\\MEMORY.DMP");
    return ExpandEnvironmentStringsW(Source, Path, Count) - 1 < Count;
}

START_TEST(KdCrashDumpFile)
{
    WCHAR Path[MAX_PATH];
    PDUMP_HEADER64 Header;
    LARGE_INTEGER Size;
    ULONG64 Pages = 0;
    ULONG64 LastEnd = 0;
    ULONG Capacity;
    ULONG Index;
    DWORD Read;
    HANDLE File;

    ok(KmtQueryDumpFilePath(Path, RTL_NUMBER_OF(Path)), "no dump file path\n");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "no crash dump at %ls (%lu)\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Header = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, DUMP_HEADER64_SIZE);
    ok(Header != NULL, "HeapAlloc failed\n");
    if (skip(Header != NULL, "No buffer\n"))
    {
        CloseHandle(File);
        return;
    }

    ok(GetFileSizeEx(File, &Size), "GetFileSizeEx failed with %lu\n", GetLastError());
    ok(ReadFile(File, Header, DUMP_HEADER64_SIZE, &Read, NULL), "ReadFile failed with %lu\n", GetLastError());
    ok_eq_ulong(Read, DUMP_HEADER64_SIZE);
    ok_eq_hex(Header->Signature, DUMP_SIGNATURE64);
    ok_eq_hex(Header->ValidDump, DUMP_VALID_DUMP64);
    if (skip(Header->DumpType == DUMP_TYPE_FULL, "Dump type %lu is not a full dump\n", Header->DumpType))
        goto Exit;

    Capacity = (DUMP_PHYSICAL_MEMORY_BLOCK_SIZE64 - FIELD_OFFSET(DUMP_PHYSICAL_MEMORY_DESCRIPTOR64, Run)) /
               sizeof(DUMP_PHYSICAL_MEMORY_RUN64);
    ok(Header->PhysicalMemoryBlock.NumberOfRuns != 0, "no physical memory runs\n");
    ok(Header->PhysicalMemoryBlock.NumberOfRuns <= Capacity, "%lu runs, capacity %lu\n",
       Header->PhysicalMemoryBlock.NumberOfRuns, Capacity);
    for (Index = 0; Index < min(Header->PhysicalMemoryBlock.NumberOfRuns, Capacity); Index++)
    {
        PDUMP_PHYSICAL_MEMORY_RUN64 Run = &Header->PhysicalMemoryBlock.Run[Index];

        ok(Run->PageCount != 0, "run %lu is empty\n", Index);
        ok(Run->BasePage >= LastEnd, "run %lu starts at 0x%I64x before 0x%I64x\n", Index, Run->BasePage, LastEnd);
        LastEnd = Run->BasePage + Run->PageCount;
        Pages += Run->PageCount;
    }
    ok_eq_ulonglong(Header->PhysicalMemoryBlock.NumberOfPages, Pages);

    trace("%lu runs, %I64u pages, RequiredDumpSpace 0x%I64x, file 0x%I64x\n", Header->PhysicalMemoryBlock.NumberOfRuns,
          Pages, Header->RequiredDumpSpace.QuadPart, Size.QuadPart);
    ok_eq_longlong(Header->RequiredDumpSpace.QuadPart, (LONGLONG)(DUMP_HEADER64_SIZE + Pages * PAGE_SIZE));
    ok_eq_longlong(Size.QuadPart, Header->RequiredDumpSpace.QuadPart);

Exit:
    HeapFree(GetProcessHeap(), 0, Header);
    CloseHandle(File);
}
