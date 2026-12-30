/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The report of a fault that ends a process names the file, the offset and the address used
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/faultreport.c"
#include <hostrt.h>
#include <stdio.h>
#include <string.h>

#define BASE ((PUCHAR)0x7FFE48200000)

static char Text[512];
static ULONG State, Names;
static NTSTATUS QueryStatus, NameStatus;
static LONG Buffers;

ULONG NTAPI vDbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, va_list ap)
{
    size_t Used = strlen(Text);
    const char *Message = strstr(Format, "Fault ");
    char Line[256];
    PCUNICODE_STRING Name;
    va_list Copy;
    ULONG i;

    HOST_CHECK(Message != NULL);
    va_copy(Copy, ap);
    if (Message != Format)
    {
        va_arg(Copy, const char *);
        va_arg(Copy, int);
    }
    if (strstr(Message, "%wZ"))
    {
        Name = va_arg(Copy, PCUNICODE_STRING);
        for (i = 0; i < Name->Length / sizeof(WCHAR); i++)
            Line[i] = (char)Name->Buffer[i];
        snprintf(Line + i, sizeof(Line) - i, "+%llx", (unsigned long long)va_arg(Copy, ULONG_PTR));
    }
    else
    {
        vsnprintf(Line, sizeof(Line), Message, Copy);
        Line[strcspn(Line, "\n")] = 0;
    }
    va_end(Copy);
    snprintf(Text + Used, sizeof(Text) - Used, "%s|", Line);
    return 0;
}

NTSTATUS NTAPI ZwQueryVirtualMemory(HANDLE Process, PVOID Address, MEMORY_INFORMATION_CLASS Class, PVOID Buffer,
                                    SIZE_T Length, PSIZE_T ResultLength)
{
    PMEMORY_BASIC_INFORMATION Memory = Buffer;

    HOST_CHECK(Process == NtCurrentProcess() && Class == MemoryBasicInformation && Length == sizeof(*Memory));
    memset(Memory, 0, sizeof(*Memory));
    Memory->BaseAddress = (PVOID)((ULONG_PTR)Address & ~0xFFFULL);
    Memory->AllocationBase = State == MEM_FREE ? NULL : BASE;
    Memory->State = State;
    return QueryStatus;
}

NTSTATUS NTAPI MmGetFileNameForAddress(PVOID Address, PUNICODE_STRING ModuleName)
{
    static const WCHAR Path[] = L"\\Windows\\a.dll";

    Names++;
    if (!NT_SUCCESS(NameStatus))
        return NameStatus;
    ModuleName->Buffer = ExAllocatePoolWithTag(PagedPool, sizeof(Path), 'nFmM');
    memcpy(ModuleName->Buffer, Path, sizeof(Path));
    ModuleName->Length = sizeof(Path) - sizeof(WCHAR);
    ModuleName->MaximumLength = sizeof(Path);
    Buffers++;
    return STATUS_SUCCESS;
}

static VOID Report(NTSTATUS Code, ULONG Parameters, ULONG_PTR Kind, ULONG_PTR Used, const char *Expected)
{
    EXCEPTION_RECORD Record;

    memset(&Record, 0, sizeof(Record));
    Record.ExceptionCode = Code;
    Record.ExceptionAddress = BASE + 0x79566;
    Record.NumberParameters = Parameters;
    Record.ExceptionInformation[0] = Kind;
    Record.ExceptionInformation[1] = Used;
    Text[0] = 0;
    KiReportProcessFault(&Record);
    HOST_CHECK_MSG(!strcmp(Text, Expected), "got \"%s\", expected \"%s\"", Text, Expected);
}

int main(void)
{
    State = MEM_COMMIT;
    Report(STATUS_ACCESS_VIOLATION, 2, 0, 0x10, "Fault reading 0x10|\\Windows\\a.dll+79566|");
    Report(STATUS_ACCESS_VIOLATION, 2, 1, 0x20, "Fault writing 0x20|\\Windows\\a.dll+79566|");
    Report(STATUS_ACCESS_VIOLATION, 2, 8, 0x30, "Fault executing 0x30|\\Windows\\a.dll+79566|");
    Report(STATUS_IN_PAGE_ERROR, 3, 0, 0x40, "Fault reading 0x40|\\Windows\\a.dll+79566|");
    Report(STATUS_ACCESS_VIOLATION, 0, 1, 0x50, "\\Windows\\a.dll+79566|");
    Report(STATUS_ILLEGAL_INSTRUCTION, 2, 1, 0x60, "\\Windows\\a.dll+79566|");
    HOST_CHECK(Buffers == 6 && Names == 6);

    NameStatus = STATUS_INVALID_ADDRESS;
    Report(STATUS_ILLEGAL_INSTRUCTION, 0, 0, 0, "Fault at 0x7ffe48279566, in memory without a file|");
    HOST_CHECK(Names == 7);

    State = MEM_FREE;
    Report(STATUS_ACCESS_VIOLATION, 2, 8, 0x70, "Fault executing 0x70|Fault at 0x7ffe48279566, where nothing is mapped|");
    State = MEM_COMMIT;
    QueryStatus = STATUS_ACCESS_DENIED;
    Report(STATUS_ILLEGAL_INSTRUCTION, 0, 0, 0, "Fault at 0x7ffe48279566, where nothing is mapped|");
    HOST_CHECK(Names == 7);
    return HOST_CHECK_DONE();
}
