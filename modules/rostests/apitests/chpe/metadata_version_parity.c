/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Checks that ARM64EC images load the same with version 1 and version 2 metadata
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <stdio.h>

#define METADATA_VERSION                0
#define METADATA_CODE_MAP               1
#define METADATA_CODE_MAP_COUNT         2
#define METADATA_AUX_DELAYLOAD_IAT      20
#define METADATA_RESERVED_BITS          22

typedef BOOLEAN (WINAPI *PRTL_IS_EC_CODE)(ULONG_PTR Address);
typedef PVOID (WINAPI *PRTL_LOOKUP_FUNCTION_ENTRY)(DWORD64 ControlPc, DWORD64 *ImageBase, PVOID HistoryTable);
typedef DWORD (WINAPI *PGET_FILE_VERSION_INFO_SIZE)(PCWSTR Name, DWORD *Handle);

static LONG Checks, Failures;
static PRTL_IS_EC_CODE IsEcCode;
static PRTL_LOOKUP_FUNCTION_ENTRY LookupFunctionEntry;

#define ok(Condition, ...) \
    do { Checks++; if (!(Condition)) { Failures++; printf("line %d: Test failed: ", __LINE__); printf(__VA_ARGS__); fflush(stdout); } } while (0)

static PBYTE RvaToFile(PBYTE File, DWORD Rva)
{
    PIMAGE_NT_HEADERS64 NtHeaders = (PIMAGE_NT_HEADERS64)(File + ((PIMAGE_DOS_HEADER)File)->e_lfanew);
    PIMAGE_SECTION_HEADER Section = IMAGE_FIRST_SECTION(NtHeaders);
    WORD i;

    for (i = 0; i < NtHeaders->FileHeader.NumberOfSections; i++)
    {
        if (Rva >= Section[i].VirtualAddress && Rva - Section[i].VirtualAddress < Section[i].SizeOfRawData)
            return File + Section[i].PointerToRawData + (Rva - Section[i].VirtualAddress);
    }
    return NULL;
}

static PDWORD FindMetadata(PBYTE File)
{
    PIMAGE_NT_HEADERS64 NtHeaders = (PIMAGE_NT_HEADERS64)(File + ((PIMAGE_DOS_HEADER)File)->e_lfanew);
    PIMAGE_LOAD_CONFIG_DIRECTORY64 LoadConfig = (PVOID)RvaToFile(File, NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG].VirtualAddress);

    if (!LoadConfig || !LoadConfig->CHPEMetadataPointer)
        return NULL;
    return (PDWORD)RvaToFile(File, (DWORD)(LoadConfig->CHPEMetadataPointer - NtHeaders->OptionalHeader.ImageBase));
}

static BOOL WriteCopy(PCWSTR Path, const BYTE *File, DWORD Size)
{
    HANDLE Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written = 0;
    BOOL Success;

    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(Handle, File, Size, &Written, NULL) && Written == Size;
    CloseHandle(Handle);
    return Success;
}

static LONG CALLBACK ExceptionHandler(PEXCEPTION_POINTERS Pointers)
{
    if (Pointers->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || Pointers->ExceptionRecord->ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION)
    {
        ok(FALSE, "exception %#lx at %p\n", Pointers->ExceptionRecord->ExceptionCode, Pointers->ExceptionRecord->ExceptionAddress);
        printf("metadata_version_parity: %ld tests executed (0 marked as todo, %ld failures), 0 skipped.\n", Checks, Failures);
        fflush(stdout);
        TerminateProcess(GetCurrentProcess(), 1);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void CompareImages(PBYTE First, PBYTE Second, DWORD Size, BOOL Unwind)
{
    DWORD Rva, Native = 0, Different = 0, DifferentUnwind = 0, Entries = 0;
    DWORD64 Base;
    PBYTE Entry1, Entry2;

    for (Rva = 0; Rva < Size; Rva += 0x1000)
    {
        Native += IsEcCode((ULONG_PTR)First + Rva);
        Different += IsEcCode((ULONG_PTR)First + Rva) != IsEcCode((ULONG_PTR)Second + Rva);
    }
    ok(Native != 0, "the version 1 image has no native page\n");
    ok(Different == 0, "%lu of %lu native pages differ\n", Different, Native);
    if (!Unwind)
        return;
    for (Rva = 0; Rva < Size; Rva += 0x40)
    {
        Entry1 = LookupFunctionEntry((DWORD64)(ULONG_PTR)First + Rva, &Base, NULL);
        Entry2 = LookupFunctionEntry((DWORD64)(ULONG_PTR)Second + Rva, &Base, NULL);
        Entries += Entry1 != NULL;
        DifferentUnwind += (Entry1 ? Entry1 - First : 0) != (Entry2 ? Entry2 - Second : 0);
    }
    ok(Entries != 0, "the version 1 image has no function entry\n");
    ok(DifferentUnwind == 0, "%lu of %lu function entries differ\n", DifferentUnwind, Entries);
}

int main(void)
{
    WCHAR Source[MAX_PATH], Directory[MAX_PATH], Paths[2][MAX_PATH];
    PGET_FILE_VERSION_INFO_SIZE GetSize;
    HMODULE Modules[2], NtDll = GetModuleHandleW(L"ntdll.dll");
    DWORD Size, Read = 0, Version, Handle, ImageSize, Sizes[2] = { 0, 0 };
    PDWORD Metadata;
    HANDLE File;
    PBYTE Data;
    int i;

    IsEcCode = (PRTL_IS_EC_CODE)GetProcAddress(NtDll, "RtlIsEcCode");
    LookupFunctionEntry = (PRTL_LOOKUP_FUNCTION_ENTRY)GetProcAddress(NtDll, "RtlLookupFunctionEntry");
    GetSystemDirectoryW(Source, MAX_PATH);
    lstrcatW(Source, L"\\version.dll");
    File = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    Size = File == INVALID_HANDLE_VALUE ? 0 : GetFileSize(File, NULL);
    Data = HeapAlloc(GetProcessHeap(), 0, Size + 1);
    if (!IsEcCode || !Size || !Data || !ReadFile(File, Data, Size, &Read, NULL) || Read != Size || !(Metadata = FindMetadata(Data)))
    {
        printf("metadata_version_parity: Tests skipped: no ARM64EC image on this machine\n");
        return 0;
    }
    CloseHandle(File);
    ImageSize = ((PIMAGE_NT_HEADERS64)(Data + ((PIMAGE_DOS_HEADER)Data)->e_lfanew))->OptionalHeader.SizeOfImage;
    AddVectoredExceptionHandler(1, ExceptionHandler);
    GetTempPathW(MAX_PATH, Directory);

    for (i = 0; i < 2; i++)
    {
        Version = i + 1;
        Metadata[METADATA_VERSION] = Version;
        if (Version == 2)
            ZeroMemory(&Metadata[METADATA_AUX_DELAYLOAD_IAT], (METADATA_RESERVED_BITS - METADATA_AUX_DELAYLOAD_IAT + 1) * sizeof(DWORD));
        swprintf(Paths[i], MAX_PATH, L"%lsecmeta%lu.dll", Directory, Version);
        ok(WriteCopy(Paths[i], Data, Size), "cannot write %ls, error %lu\n", Paths[i], GetLastError());
    }

    Modules[0] = LoadLibraryExW(Paths[0], NULL, DONT_RESOLVE_DLL_REFERENCES);
    Modules[1] = LoadLibraryExW(Paths[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    ok(Modules[0] && Modules[1], "loading without initialization failed with %lu\n", GetLastError());
    if (Modules[0] && Modules[1])
        CompareImages((PBYTE)Modules[0], (PBYTE)Modules[1], ImageSize, TRUE);
    for (i = 0; i < 2; i++)
        if (Modules[i]) FreeLibrary(Modules[i]);

    for (i = 0; i < 2; i++)
    {
        Modules[i] = LoadLibraryW(Paths[i]);
        ok(Modules[i] != NULL, "version %d: LoadLibraryW failed with %lu\n", i + 1, GetLastError());
        GetSize = Modules[i] ? (PGET_FILE_VERSION_INFO_SIZE)GetProcAddress(Modules[i], "GetFileVersionInfoSizeW") : NULL;
        ok(GetSize != NULL, "version %d: the export is missing\n", i + 1);
        if (GetSize)
            Sizes[i] = GetSize(Source, &Handle);
    }
    ok(Sizes[0] != 0 && Sizes[0] == Sizes[1], "the calls returned %lu and %lu\n", Sizes[0], Sizes[1]);
    if (Modules[0] && Modules[1])
        CompareImages((PBYTE)Modules[0], (PBYTE)Modules[1], ImageSize, FALSE);
    for (i = 0; i < 2; i++)
    {
        if (Modules[i])
            ok(FreeLibrary(Modules[i]), "version %d: FreeLibrary failed with %lu\n", i + 1, GetLastError());
        ok(DeleteFileW(Paths[i]), "version %d: DeleteFileW failed with %lu\n", i + 1, GetLastError());
    }
    printf("metadata_version_parity: %ld tests executed (0 marked as todo, %ld failures), 0 skipped.\n", Checks, Failures);
    return Failures != 0;
}
