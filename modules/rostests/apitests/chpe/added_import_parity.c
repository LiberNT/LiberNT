/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Checks that an ARM64EC image loads with an import outside its import address table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <stdio.h>

#define ALIGN(Value, Alignment) (((Value) + (Alignment) - 1) & ~((Alignment) - 1))

typedef BOOLEAN (WINAPI *PRTL_IS_EC_CODE)(ULONG_PTR Address);
typedef DWORD (WINAPI *PGET_FILE_VERSION_INFO_SIZE)(PCWSTR Name, DWORD *Handle);

static LONG Checks, Failures;

#define ok(Condition, ...) \
    do { Checks++; if (!(Condition)) { Failures++; printf("line %d: Test failed: ", __LINE__); printf(__VA_ARGS__); fflush(stdout); } } while (0)

static PIMAGE_NT_HEADERS64 Headers(PVOID Image)
{
    return (PIMAGE_NT_HEADERS64)((PBYTE)Image + ((PIMAGE_DOS_HEADER)Image)->e_lfanew);
}

static PBYTE RvaToFile(PBYTE File, DWORD Rva)
{
    PIMAGE_SECTION_HEADER Section = IMAGE_FIRST_SECTION(Headers(File));
    WORD i;

    for (i = 0; i < Headers(File)->FileHeader.NumberOfSections; i++)
    {
        if (Rva >= Section[i].VirtualAddress && Rva - Section[i].VirtualAddress < Section[i].SizeOfRawData)
            return File + Section[i].PointerToRawData + (Rva - Section[i].VirtualAddress);
    }
    return NULL;
}

/* Returns the RVA of the address slot of the added import */
static DWORD AddImport(PBYTE File, PDWORD FileSize, PCSTR DllName, PCSTR FunctionName)
{
    PIMAGE_NT_HEADERS64 NtHeaders = Headers(File);
    PIMAGE_SECTION_HEADER Section = IMAGE_FIRST_SECTION(NtHeaders) + NtHeaders->FileHeader.NumberOfSections;
    PIMAGE_DATA_DIRECTORY Directory = &NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Old = (PVOID)RvaToFile(File, Directory->VirtualAddress), New;
    DWORD Rva = ALIGN(NtHeaders->OptionalHeader.SizeOfImage, NtHeaders->OptionalHeader.SectionAlignment);
    DWORD Raw = ALIGN(*FileSize, NtHeaders->OptionalHeader.FileAlignment);
    DWORD RawSize = ALIGN(0x1000, NtHeaders->OptionalHeader.FileAlignment);
    DWORD Count = 0, Table;

    if (!Old || (PBYTE)(Section + 1) > File + NtHeaders->OptionalHeader.SizeOfHeaders)
        return 0;
    while (Old[Count].Name)
        Count++;
    if ((Count + 2) * sizeof(*New) > 0x800)
        return 0;

    ZeroMemory(File + *FileSize, Raw + RawSize - *FileSize);
    New = (PVOID)(File + Raw);
    Table = (Count + 2) * sizeof(*New);
    Table = ALIGN(Table, 16);
    CopyMemory(New + 1, Old, Count * sizeof(*New));
    New->OriginalFirstThunk = Rva + Table;
    New->FirstThunk = Rva + Table + 0x10;
    New->Name = Rva + Table + 0x20;
    *(PULONGLONG)(File + Raw + Table) = Rva + Table + 0x40;
    *(PULONGLONG)(File + Raw + Table + 0x10) = Rva + Table + 0x40;
    lstrcpyA((PSTR)File + Raw + Table + 0x20, DllName);
    lstrcpyA((PSTR)File + Raw + Table + 0x42, FunctionName);

    ZeroMemory(Section, sizeof(*Section));
    CopyMemory(Section->Name, ".added", 6);
    Section->Misc.VirtualSize = 0x1000;
    Section->VirtualAddress = Rva;
    Section->SizeOfRawData = RawSize;
    Section->PointerToRawData = Raw;
    Section->Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    NtHeaders->FileHeader.NumberOfSections++;
    NtHeaders->OptionalHeader.SizeOfImage = Rva + 0x1000;
    Directory->VirtualAddress = Rva;
    Directory->Size = (Count + 2) * sizeof(*New);
    *FileSize = Raw + RawSize;
    return Rva + Table + 0x10;
}

int main(void)
{
    WCHAR Source[MAX_PATH], Path[MAX_PATH];
    PGET_FILE_VERSION_INFO_SIZE GetSize;
    PIMAGE_DATA_DIRECTORY Directory;
    PRTL_IS_EC_CODE IsEcCode;
    DWORD (WINAPI *Function)(void);
    DWORD Size, Moved = 0, Slot, Handle, Start;
    HMODULE Module;
    HANDLE File;
    PBYTE Data;
    BOOL Written;

    IsEcCode = (PRTL_IS_EC_CODE)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlIsEcCode");
    GetSystemDirectoryW(Source, MAX_PATH);
    lstrcatW(Source, L"\\version.dll");
    File = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    Size = File == INVALID_HANDLE_VALUE ? 0 : GetFileSize(File, NULL);
    Data = HeapAlloc(GetProcessHeap(), 0, Size + 0x10000);
    if (!IsEcCode || !Size || !Data || !ReadFile(File, Data, Size, &Moved, NULL) || Moved != Size)
    {
        printf("added_import_parity: Tests skipped: no ARM64EC image on this machine\n");
        return 0;
    }
    CloseHandle(File);

    Slot = AddImport(Data, &Size, "kernel32.dll", "GetCurrentProcessId");
    ok(Slot != 0, "the import cannot be added to this image\n");
    GetTempPathW(MAX_PATH, Path);
    lstrcatW(Path, L"addedimp.dll");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    Written = File != INVALID_HANDLE_VALUE && WriteFile(File, Data, Size, &Moved, NULL) && Moved == Size;
    ok(Written, "cannot write %ls, error %lu\n", Path, GetLastError());
    CloseHandle(File);

    SetErrorMode(SEM_FAILCRITICALERRORS);
    Module = LoadLibraryW(Path);
    ok(Module != NULL, "LoadLibraryW failed with %lu\n", GetLastError());
    if (Module)
    {
        for (Start = 0; Start < Headers(Module)->OptionalHeader.SizeOfImage && !IsEcCode((ULONG_PTR)Module + Start); Start += 0x1000);
        ok(Start < Headers(Module)->OptionalHeader.SizeOfImage, "the image has no native page\n");
        Directory = &Headers(Module)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        ok(Slot - Directory->VirtualAddress < 0x1000, "the x64 view has another import table at %#lx\n", Directory->VirtualAddress);
        Directory = &Headers(Module)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
        ok(Slot - Directory->VirtualAddress >= Directory->Size, "the slot is inside the import address table\n");
        Function = *(PVOID *)((PBYTE)Module + Slot);
        ok((PVOID)Function == (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetCurrentProcessId"), "the slot holds %p\n", Function);
        ok(Function() == GetCurrentProcessId(), "the added import does not work\n");
        GetSize = (PGET_FILE_VERSION_INFO_SIZE)GetProcAddress(Module, "GetFileVersionInfoSizeW");
        ok(GetSize && GetSize(Source, &Handle) != 0, "the image does not work\n");
        ok(FreeLibrary(Module), "FreeLibrary failed with %lu\n", GetLastError());
    }
    ok(DeleteFileW(Path), "DeleteFileW failed with %lu\n", GetLastError());
    printf("added_import_parity: %ld tests executed (0 marked as todo, %ld failures), 0 skipped.\n", Checks, Failures);
    return Failures != 0;
}
