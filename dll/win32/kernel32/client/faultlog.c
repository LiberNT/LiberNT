/*
 * PROJECT:     LiberNT System Libraries
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Debug log entry of an exception that a program does not handle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <dpfilter.h>
#include <strsafe.h>
#include <symz.h>

#define EXCEPTION_MISSING_FUNCTION 0x80000100
#define EXCEPTION_CXX 0xE06D7363
#define CXX_MAGIC_FIRST 0x19930520
#define CXX_MAGIC_LAST 0x19930522
#define CXX_MAX_TYPES 8
#define MAX_FRAMES 64

/* DbgPrint alone is filtered away */
#define LOG(...) DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, __VA_ARGS__)

static
VOID
BasepFindSymbol(
    _In_ ULONG_PTR ImageBase,
    _In_ ULONG_PTR Address,
    _Out_writes_bytes_(Size) PSTR Text,
    _In_ SIZE_T Size)
{
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader((PVOID)ImageBase);
    PIMAGE_SECTION_HEADER Section;
    ULONG Rva = (ULONG)(Address - ImageBase);
    ULONG SymbolRva, Line, Index;
    const CHAR *Name, *File;
    const UCHAR *Table;
    CHAR Function[256];
    PUCHAR Block;

    if (Headers == NULL)
        return;

    Section = IMAGE_FIRST_SECTION(Headers);
    for (Index = 0; Index < Headers->FileHeader.NumberOfSections; Index++, Section++)
    {
        if (RtlEqualMemory(Section->Name, SYMZ_SECTION_NAME, sizeof(SYMZ_SECTION_NAME)))
            break;
    }
    if (Index == Headers->FileHeader.NumberOfSections ||
        Section->VirtualAddress >= Headers->OptionalHeader.SizeOfImage ||
        Section->Misc.VirtualSize > Headers->OptionalHeader.SizeOfImage - Section->VirtualAddress)
    {
        return;
    }

    /* The process heap may be what is broken */
    Block = VirtualAlloc(NULL, SYMZ_MAX_BLOCK_SIZE + SYMZ_DECODER_WORK_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (Block == NULL)
        return;

    Table = (const UCHAR *)ImageBase + Section->VirtualAddress;
    if (SymzLookup(Table, Section->Misc.VirtualSize, Rva, Block, SYMZ_MAX_BLOCK_SIZE,
                   Block + SYMZ_MAX_BLOCK_SIZE, SYMZ_DECODER_WORK_SIZE, &Name, &SymbolRva))
    {
        /* The line lookup decodes over the block that holds the name */
        StringCbCopyA(Function, sizeof(Function), Name);
        if (SymzLookupLine(Table, Section->Misc.VirtualSize, Rva, Block, SYMZ_MAX_BLOCK_SIZE,
                           Block + SYMZ_MAX_BLOCK_SIZE, SYMZ_DECODER_WORK_SIZE, &File, &Line))
        {
            StringCbPrintfA(Text, Size, " (%s + 0x%lx, %s:%lu)", Function, Rva - SymbolRva, File, Line);
        }
        else
        {
            StringCbPrintfA(Text, Size, " (%s + 0x%lx)", Function, Rva - SymbolRva);
        }
    }
    VirtualFree(Block, 0, MEM_RELEASE);
}

/* Asks the memory manager instead of the loader, whose lock another thread may hold */
static
VOID
BasepLogAddress(
    _In_ PCSTR Prefix,
    _In_ ULONG_PTR Address)
{
    struct
    {
        UNICODE_STRING String;
        WCHAR Buffer[MAX_PATH];
    } Path;
    MEMORY_BASIC_INFORMATION Memory;
    CHAR Symbol[512] = "";
    UNICODE_STRING Name;
    NTSTATUS Status;

    Status = NtQueryVirtualMemory(NtCurrentProcess(), (PVOID)Address, MemoryBasicInformation, &Memory, sizeof(Memory), NULL);
    if (!NT_SUCCESS(Status) || Memory.State != MEM_COMMIT)
    {
        LOG("  %s 0x%Ix, where nothing is mapped\n", Prefix, Address);
        return;
    }

    Status = NtQueryVirtualMemory(NtCurrentProcess(), (PVOID)Address, MemorySectionName, &Path, sizeof(Path), NULL);
    if (!NT_SUCCESS(Status))
    {
        LOG("  %s 0x%Ix, in memory without a file\n", Prefix, Address);
        return;
    }

    Name = Path.String;
    while (Name.Length != 0 && Name.Buffer[Name.Length / sizeof(WCHAR) - 1] != L'\\')
        Name.Length -= sizeof(WCHAR);
    Name.Buffer += Name.Length / sizeof(WCHAR);
    Name.Length = Path.String.Length - Name.Length;
    Name.MaximumLength = Name.Length;

    if (Memory.Type == MEM_IMAGE)
    {
        _SEH2_TRY
        {
            BasepFindSymbol((ULONG_PTR)Memory.AllocationBase, Address, Symbol, sizeof(Symbol));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Symbol[0] = ANSI_NULL;
        }
        _SEH2_END;
    }

    LOG("  %s %wZ + 0x%Ix%s\n", Prefix, &Name, Address - (ULONG_PTR)Memory.AllocationBase, Symbol);
}

/* The types a C++ exception can be caught as, and the text of a std::exception */
static
VOID
BasepLogCxxException(
    _In_ PEXCEPTION_RECORD Record)
{
    const ULONG *Throw, *Types, *Type;
    const ULONG_PTR *Object;
    ULONG_PTR ImageBase = 0;
    BOOLEAN IsStdException = FALSE;
    ULONG Index;
    PCSTR Name;

    if (Record->NumberParameters < 3 ||
        Record->ExceptionInformation[0] < CXX_MAGIC_FIRST ||
        Record->ExceptionInformation[0] > CXX_MAGIC_LAST ||
        Record->ExceptionInformation[2] == 0)
    {
        return;
    }

    /* With 64-bit pointers the tables hold offsets into the image that threw */
    if (sizeof(PVOID) == sizeof(ULONG64))
    {
        if (Record->NumberParameters < 4)
            return;
        ImageBase = Record->ExceptionInformation[3];
    }

    Object = (const ULONG_PTR *)Record->ExceptionInformation[1];
    Throw = (const ULONG *)Record->ExceptionInformation[2];
    Types = (const ULONG *)(ImageBase + Throw[3]);
    for (Index = 0; Index < min(Types[0], CXX_MAX_TYPES); Index++)
    {
        Type = (const ULONG *)(ImageBase + Types[1 + Index]);
        Name = (PCSTR)(ImageBase + Type[1] + 2 * sizeof(PVOID));
        LOG("  C++ type %s\n", Name);
        if (strcmp(Name, ".?AVexception@std@@") == 0)
            IsStdException = TRUE;
    }
    if (IsStdException && Object[1] != 0)
        LOG("  C++ text %s\n", (PCSTR)Object[1]);
}

VOID
BasepLogUnhandledException(
    _In_ PEXCEPTION_POINTERS ExceptionInfo)
{
    PEXCEPTION_RECORD Record = ExceptionInfo->ExceptionRecord;
    PUNICODE_STRING Program = &NtCurrentPeb()->ProcessParameters->ImagePathName;
    CONTEXT Context;
    ULONG_PTR ReturnAddress;
    ULONG Index;

    LOG("Unhandled exception %08lx in %wZ\n", Record->ExceptionCode, Program);

    _SEH2_TRY
    {
        if ((Record->ExceptionCode == STATUS_ACCESS_VIOLATION || Record->ExceptionCode == STATUS_IN_PAGE_ERROR) &&
            Record->NumberParameters >= 2)
        {
            LOG("  %s 0x%Ix\n",
                Record->ExceptionInformation[0] == EXCEPTION_READ_FAULT ? "reading" :
                Record->ExceptionInformation[0] == EXCEPTION_WRITE_FAULT ? "writing" : "executing",
                Record->ExceptionInformation[1]);
        }
        else if (Record->ExceptionCode == EXCEPTION_MISSING_FUNCTION && Record->NumberParameters >= 2)
        {
            LOG("  missing function %s!%s\n", (PCSTR)Record->ExceptionInformation[0], (PCSTR)Record->ExceptionInformation[1]);
        }
        else if (Record->ExceptionCode == EXCEPTION_CXX)
        {
            BasepLogCxxException(Record);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        LOG("  its parameters are not readable\n");
    }
    _SEH2_END;

    BasepLogAddress("at", (ULONG_PTR)Record->ExceptionAddress);

    _SEH2_TRY
    {
        Context = *ExceptionInfo->ContextRecord;
        for (Index = 0; Index < MAX_FRAMES && BasepArchUnwindFrame(&Context, &ReturnAddress); Index++)
            BasepLogAddress("from", ReturnAddress);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        LOG("  the stack is not readable\n");
    }
    _SEH2_END;
}
