/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identifier table behind the process and thread lookups
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <libernt/dump.h>
#include <wdbgexts.h>

#ifdef _M_AMD64

#define SEARCH_SIZE 0x100
#define RELATIVE_TARGET(Code, Length) ((Code) + (Length) + *(LONG UNALIGNED *)((Code) + (Length) - sizeof(LONG)))

NTSYSAPI PVOID NTAPI RtlPcToFileHeader(_In_ PVOID PcValue, _Out_ PVOID *BaseOfImage);

typedef ULONG (NTAPI *PCAPTURE_THREAD_STATE)(PCONTEXT, PKTHREAD, ULONG, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, PVOID);

static
ULONG64
DebuggerCidTable(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"KeCapturePersistentThreadState");
    PCAPTURE_THREAD_STATE Capture = (PCAPTURE_THREAD_STATE)MmGetSystemRoutineAddress(&Name);
    PDUMP_HEADER64 Header = ExAllocatePoolWithTag(NonPagedPool, DUMP_TRIAGE_SIZE, 'TdiC');
    ULONG64 Table = 0;
    CONTEXT Context;

    ok(Capture != NULL && Header != NULL, "No thread state capture\n");
    if (Capture != NULL && Header != NULL)
    {
        RtlZeroMemory(&Context, sizeof(Context));
        RtlCaptureContext(&Context);
        if (Capture(&Context, KeGetCurrentThread(), 0, 0, 0, 0, 0, Header) == DUMP_TRIAGE_SIZE)
        {
            PDUMP_TRIAGE64 Triage = (PDUMP_TRIAGE64)(Header + 1);

            Table = ((PKDDEBUGGER_DATA64)((PUCHAR)Header + Triage->DebuggerDataOffset))->PspCidTable;
        }
    }
    if (Header != NULL)
        ExFreePoolWithTag(Header, 'TdiC');
    return Table;
}

/* A direct reference holds the distance from its own end to the table */
static
BOOLEAN
RefersTo(PUCHAR Code, ULONG64 Address)
{
    ULONG I;

    for (I = 0; I < SEARCH_SIZE; ++I)
    {
        if ((ULONG64)(ULONG_PTR)RELATIVE_TARGET(&Code[I], sizeof(LONG)) == Address)
            return TRUE;
    }

    return FALSE;
}

static
VOID
CheckLookup(PCWSTR RoutineName, ULONG64 Table)
{
    UNICODE_STRING Name;
    PVOID Kernel, Image = NULL;
    PUCHAR Code;
    ULONG I;

    RtlInitUnicodeString(&Name, RoutineName);
    Code = MmGetSystemRoutineAddress(&Name);
    ok(Code != NULL, "No %ls\n", RoutineName);
    if (Code == NULL || RefersTo(Code, Table))
        return;

    RtlPcToFileHeader(Code, &Kernel);
    for (I = 0; I < SEARCH_SIZE; ++I)
    {
        if (Code[I] != 0xE8)
            continue;
        RtlPcToFileHeader(RELATIVE_TARGET(&Code[I], 5), &Image);
        if (Image == Kernel && RefersTo(RELATIVE_TARGET(&Code[I], 5), Table))
            break;
    }
    ok(I < SEARCH_SIZE, "%ls reaches the table through another pointer\n", RoutineName);
}

#endif

START_TEST(PsCidTable)
{
#ifdef _M_AMD64
    ULONG64 Table = DebuggerCidTable();

    ok(Table >= (ULONG64)(ULONG_PTR)MmSystemRangeStart, "Identifier table at %I64x\n", Table);
    CheckLookup(L"PsLookupProcessByProcessId", Table);
    CheckLookup(L"PsLookupThreadByThreadId", Table);
#else
    skip(FALSE, "amd64 only\n");
#endif
}
