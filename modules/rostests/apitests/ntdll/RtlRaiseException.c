/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for raised exceptions, stack back traces and the unhandled filter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TEST_CODE 0xE0001234
#define RECURSION 300
#define GUARD_PAGE_WALKS 1000

static USHORT (NTAPI *pRtlCaptureStackBackTrace)(ULONG, ULONG, PVOID *, PULONG);
static ULONG (NTAPI *pRtlWalkFrameChain)(PVOID *, ULONG, ULONG);
#ifdef _WIN64
#define RAISE_FLAGS EXCEPTION_SOFTWARE_ORIGINATE
#define SKIP_LIMIT 0xFE
#else
#define RAISE_FLAGS 0
#define SKIP_LIMIT 0xFF
#endif
#ifdef _M_ARM64
#define RAISE_STATUS_FLAGS (EXCEPTION_SOFTWARE_ORIGINATE | EXCEPTION_NONCONTINUABLE)
#else
#define RAISE_STATUS_FLAGS EXCEPTION_NONCONTINUABLE
#endif

static LONG (NTAPI *pRtlUnhandledExceptionFilter)(PEXCEPTION_POINTERS);
static EXCEPTION_RECORD LastRecord;
#ifdef _M_ARM64
static CONTEXT LastContext;
#endif
static volatile LONG Depth;

static LONG CALLBACK Catch(PEXCEPTION_POINTERS Pointers)
{
    if (Pointers->ExceptionRecord->ExceptionCode != TEST_CODE)
        return EXCEPTION_CONTINUE_SEARCH;
    LastRecord = *Pointers->ExceptionRecord;
#ifdef _M_ARM64
    LastContext = *Pointers->ContextRecord;
#endif
    if (LastRecord.ExceptionFlags & EXCEPTION_NONCONTINUABLE)
        ExitThread(0);
    return EXCEPTION_CONTINUE_EXECUTION;
}

static DWORD WINAPI RaiseStatusThread(PVOID Parameter)
{
    RtlRaiseStatus(TEST_CODE);
    return 0;
}

static BOOL IsInNtdll(PVOID Address)
{
    PVOID Base;

    return RtlPcToFileHeader(Address, &Base) == (PVOID)GetModuleHandleW(L"ntdll.dll");
}

static void TestRaise(void)
{
    EXCEPTION_RECORD Record;
    HANDLE Thread;
    PVOID Handler;

    Handler = AddVectoredExceptionHandler(1, Catch);
    RtlZeroMemory(&Record, sizeof(Record));
    Record.ExceptionCode = TEST_CODE;
    Record.ExceptionAddress = (PVOID)0x1234;
    Record.NumberParameters = 1;
    Record.ExceptionInformation[0] = 7;
    RtlRaiseException(&Record);
    ok_hex(LastRecord.ExceptionCode, TEST_CODE);
    ok_hex(LastRecord.ExceptionFlags, RAISE_FLAGS);
    ok_long(LastRecord.NumberParameters, 1);
    ok(!IsInNtdll(LastRecord.ExceptionAddress), "Raised at %p\n", LastRecord.ExceptionAddress);
    ok_ptr(Record.ExceptionAddress, LastRecord.ExceptionAddress);
#ifdef _M_ARM64
    ok_ptr((PVOID)LastContext.Pc, LastRecord.ExceptionAddress);
    ok_hex(LastContext.ContextFlags, CONTEXT_FULL | CONTEXT_UNWOUND_TO_CALL);

    /* A debugged process raises through the kernel, which captures a context of its own */
    NtCurrentPeb()->BeingDebugged = TRUE;
    RtlRaiseException(&Record);
    NtCurrentPeb()->BeingDebugged = FALSE;
    ok_ptr((PVOID)LastContext.Pc, LastRecord.ExceptionAddress);
    ok_hex(LastContext.ContextFlags, CONTEXT_FULL | CONTEXT_DEBUG_REGISTERS);
#endif

    Thread = CreateThread(NULL, 0, RaiseStatusThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok_hex(LastRecord.ExceptionFlags, RAISE_STATUS_FLAGS);
    ok_long(LastRecord.NumberParameters, 0);
#ifdef _M_ARM64
    ok(IsInNtdll(LastRecord.ExceptionAddress), "Raised at %p\n", LastRecord.ExceptionAddress);
    ok_ptr((PVOID)LastContext.Pc, LastRecord.ExceptionAddress);
    ok_hex(LastContext.ContextFlags, CONTEXT_FULL);
#endif
    RemoveVectoredExceptionHandler(Handler);
}

static DECLSPEC_NOINLINE void TestBackTrace(void)
{
    static PVOID Frames[1024], Skipped[1024];
    ULONG Total, Count, Hash, Sum = 0, i;

    Total = pRtlCaptureStackBackTrace(0, _countof(Frames), Frames, &Hash);
    ok(Total > RECURSION && Total < _countof(Frames), "%lu frames\n", Total);
    ok(Total != 0 && Frames[Total - 1] != NULL, "The last frame is empty\n");
    for (i = 0; i < Total; i++)
        Sum += PtrToUlong(Frames[i]);
    ok_hex(Hash, Sum);

    Count = pRtlCaptureStackBackTrace(10, 200, Skipped, NULL);
    ok_long(Count, 200);
    ok(RtlEqualMemory(Skipped, &Frames[10], 200 * sizeof(PVOID)), "Other frames after a skip\n");
    ok_long(pRtlCaptureStackBackTrace(SKIP_LIMIT - 1, 3, Skipped, NULL), 3);
    Hash = 0x1234;
    ok_long(pRtlCaptureStackBackTrace(SKIP_LIMIT, 3, Skipped, &Hash), 0);
    ok_long(pRtlCaptureStackBackTrace(MAXULONG, 3, Skipped, &Hash), 0);
    ok_long(pRtlCaptureStackBackTrace(0, 0, Skipped, &Hash), 0);
    ok_hex(Hash, 0x1234);

    Count = pRtlWalkFrameChain(Frames, _countof(Frames), 0);
    ok_long(Count, Total);
    RtlFillMemory(Skipped, sizeof(Skipped), 0xCC);
    ok_long(pRtlWalkFrameChain(Skipped, 10, 4 << 8), 10);
    ok(RtlEqualMemory(&Skipped[1], &Frames[5], 5 * sizeof(PVOID)), "Other frames after a skip\n");
    ok_ptr(Skipped[6], (PVOID)(ULONG_PTR)0xCCCCCCCCCCCCCCCCULL);
    ok_long(pRtlWalkFrameChain(Skipped, _countof(Skipped), 4 << 8), Count);
    ok_long(pRtlWalkFrameChain(Skipped, _countof(Skipped), 2), 0);
    ok_long(pRtlWalkFrameChain(Skipped, _countof(Skipped), 0xFF00), sizeof(PVOID) == sizeof(ULONG) ? Count : 0);
    ok_long(pRtlWalkFrameChain(Skipped, _countof(Skipped), 0x10000), 0);
    ok_long(pRtlWalkFrameChain(Skipped, 0, 0), 0);
}

static DECLSPEC_NOINLINE void Recurse(ULONG Levels)
{
    if (Levels == 0)
        TestBackTrace();
    else
        Recurse(Levels - 1);
    InterlockedIncrement(&Depth);
}

/* Every frame takes a small part of a page, so one of the walks is the first to use the next guard page */
static DECLSPEC_NOINLINE ULONG CountMissedWalks(ULONG Levels)
{
    PVOID Frames[4];
    ULONG Missed = pRtlCaptureStackBackTrace(0, _countof(Frames), Frames, NULL) != _countof(Frames);

    if (Levels != 0)
        Missed += CountMissedWalks(Levels - 1);
    InterlockedIncrement(&Depth);
    return Missed;
}

static DWORD WINAPI GuardPageThread(PVOID Parameter)
{
    return CountMissedWalks(PtrToUlong(Parameter));
}

static void TestGuardPage(void)
{
    HANDLE Thread = CreateThread(NULL, 0, GuardPageThread, UlongToPtr(GUARD_PAGE_WALKS), 0, NULL);
    DWORD Missed = MAXDWORD;

    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    WaitForSingleObject(Thread, INFINITE);
    GetExitCodeThread(Thread, &Missed);
    ok_long(Missed, 0);
    CloseHandle(Thread);
}

static void FilterChild(PCSTR Code)
{
    EXCEPTION_RECORD Record = { 0 };
    CONTEXT Context = { 0 };
    EXCEPTION_POINTERS Pointers = { &Record, &Context };

    Record.ExceptionCode = strtoul(Code, NULL, 16);
    Record.ExceptionAddress = (PVOID)FilterChild;
    ExitProcess(0x1000 + pRtlUnhandledExceptionFilter(&Pointers));
}

static void TestFilter(PCSTR Program, NTSTATUS Code, DWORD Expected)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    CHAR CommandLine[MAX_PATH + 40];
    DWORD ExitCode = 0;

    sprintf(CommandLine, "\"%s\" RtlRaiseException %lx", Program, Code);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "CreateProcess failed: %lu\n", GetLastError());
        return;
    }
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &ExitCode);
    ok(ExitCode == Expected, "%lx: exit code %lx\n", Code, ExitCode);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(RtlRaiseException)
{
    HMODULE Module = GetModuleHandleW(L"ntdll.dll");
    CHAR Program[MAX_PATH];
    char **Arguments;
    int Count;

    pRtlCaptureStackBackTrace = (PVOID)GetProcAddress(Module, "RtlCaptureStackBackTrace");
    pRtlWalkFrameChain = (PVOID)GetProcAddress(Module, "RtlWalkFrameChain");
    pRtlUnhandledExceptionFilter = (PVOID)GetProcAddress(Module, "RtlUnhandledExceptionFilter");

    Count = winetest_get_mainargs(&Arguments);
    if (Count >= 3)
        FilterChild(Arguments[2]);

    TestRaise();
    Recurse(RECURSION);
    TestGuardPage();
    GetModuleFileNameA(NULL, Program, _countof(Program));
    TestFilter(Program, STATUS_STACK_BUFFER_OVERRUN, 0x1000);
    TestFilter(Program, STATUS_POSSIBLE_DEADLOCK, 0xFFF);
    TestFilter(Program, STATUS_ACCESS_VIOLATION, 0x1000);
}
