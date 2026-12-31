/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The log entry of an unhandled exception names files, offsets, functions and the cause
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>
#include "dll/win32/kernel32/client/faultlog.c"
#include <hostcheck.h>

#define STACK_FRAMES 3

/* An image with one section that holds the symbols */
static struct
{
    IMAGE_NT_HEADERS Headers;
    IMAGE_SECTION_HEADER Section;
    UCHAR Code[0x1000];
} Image;

static char Text[MAX_FRAMES * 64];
static UCHAR Block[SYMZ_MAX_BLOCK_SIZE + SYMZ_DECODER_WORK_SIZE];
static BOOLEAN HasSymbols, HasLines, NoBlock;
static ULONG Blocks, Hidden, Endless, Frame;
static PEB Peb;
static TEB Teb = {.ProcessEnvironmentBlock = &Peb};
static RTL_USER_PROCESS_PARAMETERS Parameters;

VOID HostUseProcessorBlock(PVOID Block);

static void Say(PCUNICODE_STRING Name)
{
    size_t Used = strlen(Text), i;

    for (i = 0; i < Name->Length / sizeof(WCHAR); i++)
        Text[Used + i] = (char)Name->Buffer[i];
    Text[Used + i] = 0;
}

ULONG __cdecl DbgPrintEx(ULONG Component, ULONG Level, PCSTR Format, ...)
{
    char Piece[64], Line[600];
    const char *At, *End;
    va_list ap;

    if (Component != DPFLTR_DEFAULT_ID || Level != DPFLTR_ERROR_LEVEL)
        Hidden++;
    va_start(ap, Format);
    for (At = Format; *At; At = End)
    {
        if (*At != '%')
        {
            End = At + strcspn(At, "%");
            strncat(Text, At, End - At);
            continue;
        }
        if (!strncmp(At, "%wZ", 3)) { End = At + 3; Say(va_arg(ap, PCUNICODE_STRING)); continue; }
        if (!strncmp(At, "%Ix", 3)) { End = At + 3; snprintf(Line, sizeof(Line), "%llx", (unsigned long long)va_arg(ap, ULONG_PTR)); }
        else if (*(At + 1) == 's') { End = At + 2; snprintf(Line, sizeof(Line), "%s", va_arg(ap, const char *)); }
        else { End = At + strcspn(At, "xu") + 1; snprintf(Piece, sizeof(Piece), "%s", !strncmp(At, "%08lx", 5) ? "%08x" : "%x"); snprintf(Line, sizeof(Line), Piece, va_arg(ap, ULONG)); }
        strcat(Text, Line);
    }
    va_end(ap);
    return 0;
}

NTSTATUS NTAPI NtQueryVirtualMemory(HANDLE Process, PVOID Address, MEMORY_INFORMATION_CLASS Class, PVOID Buffer, SIZE_T Length, PSIZE_T Returned)
{
    static const WCHAR Path[] = L"\\Device\\Disk\\game.dll";
    BOOLEAN Inside = (PUCHAR)Address >= (PUCHAR)&Image && (PUCHAR)Address < (PUCHAR)(&Image + 1);
    PMEMORY_BASIC_INFORMATION Memory = Buffer;
    PUNICODE_STRING Name = Buffer;

    if (Class == MemoryBasicInformation)
    {
        memset(Memory, 0, sizeof(*Memory));
        Memory->State = Address == (PVOID)0x30 ? MEM_FREE : MEM_COMMIT;
        Memory->Type = Inside ? MEM_IMAGE : MEM_PRIVATE;
        Memory->AllocationBase = Inside ? (PVOID)&Image : (PVOID)0x5000;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Class == MemorySectionName);
    if (!Inside)
        return STATUS_INVALID_ADDRESS;
    HOST_CHECK(Length >= sizeof(*Name) + sizeof(Path));
    Name->Buffer = (PWSTR)(Name + 1);
    memcpy(Name->Buffer, Path, sizeof(Path));
    Name->Length = sizeof(Path) - sizeof(WCHAR);
    Name->MaximumLength = sizeof(Path);
    return STATUS_SUCCESS;
}

PIMAGE_NT_HEADERS NTAPI RtlImageNtHeader(PVOID Base) { return Base == &Image ? &Image.Headers : NULL; }

LPVOID WINAPI VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD Type, DWORD Protect)
{
    HOST_CHECK(Size == sizeof(Block));
    if (NoBlock)
        return NULL;
    Blocks++;
    return Block;
}

BOOL WINAPI VirtualFree(LPVOID Address, SIZE_T Size, DWORD Type) { HOST_CHECK(Address == Block); Blocks--; return TRUE; }

BOOLEAN SymzLookup(const VOID *Table, ULONG TableSize, ULONG Rva, PVOID Unpacked, ULONG UnpackedSize, PVOID Work, ULONG WorkSize,
                   const char **Name, PULONG SymbolRva)
{
    HOST_CHECK(Table == (PUCHAR)&Image + Image.Section.VirtualAddress && TableSize == Image.Section.Misc.VirtualSize);
    strcpy(Unpacked, "Render");
    *Name = Unpacked;
    *SymbolRva = Rva - 4;
    return HasSymbols;
}

BOOLEAN SymzLookupLine(const VOID *Table, ULONG TableSize, ULONG Rva, PVOID Unpacked, ULONG UnpackedSize, PVOID Work, ULONG WorkSize,
                       const char **FileName, PULONG Line)
{
    strcpy(Unpacked, "render.c");
    *FileName = Unpacked;
    *Line = 0x77;
    return HasLines;
}

BOOL BasepArchUnwindFrame(PCONTEXT Context, PULONG_PTR ReturnAddress)
{
    static const ULONG_PTR Offsets[STACK_FRAMES] = {0x40, 0x50};

    if (Endless)
    {
        Endless++;
        *ReturnAddress = 0x30;
        return TRUE;
    }
    if (Frame == STACK_FRAMES)
        return FALSE;
    *ReturnAddress = Frame == STACK_FRAMES - 1 ? 0x9000 : (ULONG_PTR)Image.Code + Offsets[Frame];
    Frame++;
    return TRUE;
}

static void Report(NTSTATUS Code, PVOID Address, ULONG Count, const ULONG_PTR *Information, const char *Expected)
{
    EXCEPTION_RECORD Record = {Code};
    EXCEPTION_POINTERS Pointers = {&Record};
    static CONTEXT Context;
    ULONG i;

    Pointers.ContextRecord = &Context;
    Record.ExceptionAddress = Address;
    Record.NumberParameters = Count;
    for (i = 0; i < Count; i++)
        Record.ExceptionInformation[i] = Information[i];
    Text[0] = 0;
    BasepLogUnhandledException(&Pointers);
    HOST_CHECK_MSG(!strcmp(Text, Expected), "got\n%sexpected\n%s", Text, Expected);
    HOST_CHECK(Blocks == 0 && Hidden == 0);
}

int main(void)
{
    static WCHAR Program[] = L"C:\\game.exe";
    static const ULONG_PTR Read[] = {0, 0x10}, Write[] = {1, 0x20}, Execute[] = {8, 0x30};
    static const ULONG_PTR Missing[] = {(ULONG_PTR)"ntdll.dll", (ULONG_PTR)"NtNew"};
    static struct { ULONG Throw[4], Types[3], First[2], Second[2]; UCHAR Name1[40], Name2[40]; } Cxx;
    static const struct { PVOID Table; PCSTR What; ULONG_PTR More[3]; } Object = {NULL, "no such level"};
    ULONG_PTR Thrown[4] = {CXX_MAGIC_FIRST, (ULONG_PTR)&Object, (ULONG_PTR)Cxx.Throw, (ULONG_PTR)&Cxx};
    const ULONG Code = FIELD_OFFSET(__typeof__(Image), Code);
    char Expected[1024];

    Teb.NtTib.Self = &Teb.NtTib;
    HostUseProcessorBlock(&Teb);
    Peb.ProcessParameters = &Parameters;
    RtlInitUnicodeString(&Parameters.ImagePathName, Program);
    Image.Headers.FileHeader.NumberOfSections = 1;
    Image.Headers.FileHeader.SizeOfOptionalHeader = sizeof(Image.Headers.OptionalHeader);
    Image.Headers.OptionalHeader.SizeOfImage = sizeof(Image);
    memcpy(Image.Section.Name, ".text", 5);

    snprintf(Expected, sizeof(Expected), "Unhandled exception c0000005 in C:\\game.exe\n  reading 0x10\n  at game.dll + 0x%x\n"
             "  from game.dll + 0x%x\n  from game.dll + 0x%x\n  from 0x9000, in memory without a file\n", Code + 8, Code + 0x40, Code + 0x50);
    Report(STATUS_ACCESS_VIOLATION, Image.Code + 8, 2, Read, Expected);

    Frame = STACK_FRAMES;
    Report(STATUS_ACCESS_VIOLATION, (PVOID)0x30, 2, Execute,
           "Unhandled exception c0000005 in C:\\game.exe\n  executing 0x30\n  at 0x30, where nothing is mapped\n");
    Report(STATUS_IN_PAGE_ERROR, (PVOID)0x30, 2, Write,
           "Unhandled exception c0000006 in C:\\game.exe\n  writing 0x20\n  at 0x30, where nothing is mapped\n");
    Report(EXCEPTION_MISSING_FUNCTION, (PVOID)0x30, 2, Missing,
           "Unhandled exception 80000100 in C:\\game.exe\n  missing function ntdll.dll!NtNew\n  at 0x30, where nothing is mapped\n");
    Report(STATUS_ILLEGAL_INSTRUCTION, (PVOID)0x30, 0, NULL,
           "Unhandled exception c000001d in C:\\game.exe\n  at 0x30, where nothing is mapped\n");

    Cxx.Throw[3] = (ULONG)((PUCHAR)Cxx.Types - (PUCHAR)&Cxx);
    Cxx.Types[0] = 2;
    Cxx.Types[1] = (ULONG)((PUCHAR)Cxx.First - (PUCHAR)&Cxx);
    Cxx.Types[2] = (ULONG)((PUCHAR)Cxx.Second - (PUCHAR)&Cxx);
    Cxx.First[1] = (ULONG)(Cxx.Name1 - (PUCHAR)&Cxx);
    Cxx.Second[1] = (ULONG)(Cxx.Name2 - (PUCHAR)&Cxx);
    strcpy((char *)Cxx.Name1 + 2 * sizeof(PVOID), ".?AVgame_error@@");
    strcpy((char *)Cxx.Name2 + 2 * sizeof(PVOID), ".?AVexception@std@@");
    Report(EXCEPTION_CXX, (PVOID)0x30, 4, Thrown,
           "Unhandled exception e06d7363 in C:\\game.exe\n  C++ type .?AVgame_error@@\n  C++ type .?AVexception@std@@\n"
           "  C++ text no such level\n  at 0x30, where nothing is mapped\n");
    Thrown[2] = 0;
    Report(EXCEPTION_CXX, (PVOID)0x30, 4, Thrown, "Unhandled exception e06d7363 in C:\\game.exe\n  at 0x30, where nothing is mapped\n");

    memset(Image.Section.Name, 0, sizeof(Image.Section.Name));
    memcpy(Image.Section.Name, SYMZ_SECTION_NAME, sizeof(SYMZ_SECTION_NAME));
    Image.Section.VirtualAddress = Code;
    Image.Section.Misc.VirtualSize = 0x100;
    snprintf(Expected, sizeof(Expected), "Unhandled exception c000001d in C:\\game.exe\n  at game.dll + 0x%x\n", Code + 8);
    Report(STATUS_ILLEGAL_INSTRUCTION, Image.Code + 8, 0, NULL, Expected);
    NoBlock = HasSymbols = TRUE;
    Report(STATUS_ILLEGAL_INSTRUCTION, Image.Code + 8, 0, NULL, Expected);
    NoBlock = FALSE;
    Image.Section.Misc.VirtualSize = sizeof(Image);
    Report(STATUS_ILLEGAL_INSTRUCTION, Image.Code + 8, 0, NULL, Expected);
    Image.Section.Misc.VirtualSize = 0x100;
    snprintf(Expected, sizeof(Expected), "Unhandled exception c000001d in C:\\game.exe\n  at game.dll + 0x%x (Render + 0x4)\n", Code + 8);
    Report(STATUS_ILLEGAL_INSTRUCTION, Image.Code + 8, 0, NULL, Expected);
    HasLines = TRUE;
    snprintf(Expected, sizeof(Expected), "Unhandled exception c000001d in C:\\game.exe\n  at game.dll + 0x%x (Render + 0x4, render.c:119)\n", Code + 8);
    Report(STATUS_ILLEGAL_INSTRUCTION, Image.Code + 8, 0, NULL, Expected);

    Endless = 1;
    Text[0] = 0;
    {
        EXCEPTION_RECORD Record = {STATUS_ILLEGAL_INSTRUCTION};
        static CONTEXT Context;
        EXCEPTION_POINTERS Pointers = {&Record, &Context};

        BasepLogUnhandledException(&Pointers);
    }
    HOST_CHECK(Endless == 1 + MAX_FRAMES);
    return HOST_CHECK_DONE();
}
