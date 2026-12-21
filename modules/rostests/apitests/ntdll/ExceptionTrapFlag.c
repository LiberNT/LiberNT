/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exceptions raised by an instruction that runs with the trap flag set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#if defined(_M_AMD64) || defined(_M_IX86)
#define TRAP_FLAG 0x100
#define FAULT_OFFSET 11
#define FAULT_LENGTH 2

static const BYTE FaultCode[] =
{
    0x31, 0xc0,                               /* xor eax, eax */
    0x9c,                                     /* pushf */
    0x81, 0x0c, 0x24, 0x00, 0x01, 0x00, 0x00, /* or dword ptr [esp], 0x100 */
    0x9d,                                     /* popf */
    0x88, 0x00,                               /* mov [eax], al */
    0x90,                                     /* nop */
    0x90,                                     /* nop */
    0xc3                                      /* ret */
};

typedef struct
{
    DWORD Code;
    ULONG_PTR Address;
    DWORD EFlags;
} SEEN_EXCEPTION;

static SEEN_EXCEPTION Seen[8];
static ULONG SeenCount;
static DWORD TestThread;
static BOOL KeepStepping;
static BOOL IsWow64;

static LONG CALLBACK
TrapFlagHandler(PEXCEPTION_POINTERS Info)
{
    PCONTEXT Context = Info->ContextRecord;
    DWORD Code = Info->ExceptionRecord->ExceptionCode;

    if (GetCurrentThreadId() != TestThread ||
        (Code != EXCEPTION_SINGLE_STEP && Code != EXCEPTION_ACCESS_VIOLATION))
        return EXCEPTION_CONTINUE_SEARCH;

    if (SeenCount < _countof(Seen))
    {
        Seen[SeenCount].Code = Code;
        Seen[SeenCount].Address = (ULONG_PTR)Info->ExceptionRecord->ExceptionAddress;
        Seen[SeenCount].EFlags = Context->EFlags;
    }
    ++SeenCount;

    if (Code == EXCEPTION_ACCESS_VIOLATION)
    {
#ifdef _M_AMD64
        Context->Rip += FAULT_LENGTH;
#else
        Context->Eip += FAULT_LENGTH;
#endif
        if (KeepStepping)
            Context->EFlags |= TRAP_FLAG;
        else
            Context->EFlags &= ~TRAP_FLAG;
    }
    return EXCEPTION_CONTINUE_EXECUTION;
}

static void
RunFault(PBYTE Code, BOOL Step)
{
    ULONG Expected = Step ? 2 : 1, i;

    SeenCount = 0;
    KeepStepping = Step;
    ((void (*)(void))(ULONG_PTR)Code)();

    ok(SeenCount == Expected, "Step %d: got %lu exceptions, expected %lu\n", Step, SeenCount, Expected);
    for (i = 0; i < min(SeenCount, _countof(Seen)); i++)
        trace("Step %d: exception %lu is 0x%08lx at code%+ld, EFlags 0x%lx\n", Step, i,
              Seen[i].Code, (long)(Seen[i].Address - (ULONG_PTR)Code), Seen[i].EFlags);

    for (i = 0; i < min(SeenCount, _countof(Seen)); i++)
    {
        if (Seen[i].Code == EXCEPTION_ACCESS_VIOLATION)
        {
            ok(Seen[i].Address == (ULONG_PTR)Code + FAULT_OFFSET, "Step %d: fault at %p\n", Step, (PVOID)Seen[i].Address);
            /* WoW64 reports the fault without the trap flag */
            ok(((Seen[i].EFlags & TRAP_FLAG) == 0) == IsWow64, "Step %d: fault EFlags 0x%lx\n", Step, Seen[i].EFlags);
        }
        else
        {
            ok(Seen[i].Address == (ULONG_PTR)Code + FAULT_OFFSET + FAULT_LENGTH + 1,
               "Step %d: single step at %p, code at %p\n", Step, (PVOID)Seen[i].Address, Code);
            ok((Seen[i].EFlags & TRAP_FLAG) == 0, "Step %d: step EFlags 0x%lx\n", Step, Seen[i].EFlags);
        }
    }
}
#endif

START_TEST(ExceptionTrapFlag)
{
#if defined(_M_AMD64) || defined(_M_IX86)
    PVOID Handler;
    PBYTE Code;

    Code = VirtualAlloc(NULL, sizeof(FaultCode), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    ok(Code != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (!Code) return;
    CopyMemory(Code, FaultCode, sizeof(FaultCode));
    FlushInstructionCache(GetCurrentProcess(), Code, sizeof(FaultCode));

    ok(IsWow64Process(GetCurrentProcess(), &IsWow64), "IsWow64Process failed: %lu\n", GetLastError());
    IsWow64 = !!IsWow64;
    TestThread = GetCurrentThreadId();
    Handler = AddVectoredExceptionHandler(1, TrapFlagHandler);
    ok(Handler != NULL, "AddVectoredExceptionHandler failed\n");
    if (Handler)
    {
        RunFault(Code, FALSE);
        RunFault(Code, TRUE);
        RemoveVectoredExceptionHandler(Handler);
    }
    VirtualFree(Code, 0, MEM_RELEASE);
#else
    skip("x86 and x64 only\n");
#endif
}
