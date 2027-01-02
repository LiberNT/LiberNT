/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A module loaded from a file handle keeps the name of its image, however long the path is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/dbghelp/pe_module.c"
#include <hostcheck.h>
#include <sys/wait.h>
#include <unistd.h>

#define IMAGE_BASE 0x10000000ULL
#define FILE_HANDLE ((HANDLE)(ULONG_PTR)0x40)
#define MAP_HANDLE ((HANDLE)(ULONG_PTR)0x44)
#define PROCESS_HANDLE ((HANDLE)(ULONG_PTR)0x48)

unsigned dbghelp_options = SYMOPT_DEFERRED_LOADS;
BOOL dbghelp_opt_native, dbghelp_opt_extension_api, dbghelp_opt_real_path;
struct cpu *dbghelp_current_cpu;

static struct process Process;
static struct cpu Cpu;
static struct symt_module TopSymbol;
static struct
{
    IMAGE_DOS_HEADER Dos;
    IMAGE_NT_HEADERS64 Nt;
} Image;
static DWORD LastError;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line,
                const char *Format, ...)
{
    (void)Class; (void)Channel; (void)File; (void)Function; (void)Line; (void)Format;
    return 0;
}

wchar_t *_wcsdup(const wchar_t *Text)
{
    size_t Bytes = (wcslen(Text) + 1) * sizeof(*Text);

    return memcpy(malloc(Bytes), Text, Bytes);
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

HANDLE WINAPI HeapCreate(DWORD Flags, SIZE_T InitialSize, SIZE_T MaximumSize)
{
    (void)Flags; (void)InitialSize; (void)MaximumSize;
    return (HANDLE)(ULONG_PTR)0x2000;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap;
    return (Flags & HEAP_ZERO_MEMORY) ? calloc(1, Bytes) : malloc(Bytes);
}

LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Block, SIZE_T Bytes)
{
    (void)Heap; (void)Flags;
    return realloc(Block, Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    free(Block);
    return TRUE;
}

PVOID NTAPI RtlAllocateHeap(HANDLE Heap, ULONG Flags, SIZE_T Bytes)
{
    return HeapAlloc(Heap, Flags, Bytes);
}

PVOID NTAPI RtlReAllocateHeap(HANDLE Heap, ULONG Flags, PVOID Block, SIZE_T Bytes)
{
    return HeapReAlloc(Heap, Flags, Block, Bytes);
}

BOOLEAN NTAPI RtlFreeHeap(HANDLE Heap, ULONG Flags, PVOID Block)
{
    return HeapFree(Heap, Flags, Block);
}

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

DWORD WINAPI GetLastError(VOID)
{
    return LastError;
}

int WINAPI lstrlenW(LPCWSTR Text)
{
    return (int)wcslen(Text);
}

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    LPWSTR Next = Target;

    while ((*Next++ = *Source++) != 0)
        ;
    return Target;
}

LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, INT Size)
{
    INT Index;

    for (Index = 0; Index < Size - 1 && Source[Index]; Index++)
        Target[Index] = Source[Index];
    Target[Index] = 0;
    return Target;
}

INT WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCCH Source, INT SourceLength, LPWSTR Target, INT TargetLength)
{
    INT Length = (INT)strlen(Source) + 1, Index;

    (void)CodePage; (void)Flags; (void)SourceLength;
    for (Index = 0; Index < Length && Index < TargetLength; Index++)
        Target[Index] = (UCHAR)Source[Index];
    return Length;
}

HANDLE WINAPI CreateFileMappingW(HANDLE File, LPSECURITY_ATTRIBUTES Security, DWORD Protect, DWORD SizeHigh, DWORD SizeLow, LPCWSTR Name)
{
    (void)Security; (void)Protect; (void)SizeHigh; (void)SizeLow; (void)Name;
    HOST_CHECK(File == FILE_HANDLE);
    return MAP_HANDLE;
}

LPVOID WINAPI MapViewOfFile(HANDLE Mapping, DWORD Access, DWORD OffsetHigh, DWORD OffsetLow, SIZE_T Bytes)
{
    (void)Access; (void)OffsetHigh; (void)OffsetLow; (void)Bytes;
    HOST_CHECK(Mapping == MAP_HANDLE);
    return &Image;
}

BOOL WINAPI UnmapViewOfFile(LPCVOID Address)
{
    HOST_CHECK(Address == &Image);
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HOST_CHECK(Handle == MAP_HANDLE);
    return TRUE;
}

PIMAGE_NT_HEADERS NTAPI RtlImageNtHeader(HMODULE Base)
{
    HOST_CHECK((PVOID)Base == &Image);
    return (PIMAGE_NT_HEADERS)&Image.Nt;
}

NTSTATUS NTAPI NtQueryObject(HANDLE Handle, OBJECT_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length, PULONG Needed)
{
    static const WCHAR FileName[] = L"\\Device\\HarddiskVolume1\\image";
    OBJECT_NAME_INFORMATION *Information = Buffer;

    HOST_CHECK(Handle == FILE_HANDLE && Class == ObjectNameInformation);
    *Needed = sizeof(*Information) + sizeof(FileName);
    if (Length < *Needed)
        return STATUS_BUFFER_OVERFLOW;
    Information->Name.Buffer = (PWSTR)(Information + 1);
    Information->Name.Length = sizeof(FileName) - sizeof(WCHAR);
    Information->Name.MaximumLength = sizeof(FileName);
    memcpy(Information->Name.Buffer, FileName, sizeof(FileName));
    return STATUS_SUCCESS;
}

struct process *process_find_by_handle(HANDLE Handle)
{
    return Handle == PROCESS_HANDLE ? &Process : NULL;
}

struct cpu *cpu_find(DWORD Machine)
{
    HOST_CHECK(Machine == IMAGE_FILE_MACHINE_AMD64);
    return &Cpu;
}

struct symt_module *symt_new_module(struct module *Module)
{
    (void)Module;
    return &TopSymbol;
}

int source_rb_compare(const void *Key, const struct wine_rb_entry *Entry)
{
    (void)Key; (void)Entry;
    return 0;
}

static VOID MakePath(PWSTR Path, size_t Characters, PCWSTR FileName)
{
    size_t Index, Directory = Characters - wcslen(FileName);

    for (Index = 0; Index < Directory; Index++)
        Path[Index] = L'd';
    Path[0] = L'C';
    Path[1] = L':';
    Path[2] = L'\\';
    Path[Directory - 1] = L'\\';
    wcscpy(Path + Directory, FileName);
}

static VOID CheckLoaded(DWORD64 Base, PCWSTR Path)
{
    struct module *Module = Process.lmodules;

    HOST_CHECK(Base == IMAGE_BASE);
    HOST_CHECK(Module != NULL);
    if (!Module)
        return;
    HOST_CHECK(Module->next == NULL);
    HOST_CHECK(Module->module.BaseOfImage == IMAGE_BASE);
    HOST_CHECK(Module->module.ImageSize == 0x5000);
    HOST_CHECK(!wcscmp(Module->module.ModuleName, L"image"));
    HOST_CHECK(!wcscmp(Module->modulename, L"image"));
    HOST_CHECK(!wcsncmp(Module->module.LoadedImageName, Path, ARRAY_SIZE(Module->module.LoadedImageName) - 1));
    HOST_CHECK(!wcsncmp(Module->module.ImageName, Path, ARRAY_SIZE(Module->module.ImageName) - 1));
    HOST_CHECK(Module->real_path && !wcscmp(Module->real_path, L"\\Device\\HarddiskVolume1\\image"));
}

static VOID LoadWide(size_t Characters)
{
    WCHAR Path[2048];

    MakePath(Path, Characters, L"image.dll");
    CheckLoaded(SymLoadModuleExW(PROCESS_HANDLE, FILE_HANDLE, Path, NULL, IMAGE_BASE, 0, NULL, 0), Path);
}

static VOID LoadAnsi(size_t Characters)
{
    WCHAR Path[2048];
    CHAR PathA[2048];
    size_t Index;

    MakePath(Path, Characters, L"image.dll");
    for (Index = 0; Index <= Characters; Index++)
        PathA[Index] = (CHAR)Path[Index];
    CheckLoaded(SymLoadModuleEx(PROCESS_HANDLE, FILE_HANDLE, PathA, NULL, IMAGE_BASE, 0, NULL, 0), Path);
}

static VOID LoadWithoutName(size_t Characters)
{
    struct module *Module;

    (void)Characters;
    HOST_CHECK(SymLoadModuleExW(PROCESS_HANDLE, FILE_HANDLE, NULL, NULL, IMAGE_BASE, 0, NULL, 0) == IMAGE_BASE);
    Module = Process.lmodules;
    HOST_CHECK(Module != NULL && Module->module.LoadedImageName[0] == 0 && Module->module.ModuleName[0] == 0);
}

static VOID RunCase(const char *Name, VOID (*Case)(size_t), size_t Characters)
{
    int Status = 0;
    pid_t Child;

    fflush(NULL);
    Child = fork();
    if (Child == 0)
    {
        HostCheckFailures = 0;
        Case(Characters);
        fflush(NULL);
        _exit(HostCheckFailures ? 1 : 0);
    }
    waitpid(Child, &Status, 0);
    HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s, %zu characters: ended with 0x%x", Name, Characters, Status);
}

int main(void)
{
    static const size_t Lengths[] = { 20, MAX_PATH - 1, MAX_PATH, MAX_PATH + 1, 300, 2000 };
    size_t Index;

    Image.Dos.e_magic = IMAGE_DOS_SIGNATURE;
    Image.Nt.Signature = IMAGE_NT_SIGNATURE;
    Image.Nt.FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    Image.Nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    Image.Nt.OptionalHeader.ImageBase = 0x20000000;
    Image.Nt.OptionalHeader.SizeOfImage = 0x5000;

    RunCase("no name", LoadWithoutName, 0);
    for (Index = 0; Index < ARRAY_SIZE(Lengths); Index++)
    {
        RunCase("wide name", LoadWide, Lengths[Index]);
        RunCase("ANSI name", LoadAnsi, Lengths[Index]);
    }
    return HOST_CHECK_DONE();
}
