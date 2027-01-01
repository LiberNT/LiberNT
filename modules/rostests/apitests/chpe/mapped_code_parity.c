/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     AMD64-on-ARM64 parity probe for code in mapped views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <stdio.h>

#define PAGE_BYTES 0x1000
#define RESERVED_BYTES 0x10000
#ifndef MEM_RESERVE_PLACEHOLDER
#define MEM_RESERVE_PLACEHOLDER 0x40000
#endif
#ifndef MEM_REPLACE_PLACEHOLDER
#define MEM_REPLACE_PLACEHOLDER 0x4000
#endif
#ifndef MEM_PRESERVE_PLACEHOLDER
#define MEM_PRESERVE_PLACEHOLDER 0x2
#endif

typedef PVOID (WINAPI *PVIRTUAL_ALLOC2)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, PVOID, ULONG);
typedef PVOID (WINAPI *PMAP_VIEW_OF_FILE3)(HANDLE, HANDLE, PVOID, ULONG64, SIZE_T, ULONG, ULONG, PVOID, ULONG);
typedef BOOL (WINAPI *PUNMAP_VIEW_OF_FILE2)(HANDLE, PVOID, ULONG);

static LONG Checks, Failures;
static volatile BOOL Calling;
static DWORD FaultCode;
static ULONG_PTR FaultKind;

#define CHECK(Condition, ...) do { Checks++; if (!(Condition)) { Failures++; printf("failed line %d: ", __LINE__); printf(__VA_ARGS__); } } while (0)

static LONG CALLBACK
fault_handler(EXCEPTION_POINTERS *Pointers)
{
    CONTEXT *Context = Pointers->ContextRecord;

    if (!Calling)
        return EXCEPTION_CONTINUE_SEARCH;
    Calling = FALSE;
    FaultCode = Pointers->ExceptionRecord->ExceptionCode;
    FaultKind = Pointers->ExceptionRecord->ExceptionInformation[0];
    Context->Rip = *(DWORD64 *)Context->Rsp;
    Context->Rsp += sizeof(DWORD64);
    Context->Rax = 0xffffffff;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static int
call_code(PVOID Code)
{
    int Result;

    FaultCode = 0;
    FaultKind = 0;
    Calling = TRUE;
    Result = ((int (*)(void))Code)();
    Calling = FALSE;
    return Result;
}

static void
write_code(BYTE *Page, int Value)
{
    Page[0] = 0xb8;
    CopyMemory(Page + 1, &Value, sizeof(Value));
    Page[5] = 0xc3;
}

static void
test_section(const char *Name, HANDLE File, DWORD Protect, DWORD Access)
{
    HMODULE Module = GetModuleHandleW(L"kernelbase.dll");
    PVIRTUAL_ALLOC2 VirtualAlloc2Ptr = (PVIRTUAL_ALLOC2)GetProcAddress(Module, "VirtualAlloc2");
    PMAP_VIEW_OF_FILE3 MapViewOfFile3Ptr = (PMAP_VIEW_OF_FILE3)GetProcAddress(Module, "MapViewOfFile3");
    PUNMAP_VIEW_OF_FILE2 UnmapViewOfFile2Ptr = (PUNMAP_VIEW_OF_FILE2)GetProcAddress(Module, "UnmapViewOfFile2");
    HANDLE Section;
    BYTE *Reserved, *View;
    int Result, Page;

    Section = CreateFileMappingW(File, NULL, Protect, 0, RESERVED_BYTES, NULL);
    CHECK(Section != NULL, "%s: no section, error %lu\n", Name, GetLastError());
    if (!Section)
        return;
    if (File == INVALID_HANDLE_VALUE)
    {
        View = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0);
        CHECK(View != NULL, "%s: no writable view, error %lu\n", Name, GetLastError());
        for (Page = 0; View && Page < RESERVED_BYTES / PAGE_BYTES; Page++)
            write_code(View + Page * PAGE_BYTES, 100 + Page);
        UnmapViewOfFile(View);
    }

    View = MapViewOfFile(Section, Access, 0, 0, 0);
    CHECK(View != NULL, "%s: MapViewOfFile error %lu\n", Name, GetLastError());
    if (View)
    {
        Result = call_code(View + 2 * PAGE_BYTES);
        CHECK(Result == 102, "%s: MapViewOfFile: result %d, exception 0x%lx\n", Name, Result, FaultCode);
        UnmapViewOfFile(View);
    }

    View = MapViewOfFile3Ptr(Section, NULL, NULL, 0, 0, 0, PAGE_EXECUTE_READ, NULL, 0);
    CHECK(View != NULL, "%s: MapViewOfFile3 error %lu\n", Name, GetLastError());
    if (View)
    {
        Result = call_code(View + 3 * PAGE_BYTES);
        CHECK(Result == 103, "%s: MapViewOfFile3: result %d, exception 0x%lx\n", Name, Result, FaultCode);
        UnmapViewOfFile(View);
    }

    View = MapViewOfFile3Ptr(Section, NULL, NULL, 0, 0, 0, PAGE_READONLY, NULL, 0);
    CHECK(View != NULL, "%s: read-only MapViewOfFile3 error %lu\n", Name, GetLastError());
    if (View)
    {
        Result = call_code(View);
        CHECK(Result == -1 && FaultCode == EXCEPTION_ACCESS_VIOLATION && FaultKind == 8,
              "%s: read-only view: result %d, exception 0x%lx kind %lu\n", Name, Result, FaultCode, (ULONG)FaultKind);
        UnmapViewOfFile(View);
    }

    Reserved = VirtualAlloc2Ptr(NULL, NULL, RESERVED_BYTES, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, NULL, 0);
    CHECK(Reserved != NULL, "%s: no placeholder, error %lu\n", Name, GetLastError());
    if (Reserved)
    {
        CHECK(VirtualFree(Reserved + PAGE_BYTES, PAGE_BYTES, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER),
              "%s: split error %lu\n", Name, GetLastError());
        for (Page = 4; Page < 7; Page++)
        {
            View = MapViewOfFile3Ptr(Section, NULL, Reserved + PAGE_BYTES, Page * PAGE_BYTES, PAGE_BYTES,
                                     MEM_REPLACE_PLACEHOLDER, PAGE_EXECUTE_READ, NULL, 0);
            CHECK(View == Reserved + PAGE_BYTES, "%s: placeholder view %p, error %lu\n", Name, View, GetLastError());
            if (!View)
                break;
            Result = call_code(View);
            CHECK(Result == 100 + Page, "%s: placeholder view of page %d: result %d, exception 0x%lx\n", Name, Page,
                  Result, FaultCode);
            CHECK(UnmapViewOfFile2Ptr(GetCurrentProcess(), View, MEM_PRESERVE_PLACEHOLDER), "%s: unmap error %lu\n",
                  Name, GetLastError());
        }
        Result = call_code(Reserved + PAGE_BYTES);
        CHECK(Result == -1 && FaultCode == EXCEPTION_ACCESS_VIOLATION, "%s: unmapped view: result %d, exception 0x%lx\n",
              Name, Result, FaultCode);
    }
    CloseHandle(Section);
}

int
main(void)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    BYTE Page[PAGE_BYTES] = { 0 };
    DWORD Written;
    HANDLE File;
    int i;

    setvbuf(stdout, NULL, _IONBF, 0);
    AddVectoredExceptionHandler(1, fault_handler);
    test_section("memory", INVALID_HANDLE_VALUE, PAGE_EXECUTE_READWRITE, FILE_MAP_READ | FILE_MAP_EXECUTE);

    GetTempPathW(MAX_PATH, Directory);
    GetTempFileNameW(Directory, L"map", 0, Path);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_FLAG_DELETE_ON_CLOSE, NULL);
    CHECK(File != INVALID_HANDLE_VALUE, "no file, error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        for (i = 0; i < RESERVED_BYTES / PAGE_BYTES; i++)
        {
            write_code(Page, 100 + i);
            WriteFile(File, Page, sizeof(Page), &Written, NULL);
        }
        test_section("file", File, PAGE_EXECUTE_READ, FILE_MAP_READ | FILE_MAP_EXECUTE);
        CloseHandle(File);
    }

    printf("mapped_code_parity: %ld tests executed (0 marked as todo, %ld failures), 0 skipped.\n", Checks, Failures);
    return Failures != 0;
}
