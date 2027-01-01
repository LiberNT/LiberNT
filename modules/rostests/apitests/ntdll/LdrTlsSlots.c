/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the TLS slots of a process, and the alignment and the indices of the TLS data of modules
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SECTION_RVA    0x1000
#define IMAGE_BYTES    0x2000
#define FILE_ALIGNMENT 0x200
#define DATA_SIZE      24
#define IMAGE_BASE     0x10000000

typedef struct _TLS_SECTION
{
    IMAGE_TLS_DIRECTORY Directory;
    ULONG_PTR Callbacks[1];
    CHAR Data[DATA_SIZE];
    ULONG Index;
    ULONG Reserved;
    IMAGE_BASE_RELOCATION Relocation;
    USHORT Fixups[4];
    IMAGE_IMPORT_DESCRIPTOR Imports[2];
    IMAGE_THUNK_DATA OriginalThunks[2];
    IMAGE_THUNK_DATA Thunks[2];
    CHAR ImportedModule[16];
    USHORT Hint;
    CHAR ImportedFunction[14];
} TLS_SECTION, *PTLS_SECTION;

typedef struct _TLS_FILE
{
    union
    {
        struct
        {
            IMAGE_DOS_HEADER Dos;
            IMAGE_NT_HEADERS Nt;
            IMAGE_SECTION_HEADER Section;
        } Headers;
        UCHAR HeaderBytes[FILE_ALIGNMENT];
    };
    union
    {
        TLS_SECTION Tls;
        UCHAR SectionBytes[FILE_ALIGNMENT];
    };
} TLS_FILE;

C_ASSERT(sizeof(TLS_FILE) == 2 * FILE_ALIGNMENT);

typedef enum _DEFECT
{
    NoDefect,
    IndexOutside,
    DataOutside,
    DataBackwards,
} DEFECT;

#define TLS_RVA(Field) (SECTION_RVA + (ULONG)FIELD_OFFSET(TLS_SECTION, Field))
#ifdef _WIN64
#define TLS_FIXUP(Field) (USHORT)((IMAGE_REL_BASED_DIR64 << 12) | FIELD_OFFSET(TLS_SECTION, Directory.Field))
#else
#define TLS_FIXUP(Field) (USHORT)((IMAGE_REL_BASED_HIGHLOW << 12) | FIELD_OFFSET(TLS_SECTION, Directory.Field))
#endif

static
VOID
BuildModule(
    _Out_ TLS_FILE *File,
    _In_ ULONG AlignmentCode,
    _In_ DEFECT Defect)
{
    PIMAGE_OPTIONAL_HEADER Header = &File->Headers.Nt.OptionalHeader;
    PIMAGE_TLS_DIRECTORY Directory = &File->Tls.Directory;

    RtlZeroMemory(File, sizeof(*File));
    File->Headers.Dos.e_magic = IMAGE_DOS_SIGNATURE;
    File->Headers.Dos.e_lfanew = FIELD_OFFSET(TLS_FILE, Headers.Nt);
    File->Headers.Nt.Signature = IMAGE_NT_SIGNATURE;
    File->Headers.Nt.FileHeader.Machine = RtlImageNtHeader(NtCurrentPeb()->ImageBaseAddress)->FileHeader.Machine;
    File->Headers.Nt.FileHeader.NumberOfSections = 1;
    File->Headers.Nt.FileHeader.SizeOfOptionalHeader = sizeof(*Header);
    File->Headers.Nt.FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL;
    Header->Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    Header->ImageBase = IMAGE_BASE;
    Header->SectionAlignment = 0x1000;
    Header->FileAlignment = FILE_ALIGNMENT;
    Header->MajorOperatingSystemVersion = Header->MajorSubsystemVersion = 6;
    Header->SizeOfImage = IMAGE_BYTES;
    Header->SizeOfHeaders = FILE_ALIGNMENT;
    Header->Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    Header->DllCharacteristics = IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE | IMAGE_DLLCHARACTERISTICS_NX_COMPAT;
    Header->NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Header->DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].VirtualAddress = TLS_RVA(Directory);
    Header->DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].Size = sizeof(*Directory);
    Header->DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = TLS_RVA(Relocation);
    Header->DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size = sizeof(File->Tls.Relocation) + sizeof(File->Tls.Fixups);
    Header->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = TLS_RVA(Imports);
    Header->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = sizeof(File->Tls.Imports);
    RtlCopyMemory(File->Headers.Section.Name, ".data", 5);
    File->Headers.Section.Misc.VirtualSize = FILE_ALIGNMENT;
    File->Headers.Section.VirtualAddress = SECTION_RVA;
    File->Headers.Section.SizeOfRawData = FILE_ALIGNMENT;
    File->Headers.Section.PointerToRawData = FILE_ALIGNMENT;
    File->Headers.Section.Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;

    Directory->StartAddressOfRawData = IMAGE_BASE + TLS_RVA(Data);
    Directory->EndAddressOfRawData = Directory->StartAddressOfRawData + DATA_SIZE;
    Directory->AddressOfIndex = IMAGE_BASE + TLS_RVA(Index);
    Directory->AddressOfCallBacks = IMAGE_BASE + TLS_RVA(Callbacks);
    Directory->Characteristics = AlignmentCode << 20;
    if (Defect == IndexOutside)
        Directory->AddressOfIndex = IMAGE_BASE + IMAGE_BYTES + 0x10000;
    if (Defect == DataOutside)
        Directory->EndAddressOfRawData = IMAGE_BASE + IMAGE_BYTES + 0x10000;
    if (Defect == DataBackwards)
        Directory->EndAddressOfRawData = Directory->StartAddressOfRawData - 8;
    RtlFillMemory(File->Tls.Data, DATA_SIZE, 'T');
    File->Tls.Index = MAXULONG;
    File->Tls.Relocation.VirtualAddress = SECTION_RVA;
    File->Tls.Relocation.SizeOfBlock = sizeof(File->Tls.Relocation) + sizeof(File->Tls.Fixups);
    File->Tls.Fixups[0] = TLS_FIXUP(StartAddressOfRawData);
    File->Tls.Fixups[1] = TLS_FIXUP(EndAddressOfRawData);
    File->Tls.Fixups[2] = TLS_FIXUP(AddressOfIndex);
    File->Tls.Fixups[3] = TLS_FIXUP(AddressOfCallBacks);

    /* Without an import the module gets no TLS data */
    File->Tls.Imports[0].OriginalFirstThunk = TLS_RVA(OriginalThunks);
    File->Tls.Imports[0].FirstThunk = TLS_RVA(Thunks);
    File->Tls.Imports[0].Name = TLS_RVA(ImportedModule);
    File->Tls.OriginalThunks[0].u1.AddressOfData = File->Tls.Thunks[0].u1.AddressOfData = TLS_RVA(Hint);
    strcpy(File->Tls.ImportedModule, "kernel32.dll");
    strcpy(File->Tls.ImportedFunction, "GetLastError");
}

static
PVOID
LoadTlsModule(
    _Out_writes_(MAX_PATH) PWSTR FileName,
    _In_ ULONG Number,
    _In_ ULONG AlignmentCode,
    _In_ DEFECT Defect,
    _Out_ PNTSTATUS Status)
{
    WCHAR Directory[MAX_PATH];
    UNICODE_STRING Name;
    PVOID Module = NULL;
    TLS_FILE File;
    HANDLE Handle;
    DWORD Written = 0;

    BuildModule(&File, AlignmentCode, Defect);
    GetTempPathW(_countof(Directory), Directory);
    StringCchPrintfW(FileName, MAX_PATH, L"%lstlsslots%lx-%lu.dll", Directory, GetCurrentProcessId(), Number);
    Handle = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", FileName, GetLastError());
    WriteFile(Handle, &File, sizeof(File), &Written, NULL);
    CloseHandle(Handle);
    ok(Written == sizeof(File), "%lu bytes were written\n", Written);

    RtlInitUnicodeString(&Name, FileName);
    *Status = LdrLoadDll(NULL, NULL, &Name, &Module);
    return NT_SUCCESS(*Status) ? Module : NULL;
}

static
ULONG
IndexOf(
    _In_ PVOID Module)
{
    return ((PTLS_SECTION)((PUCHAR)Module + SECTION_RVA))->Index;
}

/* Nothing is reserved behind the first 64 slots, so the next one is number 64 */
static
VOID
TestSlots(VOID)
{
    static DWORD Slots[2048];
    ULONG Count, Highest = 0, i;
    BOOLEAN Found = FALSE;

    for (Count = 0; Count < RTL_NUMBER_OF(Slots); Count++)
    {
        Slots[Count] = TlsAlloc();
        if (Slots[Count] == TLS_OUT_OF_INDEXES)
            break;
        Found |= Slots[Count] == 64;
        Highest = max(Highest, Slots[Count]);
    }
    ok(Found, "Slot 64 was never given\n");
    ok(Highest == 64 + 1023, "The highest slot is %lu\n", Highest);
    for (i = 0; i < Count; i++)
        ok(TlsFree(Slots[i]), "Slot %lu cannot be freed: %lu\n", Slots[i], GetLastError());
}

static
DWORD
WINAPI
CheckThread(
    _In_ PVOID Parameter)
{
    PVOID *Modules = Parameter, *Vector = NtCurrentTeb()->ThreadLocalStoragePointer;
    ULONG Code;
    ULONG_PTR Block;

    for (Code = 0; Code <= 14; Code++)
    {
        if (Modules[Code] == NULL)
            continue;
        Block = (ULONG_PTR)Vector[IndexOf(Modules[Code])];
        ok(Block != 0 && (Code == 0 || !(Block & ((1UL << (Code - 1)) - 1))), "Alignment code %lu: the data is at %p\n", Code, (PVOID)Block);
        ok(Block != 0 && *(PCHAR)Block == 'T' && *(PCHAR)(Block + DATA_SIZE - 1) == 'T', "Alignment code %lu: wrong data\n", Code);
    }
    return 0;
}

static
VOID
TestAlignment(VOID)
{
    static WCHAR FileNames[15][MAX_PATH];
    PVOID Modules[15];
    NTSTATUS Status;
    HANDLE Thread;
    ULONG Code;

    for (Code = 0; Code <= 14; Code++)
    {
        Modules[Code] = LoadTlsModule(FileNames[Code], Code, Code, NoDefect, &Status);
        ok(Status == STATUS_SUCCESS, "Alignment code %lu: returned 0x%08lx\n", Code, Status);
    }
    CheckThread(Modules);
    Thread = CreateThread(NULL, 0, CheckThread, Modules, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    for (Code = 0; Code <= 14; Code++)
    {
        if (Modules[Code] != NULL)
            LdrUnloadDll(Modules[Code]);
        DeleteFileW(FileNames[Code]);
    }
}

/* The index of a module that is gone is given again */
static
VOID
TestIndexIsGivenAgain(VOID)
{
    WCHAR FileNames[3][MAX_PATH];
    PVOID First, Second, Third;
    NTSTATUS Status;
    ULONG Index;

    First = LoadTlsModule(FileNames[0], 20, 0, NoDefect, &Status);
    ok(Status == STATUS_SUCCESS, "Returned 0x%08lx\n", Status);
    Second = LoadTlsModule(FileNames[1], 21, 0, NoDefect, &Status);
    ok(Status == STATUS_SUCCESS, "Returned 0x%08lx\n", Status);
    if (First != NULL && Second != NULL)
    {
        Index = IndexOf(First);
        ok(Index != IndexOf(Second), "Both modules have index %lu\n", Index);
        LdrUnloadDll(First);
        Third = LoadTlsModule(FileNames[2], 22, 0, NoDefect, &Status);
        ok(Status == STATUS_SUCCESS, "Returned 0x%08lx\n", Status);
        if (Third != NULL)
        {
            ok(IndexOf(Third) == Index, "The index is %lu, not %lu\n", IndexOf(Third), Index);
            LdrUnloadDll(Third);
        }
        LdrUnloadDll(Second);
        DeleteFileW(FileNames[2]);
    }
    DeleteFileW(FileNames[0]);
    DeleteFileW(FileNames[1]);
}

static
VOID
TestDefects(VOID)
{
    WCHAR FileName[MAX_PATH];
    NTSTATUS Status;
    PVOID Module;
    ULONG Defect;

    for (Defect = IndexOutside; Defect <= DataBackwards; Defect++)
    {
        Module = LoadTlsModule(FileName, 30 + Defect, 0, Defect, &Status);
        if (Defect == DataBackwards)
            ok(Status == STATUS_INVALID_IMAGE_FORMAT, "Returned 0x%08lx\n", Status);
        else
            ok(!NT_SUCCESS(Status), "Defect %lu: returned 0x%08lx\n", Defect, Status);
        if (Module != NULL)
            LdrUnloadDll(Module);
        DeleteFileW(FileName);
    }
}

START_TEST(LdrTlsSlots)
{
    TestSlots();
    TestAlignment();
    TestIndexIsGivenAgain();
    TestDefects();
}
