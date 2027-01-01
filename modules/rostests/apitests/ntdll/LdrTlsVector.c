/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a thread's TLS vector stays readable after loading more TLS modules
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define MODULE_COUNT    24
#define FILE_ALIGNMENT  0x200
#define SECTION_RVA     0x1000
#define SECTION_BYTES   0x200
#define FILL_BYTE       0xCC
#define FILL_MAX_SIZE   0x400
#define FILL_PER_SIZE   32

typedef struct _TLS_SECTION
{
    IMAGE_TLS_DIRECTORY Directory;
    ULONG_PTR Callbacks[1];
    CHAR Data[16];
    ULONG Index;
    IMAGE_BASE_RELOCATION Relocation;
    USHORT Fixups[4];
    IMAGE_IMPORT_DESCRIPTOR Imports[2];
    IMAGE_THUNK_DATA OriginalThunks[2];
    IMAGE_THUNK_DATA Thunks[2];
    CHAR ImportedModule[16];
    struct
    {
        USHORT Hint;
        CHAR Name[14];
    } ImportedFunction;
} TLS_SECTION, *PTLS_SECTION;

C_ASSERT(sizeof(TLS_SECTION) <= SECTION_BYTES);
C_ASSERT(sizeof(IMAGE_DOS_HEADER) + sizeof(IMAGE_NT_HEADERS) + sizeof(IMAGE_SECTION_HEADER) <= FILE_ALIGNMENT);

typedef struct _TLS_FILE
{
    union
    {
        BYTE Bytes[FILE_ALIGNMENT];
        ULONG_PTR Align;
    } Headers;
    union
    {
        TLS_SECTION Tls;
        BYTE Bytes[SECTION_BYTES];
    } Section;
} TLS_FILE;

#define TLS_RVA(Field) (SECTION_RVA + (ULONG)FIELD_OFFSET(TLS_SECTION, Field))
#ifdef _WIN64
/* Windows 11 refuses an ARM64 image based below 4 GB */
#define TLS_IMAGE_BASE 0x180000000ULL
#define TLS_FIXUP(Field) (USHORT)((IMAGE_REL_BASED_DIR64 << 12) | FIELD_OFFSET(TLS_SECTION, Directory.Field))
#else
#define TLS_IMAGE_BASE 0x10000000
#define TLS_FIXUP(Field) (USHORT)((IMAGE_REL_BASED_HIGHLOW << 12) | FIELD_OFFSET(TLS_SECTION, Directory.Field))
#endif

static
BOOLEAN
WriteTlsModule(
    _In_ PCWSTR FileName)
{
    static TLS_FILE File;
    PIMAGE_NT_HEADERS HostHeaders = RtlImageNtHeader(NtCurrentPeb()->ImageBaseAddress);
    PIMAGE_DOS_HEADER DosHeader = (PIMAGE_DOS_HEADER)File.Headers.Bytes;
    PIMAGE_NT_HEADERS NtHeaders = (PIMAGE_NT_HEADERS)(DosHeader + 1);
    PIMAGE_SECTION_HEADER Section;
    PTLS_SECTION Tls = &File.Section.Tls;
    ULONG_PTR ImageBase = TLS_IMAGE_BASE;
    HANDLE FileHandle;
    DWORD Written;
    BOOL Success;

    RtlZeroMemory(&File, sizeof(File));

    DosHeader->e_magic = IMAGE_DOS_SIGNATURE;
    DosHeader->e_lfanew = sizeof(*DosHeader);

    NtHeaders->Signature = IMAGE_NT_SIGNATURE;
    NtHeaders->FileHeader.Machine = HostHeaders->FileHeader.Machine;
    NtHeaders->FileHeader.NumberOfSections = 1;
    NtHeaders->FileHeader.SizeOfOptionalHeader = sizeof(NtHeaders->OptionalHeader);
    NtHeaders->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL;
    NtHeaders->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    NtHeaders->OptionalHeader.ImageBase = ImageBase;
    NtHeaders->OptionalHeader.SectionAlignment = 0x1000;
    NtHeaders->OptionalHeader.FileAlignment = FILE_ALIGNMENT;
    NtHeaders->OptionalHeader.MajorOperatingSystemVersion = 6;
    NtHeaders->OptionalHeader.MajorSubsystemVersion = 6;
    NtHeaders->OptionalHeader.MinorSubsystemVersion = 2;
    NtHeaders->OptionalHeader.SizeOfImage = 0x2000;
    NtHeaders->OptionalHeader.SizeOfHeaders = FILE_ALIGNMENT;
    NtHeaders->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    NtHeaders->OptionalHeader.DllCharacteristics = IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE |
                                                   IMAGE_DLLCHARACTERISTICS_NX_COMPAT;
    NtHeaders->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].VirtualAddress = TLS_RVA(Directory);
    NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].Size = sizeof(Tls->Directory);
    NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress = TLS_RVA(Relocation);
    NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size =
        sizeof(Tls->Relocation) + sizeof(Tls->Fixups);

    NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = TLS_RVA(Imports);
    NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = sizeof(Tls->Imports);

    Section = IMAGE_FIRST_SECTION(NtHeaders);
    memcpy(Section->Name, ".data", 5);
    Section->Misc.VirtualSize = SECTION_BYTES;
    Section->VirtualAddress = SECTION_RVA;
    Section->SizeOfRawData = SECTION_BYTES;
    Section->PointerToRawData = FILE_ALIGNMENT;
    Section->Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;

    Tls->Directory.StartAddressOfRawData = ImageBase + TLS_RVA(Data);
    Tls->Directory.EndAddressOfRawData = ImageBase + TLS_RVA(Data) + sizeof(Tls->Data);
    Tls->Directory.AddressOfIndex = ImageBase + TLS_RVA(Index);
    Tls->Directory.AddressOfCallBacks = ImageBase + TLS_RVA(Callbacks);
    strcpy(Tls->Data, "tls data");
    Tls->Index = MAXULONG;
    Tls->Relocation.VirtualAddress = SECTION_RVA;
    Tls->Relocation.SizeOfBlock = sizeof(Tls->Relocation) + sizeof(Tls->Fixups);
    Tls->Fixups[0] = TLS_FIXUP(StartAddressOfRawData);
    Tls->Fixups[1] = TLS_FIXUP(EndAddressOfRawData);
    Tls->Fixups[2] = TLS_FIXUP(AddressOfIndex);
    Tls->Fixups[3] = TLS_FIXUP(AddressOfCallBacks);

    Tls->Imports[0].OriginalFirstThunk = TLS_RVA(OriginalThunks);
    Tls->Imports[0].FirstThunk = TLS_RVA(Thunks);
    Tls->Imports[0].Name = TLS_RVA(ImportedModule);
    Tls->OriginalThunks[0].u1.AddressOfData = TLS_RVA(ImportedFunction);
    Tls->Thunks[0].u1.AddressOfData = TLS_RVA(ImportedFunction);
    strcpy(Tls->ImportedModule, "kernel32.dll");
    strcpy(Tls->ImportedFunction.Name, "GetLastError");

    FileHandle = CreateFileW(FileName, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (FileHandle == INVALID_HANDLE_VALUE)
        return FALSE;

    Success = WriteFile(FileHandle, &File, sizeof(File), &Written, NULL);
    CloseHandle(FileHandle);
    return Success && Written == sizeof(File);
}

static
VOID
OverwriteFreeHeapBlocks(VOID)
{
    PVOID *Blocks;
    ULONG Count = 0, Size, i;

    Blocks = HeapAlloc(GetProcessHeap(), 0, (FILL_MAX_SIZE / 8) * FILL_PER_SIZE * sizeof(*Blocks));
    if (!Blocks)
    {
        skip("Out of memory\n");
        return;
    }

    for (Size = 8; Size <= FILL_MAX_SIZE; Size += 8)
    {
        for (i = 0; i < FILL_PER_SIZE; i++)
        {
            Blocks[Count] = HeapAlloc(GetProcessHeap(), 0, Size);
            if (Blocks[Count])
                memset(Blocks[Count++], FILL_BYTE, Size);
        }
    }

    while (Count)
        HeapFree(GetProcessHeap(), 0, Blocks[--Count]);
    HeapFree(GetProcessHeap(), 0, Blocks);
}

typedef struct _OBSERVER
{
    HANDLE Thread;
    HANDLE Loaded;
    HANDLE Seen;
    const ULONG *Indices;
    PVOID *Vectors[MODULE_COUNT];
    PVOID TlsBlocks[MODULE_COUNT];
    ULONG Count;
} OBSERVER;

static
DWORD WINAPI
ObserverThread(
    _In_ PVOID Parameter)
{
    OBSERVER *Observer = Parameter;
    ULONG i;

    for (;;)
    {
        WaitForSingleObject(Observer->Loaded, INFINITE);
        if (Observer->Count == MODULE_COUNT || !Observer->Indices[Observer->Count])
            break;
        i = Observer->Count++;
        Observer->Vectors[i] = NtCurrentTeb()->ThreadLocalStoragePointer;
        Observer->TlsBlocks[i] = Observer->Vectors[i] ? Observer->Vectors[i][Observer->Indices[i]] : NULL;
        SetEvent(Observer->Seen);
    }
    return 0;
}

static
VOID
CheckVectors(
    _In_ PCSTR Thread,
    _In_ PVOID **Vectors,
    _In_ PVOID *TlsBlocks,
    _In_ const ULONG *Indices,
    _In_ ULONG Count)
{
    ULONG i, j;

    for (i = 0; i < Count; i++)
    {
        for (j = 0; Vectors[i] && j <= i; j++)
        {
            ok(Vectors[i][Indices[j]] == TlsBlocks[j],
               "%s vector %lu has %p for module %lu, expected %p\n",
               Thread, i, Vectors[i][Indices[j]], j, TlsBlocks[j]);
        }
    }
}

static
DWORD WINAPI
LateThread(
    _In_ PVOID Parameter)
{
    const ULONG *Indices = Parameter;
    PVOID *Vector = NtCurrentTeb()->ThreadLocalStoragePointer;
    ULONG i;

    ok(Vector != NULL, "A new thread has no TLS vector\n");
    for (i = 0; Vector && i < MODULE_COUNT && Indices[i]; i++)
    {
        ok(Vector[Indices[i]] != NULL, "A new thread has no TLS block for module %lu\n", i);
        if (Vector[Indices[i]])
            ok_str((PCSTR)Vector[Indices[i]], "tls data");
    }
    return 0;
}

typedef struct _ENDED_THREAD
{
    HANDLE Ended;
    HANDLE Loaded;
    PVOID *VectorBefore;
    PVOID *VectorAfter;
    PVOID *VectorAfterLoad;
} ENDED_THREAD;

static
DWORD WINAPI
EndedThread(
    _In_ PVOID Parameter)
{
    ENDED_THREAD *State = Parameter;

    State->VectorBefore = NtCurrentTeb()->ThreadLocalStoragePointer;
    LdrShutdownThread();
    State->VectorAfter = NtCurrentTeb()->ThreadLocalStoragePointer;
    NtSetEvent(State->Ended, NULL);
    NtWaitForSingleObject(State->Loaded, FALSE, NULL);
    State->VectorAfterLoad = NtCurrentTeb()->ThreadLocalStoragePointer;
    NtTerminateThread(NtCurrentThread(), 0);
    return 0;
}

static
VOID
TestLoadBesideEndedThread(
    _In_ PCWSTR TempPath)
{
    WCHAR FileName[MAX_PATH];
    ENDED_THREAD State = { NULL };
    HMODULE Module;
    HANDLE Thread;

    StringCchPrintfW(FileName, _countof(FileName), L"%lstlsvector%lu-ended.dll", TempPath, GetCurrentProcessId());
    if (!WriteTlsModule(FileName))
    {
        ok(FALSE, "Writing %ls failed with %lu\n", FileName, GetLastError());
        return;
    }

    State.Ended = CreateEventW(NULL, FALSE, FALSE, NULL);
    State.Loaded = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, EndedThread, &State, 0, NULL);
    ok(State.Ended && State.Loaded && Thread, "No thread: %lu\n", GetLastError());
    if (State.Ended && State.Loaded && Thread)
    {
        WaitForSingleObject(State.Ended, INFINITE);
        ok(State.VectorBefore != NULL, "The thread had no TLS vector\n");
        ok(State.VectorAfter == NULL, "The ended thread still has TLS vector %p, was %p\n",
           State.VectorAfter, State.VectorBefore);

        Module = LoadLibraryW(FileName);
        ok(Module != NULL, "Loading %ls failed with %lu\n", FileName, GetLastError());
        ok(HeapValidate(GetProcessHeap(), 0, NULL), "The heap is damaged\n");

        SetEvent(State.Loaded);
        WaitForSingleObject(Thread, INFINITE);
        ok(State.VectorAfterLoad == NULL, "The load gave the ended thread TLS vector %p\n", State.VectorAfterLoad);
        if (Module)
            FreeLibrary(Module);
    }

    if (Thread)
        CloseHandle(Thread);
    if (State.Loaded)
        CloseHandle(State.Loaded);
    if (State.Ended)
        CloseHandle(State.Ended);
    DeleteFileW(FileName);
}

START_TEST(LdrTlsVector)
{
    WCHAR TempPath[MAX_PATH], FileNames[MODULE_COUNT][MAX_PATH];
    HMODULE Modules[MODULE_COUNT] = { NULL };
    PVOID *Vectors[MODULE_COUNT] = { NULL };
    PVOID TlsBlocks[MODULE_COUNT] = { NULL };
    ULONG Indices[MODULE_COUNT] = { 0 };
    OBSERVER Observer = { NULL };
    PTLS_SECTION Tls;
    ULONG Loaded, Moves = 0;
    HANDLE Thread;

    GetTempPathW(_countof(TempPath), TempPath);

    Observer.Indices = Indices;
    Observer.Loaded = CreateEventW(NULL, FALSE, FALSE, NULL);
    Observer.Seen = CreateEventW(NULL, FALSE, FALSE, NULL);
    Observer.Thread = CreateThread(NULL, 0, ObserverThread, &Observer, 0, NULL);
    ok(Observer.Loaded && Observer.Seen && Observer.Thread, "No observer thread: %lu\n", GetLastError());
    if (!Observer.Loaded || !Observer.Seen || !Observer.Thread)
        return;

    for (Loaded = 0; Loaded < MODULE_COUNT; Loaded++)
    {
        StringCchPrintfW(FileNames[Loaded], MAX_PATH, L"%lstlsvector%lu-%lu.dll", TempPath, GetCurrentProcessId(), Loaded);
        if (!WriteTlsModule(FileNames[Loaded]))
        {
            ok(FALSE, "Writing %ls failed with %lu\n", FileNames[Loaded], GetLastError());
            break;
        }

        Modules[Loaded] = LoadLibraryW(FileNames[Loaded]);
        ok(Modules[Loaded] != NULL, "Loading %ls failed with %lu\n", FileNames[Loaded], GetLastError());
        if (!Modules[Loaded])
        {
            DeleteFileW(FileNames[Loaded]);
            break;
        }

        Tls = (PTLS_SECTION)((PBYTE)Modules[Loaded] + SECTION_RVA);
        Indices[Loaded] = Tls->Index;
        ok(Indices[Loaded] != MAXULONG, "Module %lu has no TLS index\n", Loaded);
        if (Indices[Loaded] == MAXULONG)
        {
            FreeLibrary(Modules[Loaded]);
            DeleteFileW(FileNames[Loaded]);
            break;
        }

        Vectors[Loaded] = NtCurrentTeb()->ThreadLocalStoragePointer;
        TlsBlocks[Loaded] = Vectors[Loaded][Indices[Loaded]];
        ok(TlsBlocks[Loaded] != NULL, "Module %lu has no TLS block\n", Loaded);
        if (TlsBlocks[Loaded])
            ok_str((PCSTR)TlsBlocks[Loaded], "tls data");
        if (Loaded && Vectors[Loaded] != Vectors[Loaded - 1])
            Moves++;

        SetEvent(Observer.Loaded);
        WaitForSingleObject(Observer.Seen, INFINITE);
        ok(Observer.TlsBlocks[Loaded] != NULL && Observer.TlsBlocks[Loaded] != TlsBlocks[Loaded],
           "Another thread has block %p for module %lu\n", Observer.TlsBlocks[Loaded], Loaded);
    }

    ok(Moves != 0, "The TLS vector never moved\n");
    OverwriteFreeHeapBlocks();

    CheckVectors("Loading thread", Vectors, TlsBlocks, Indices, Loaded);
    CheckVectors("Other thread", Observer.Vectors, Observer.TlsBlocks, Indices, Observer.Count);

    Thread = CreateThread(NULL, 0, LateThread, Indices, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }

    Observer.Count = MODULE_COUNT;
    SetEvent(Observer.Loaded);
    WaitForSingleObject(Observer.Thread, INFINITE);
    CloseHandle(Observer.Thread);
    CloseHandle(Observer.Loaded);
    CloseHandle(Observer.Seen);

    TestLoadBesideEndedThread(TempPath);

    while (Loaded--)
    {
        FreeLibrary(Modules[Loaded]);
        DeleteFileW(FileNames[Loaded]);
    }
}
