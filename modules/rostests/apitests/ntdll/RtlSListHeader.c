/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the header of an interlocked list and a pop that loses its entry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifdef _M_ARM64

NTSYSAPI
PSLIST_ENTRY
NTAPI
RtlInterlockedPushListSList(
    _Inout_ PSLIST_HEADER ListHead,
    _Inout_ PSLIST_ENTRY List,
    _Inout_ PSLIST_ENTRY ListEnd,
    _In_ ULONG Count);

static DECLSPEC_ALIGN(16) SLIST_HEADER Head;
static DECLSPEC_ALIGN(16) UCHAR Memory[128];
static PVOID FaultLabel;
static PUCHAR Page;
static ULONG Exceptions;
static ULONG64 NewDepth;
static PVOID NewFirst;
static BOOLEAN Readable;
static DWORD LastCode;
static DWORD LastParameters;

#define ENTRY(Offset) ((PSLIST_ENTRY)(Memory + (Offset)))
#define ok_head(Depth, First) \
    ok(Head.Alignment == (Depth) && Head.Region == (ULONG64)(ULONG_PTR)(First), \
       "Head is %I64x %I64x, expected %I64x %p\n", Head.Alignment, Head.Region, (ULONG64)(Depth), (PVOID)(First))

static
void
SetHead(
    _In_ ULONG64 Depth,
    _In_opt_ PVOID First)
{
    Head.Alignment = Depth;
    Head.Region = (ULONG_PTR)First;
}

static
LONG
CALLBACK
Handler(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    DWORD Old;

    if (Pointers->ExceptionRecord->ExceptionAddress != FaultLabel ||
        Pointers->ExceptionRecord->ExceptionCode == STATUS_DATATYPE_MISALIGNMENT)
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    if (++Exceptions > 1)
        return EXCEPTION_CONTINUE_SEARCH;

    ok_hex(Pointers->ExceptionRecord->ExceptionCode, STATUS_ACCESS_VIOLATION);
    ok_ptr((PVOID)Pointers->ExceptionRecord->ExceptionInformation[1], Page);
    SetHead(NewDepth, NewFirst);
    VirtualProtect(Page, PAGE_SIZE, Readable ? PAGE_READWRITE : PAGE_NOACCESS, &Old);
    return EXCEPTION_CONTINUE_EXECUTION;
}

static
LONG
Filter(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    LastCode = Pointers->ExceptionRecord->ExceptionCode;
    LastParameters = Pointers->ExceptionRecord->NumberParameters;
    return EXCEPTION_EXECUTE_HANDLER;
}

static
void
TestPop(
    _In_ DWORD Protection,
    _In_ ULONG64 Depth,
    _In_opt_ PVOID First,
    _In_ BOOLEAN MakeReadable,
    _In_opt_ PVOID Expected,
    _In_ DWORD ExpectedCode)
{
    PSLIST_ENTRY Entry = NULL;
    DWORD Old;

    Exceptions = 0;
    LastCode = 0;
    NewDepth = Depth;
    NewFirst = First;
    Readable = MakeReadable;
    VirtualProtect(Page, PAGE_SIZE, PAGE_READWRITE, &Old);
    ((PSLIST_ENTRY)Page)->Next = NULL;
    SetHead(1, Page);
    VirtualProtect(Page, PAGE_SIZE, Protection, &Old);

    __try
    {
        Entry = RtlInterlockedPopEntrySList(&Head);
    }
    __except (Filter(GetExceptionInformation()))
    {
    }

    ok_hex(LastCode, ExpectedCode);
    ok_int(Exceptions, ExpectedCode ? 2 : 1);
    ok_ptr(Entry, Expected);
}

static
void
TestLostEntry(void)
{
    PVOID Registration;

    FaultLabel = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "ExpInterlockedPopEntrySListFault");
    ok(FaultLabel != NULL, "The label is not exported\n");
    Page = VirtualAlloc(NULL, PAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Page != NULL, "No page\n");
    Registration = AddVectoredExceptionHandler(TRUE, Handler);
    ENTRY(0)->Next = NULL;

    TestPop(PAGE_NOACCESS, 1, ENTRY(0), FALSE, ENTRY(0), 0);
    ok_head(0, NULL);
    TestPop(PAGE_NOACCESS, 0, NULL, FALSE, NULL, 0);
    ok_head(0, NULL);
    TestPop(PAGE_NOACCESS, 0x20001, Page, FALSE, NULL, STATUS_ACCESS_VIOLATION);
    ok_head(0x20001, Page);
    TestPop(PAGE_NOACCESS, 1, Page, TRUE, Page, 0);
    ok_head(0, NULL);
    TestPop(PAGE_READWRITE | PAGE_GUARD, 1, ENTRY(0), FALSE, ENTRY(0), 0);
    ok_head(0, NULL);

    RemoveVectoredExceptionHandler(Registration);
    VirtualFree(Page, 0, MEM_RELEASE);
}

static
void
TestHeader(void)
{
    SetHead(~0ULL, ENTRY(0));
    RtlInitializeSListHead(&Head);
    ok_head(0, NULL);

    ok_ptr(RtlInterlockedPushEntrySList(&Head, ENTRY(0)), NULL);
    ok_head(1, ENTRY(0));
    ok_ptr(RtlInterlockedPushEntrySList(&Head, ENTRY(24)), ENTRY(0));
    ok_head(2, ENTRY(24));
    ok_ptr(RtlFirstEntrySList(&Head), ENTRY(24));
    ok_ptr(RtlInterlockedPopEntrySList(&Head), ENTRY(24));
    ok_head(1, ENTRY(0));
    ok_ptr(RtlInterlockedPushListSList(&Head, ENTRY(32), ENTRY(48), 0x80000001), ENTRY(0));
    ok_head(0x80000002, ENTRY(32));
    ok_ptr(ENTRY(48)->Next, ENTRY(0));
    ok_ptr(RtlInterlockedFlushSList(&Head), ENTRY(32));
    ok_head(0, NULL);

    SetHead(0xFFFF, NULL);
    ok_ptr(RtlInterlockedPopEntrySList(&Head), NULL);
    ok_head(0xFFFF, NULL);
    RtlInterlockedPushEntrySList(&Head, ENTRY(0));
    ok_head(0x10000, ENTRY(0));
    ok_int(RtlQueryDepthSList(&Head), 0);
    ok_ptr(RtlInterlockedPopEntrySList(&Head), ENTRY(0));
    ok_head(0xFFFF, NULL);
    ok_ptr(RtlInterlockedFlushSList(&Head), NULL);
    ok_head(0, NULL);
}

static
void
TestAlignment(void)
{
    PSLIST_HEADER Misaligned = (PSLIST_HEADER)(Memory + 8);

    LastCode = 0;
    __try
    {
        RtlInitializeSListHead(Misaligned);
    }
    __except (Filter(GetExceptionInformation()))
    {
    }
    ok_hex(LastCode, STATUS_DATATYPE_MISALIGNMENT);
    ok_int(LastParameters, 0);

    LastCode = 0;
    __try
    {
        RtlInterlockedPopEntrySList(Misaligned);
    }
    __except (Filter(GetExceptionInformation()))
    {
    }
    ok_hex(LastCode, STATUS_DATATYPE_MISALIGNMENT);
    ok_int(LastParameters, 0);

    LastCode = 0;
    __try
    {
        RtlInterlockedFlushSList(Misaligned);
    }
    __except (Filter(GetExceptionInformation()))
    {
    }
    ok_hex(LastCode, STATUS_DATATYPE_MISALIGNMENT);
    ok_int(LastParameters, 0);
}

START_TEST(RtlSListHeader)
{
    TestHeader();
    TestAlignment();
    TestLostEntry();
}

#else

START_TEST(RtlSListHeader)
{
    skip("The layout of the header is checked on ARM64\n");
}

#endif
