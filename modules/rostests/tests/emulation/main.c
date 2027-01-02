/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Console program exercising a process that may run under an emulation host
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <sddl.h>
#include <aclapi.h>
#include <psapi.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <ndk/rtlfuncs.h>
#include <ndk/psfuncs.h>
#include <pseh/pseh2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "emulation_test.h"

#define WORKER_COUNT      8
#define WORKER_ITERATIONS 64
#define TEST_EXCEPTION    0xE0454D55

LONG EmuTestChecks;
LONG EmuTestFailures;

static CRITICAL_SECTION Lock;
static HANDLE Gate;
static DWORD TlsIndex;
static LONG Counter;
static LONG FaultsContinued;
static PVOID FaultPage;
static __declspec(thread) LONG StaticTls = 7;

static
DECLSPEC_NOINLINE
ULONG
ProbeStack(
    _In_ ULONG Depth)
{
    volatile UCHAR Page[8192];
    ULONG Sum;

    Page[0] = (UCHAR)Depth;
    Page[4096] = (UCHAR)(Depth + 1);
    Page[8191] = (UCHAR)(Depth + 2);
    Sum = Depth ? ProbeStack(Depth - 1) : 0;
    return Sum + Page[0] + Page[4096] + Page[8191];
}

static
VOID
CheckStackLimits(VOID)
{
    MEMORY_BASIC_INFORMATION Information = { NULL };
    PNT_TIB Tib = (PNT_TIB)NtCurrentTeb();

    CHECK(VirtualQuery(&Information, &Information, sizeof(Information)) == sizeof(Information));
    CHECK((ULONG_PTR)&Information >= (ULONG_PTR)Tib->StackLimit && (ULONG_PTR)&Information < (ULONG_PTR)Tib->StackBase);
    CHECK((ULONG_PTR)Information.AllocationBase < (ULONG_PTR)Tib->StackBase);
}

static
int
__cdecl
CompareWithStackLimits(
    _In_ const void *Left,
    _In_ const void *Right)
{
    CheckStackLimits();
    return *(const int *)Left - *(const int *)Right;
}

static
DWORD
WINAPI
Worker(
    _In_ PVOID Parameter)
{
    ULONG_PTR Index = (ULONG_PTR)Parameter;
    ULONG Iteration;

    CheckStackLimits();
    CHECK(StaticTls == 7);
    CHECK(ProbeStack(16) == 459);
    StaticTls = 100 + (LONG)Index;
    CHECK(TlsSetValue(TlsIndex, Parameter));
    CHECK(WaitForSingleObject(Gate, 30000) == WAIT_OBJECT_0);

    for (Iteration = 0; Iteration < WORKER_ITERATIONS; Iteration++)
    {
        SetLastError(0x123000 + (DWORD)Index);
        EnterCriticalSection(&Lock);
        Counter++;
        LeaveCriticalSection(&Lock);
        Sleep(1);
        CHECK(GetLastError() == 0x123000 + Index);
        CHECK(StaticTls == 100 + (LONG)Index);
        CHECK(TlsGetValue(TlsIndex) == Parameter);
    }

    return 0x40 + (DWORD)Index;
}

static
VOID
TestThreads(VOID)
{
    HANDLE Threads[WORKER_COUNT];
    DWORD Index, ExitCode;
    int Values[2] = { 2, 1 };

    CheckStackLimits();
    qsort(Values, RTL_NUMBER_OF(Values), sizeof(Values[0]), CompareWithStackLimits);
    CHECK(Values[0] == 1 && Values[1] == 2);
    CheckStackLimits();

    InitializeCriticalSection(&Lock);
    Gate = CreateEventW(NULL, TRUE, FALSE, NULL);
    TlsIndex = TlsAlloc();
    CHECK(Gate != NULL && TlsIndex != TLS_OUT_OF_INDEXES);
    StaticTls = 99;

    for (Index = 0; Index < WORKER_COUNT; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, Worker, (PVOID)(ULONG_PTR)(Index + 1), CREATE_SUSPENDED, NULL);
        CHECK(Threads[Index] != NULL);
        if (Threads[Index]) CHECK(ResumeThread(Threads[Index]) == 1);
    }

    CHECK(SetEvent(Gate));
    for (Index = 0; Index < WORKER_COUNT; Index++)
    {
        if (!Threads[Index]) continue;
        CHECK(WaitForSingleObject(Threads[Index], 60000) == WAIT_OBJECT_0);
        ExitCode = 0;
        CHECK(GetExitCodeThread(Threads[Index], &ExitCode));
        CHECK(ExitCode == 0x41 + Index);
        CloseHandle(Threads[Index]);
    }

    CHECK(Counter == WORKER_COUNT * WORKER_ITERATIONS);
    CHECK(StaticTls == 99);
    CHECK(TlsFree(TlsIndex));
    CloseHandle(Gate);
    DeleteCriticalSection(&Lock);
    printf("EMUTEST: %d threads finished, counter=%ld, TLS intact\n", WORKER_COUNT, Counter);
}

#define COMMIT_THREADS 16

static HANDLE CommitGate;
static volatile LONG CommitStarted;

static
DWORD
WINAPI
CommitWorker(
    _In_ PVOID Parameter)
{
    volatile ULONG64 Sum = 0;
    ULONG Index;

    for (Index = 0; Index < 4096; Index++)
        Sum += Index ^ (ULONG_PTR)Parameter;
    InterlockedIncrement(&CommitStarted);
    WaitForSingleObject(CommitGate, 30000);
    return Sum != 0;
}

static
VOID
TestThreadCommit(VOID)
{
    BOOL (WINAPI *GetMemoryInfo)(HANDLE, PPROCESS_MEMORY_COUNTERS, DWORD);
    PROCESS_MEMORY_COUNTERS_EX Before, After;
    HANDLE Threads[COMMIT_THREADS];
    LONG64 Growth;
    DWORD Index, Spins;

    GetMemoryInfo = (PVOID)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32GetProcessMemoryInfo");
    CHECK(GetMemoryInfo != NULL);
    CommitGate = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(CommitGate != NULL);
    if (!GetMemoryInfo || !CommitGate)
        return;

    CommitStarted = 0;
    CHECK(GetMemoryInfo(GetCurrentProcess(), (PPROCESS_MEMORY_COUNTERS)&Before, sizeof(Before)));
    for (Index = 0; Index < COMMIT_THREADS; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, CommitWorker, (PVOID)(ULONG_PTR)(Index + 1), 0, NULL);
        CHECK(Threads[Index] != NULL);
    }
    for (Spins = 0; CommitStarted < COMMIT_THREADS && Spins < 3000; Spins++)
        Sleep(10);
    CHECK(CommitStarted == COMMIT_THREADS);
    CHECK(GetMemoryInfo(GetCurrentProcess(), (PPROCESS_MEMORY_COUNTERS)&After, sizeof(After)));
    Growth = (LONG64)After.PrivateUsage - (LONG64)Before.PrivateUsage;
    CHECK(Growth < COMMIT_THREADS * 2 * 1024 * 1024);

    SetEvent(CommitGate);
    for (Index = 0; Index < COMMIT_THREADS; Index++)
    {
        if (!Threads[Index])
            continue;
        CHECK(WaitForSingleObject(Threads[Index], 30000) == WAIT_OBJECT_0);
        CloseHandle(Threads[Index]);
    }
    CloseHandle(CommitGate);
    printf("EMUTEST: %d running threads added %lld KB of private commit\n", COMMIT_THREADS, Growth / 1024);
}

#define HANDSHAKE_PAIRS  4
#define HANDSHAKE_ROUNDS 5000

typedef struct _HANDSHAKE_SIDE
{
    HANDLE Port;
    volatile LONG State;
    volatile LONG Incoming;
} HANDSHAKE_SIDE;

typedef struct _HANDSHAKE_PAIR
{
    HANDSHAKE_SIDE Sides[2];
    volatile LONG LostWakeups;
    volatile LONG Rounds;
} HANDSHAKE_PAIR;

typedef struct _HANDSHAKE_WORKER
{
    HANDSHAKE_PAIR *Pair;
    ULONG Side;
} HANDSHAKE_WORKER;

static
VOID
HandshakePost(
    _Inout_ HANDSHAKE_SIDE *Side)
{
    InterlockedIncrement(&Side->Incoming);
    if (!InterlockedExchange(&Side->State, 1))
        PostQueuedCompletionStatus(Side->Port, 0, 1, NULL);
}

static
DWORD
WINAPI
HandshakeWorker(
    _In_ PVOID Parameter)
{
    HANDSHAKE_WORKER *Worker = Parameter;
    HANDSHAKE_SIDE *Self = &Worker->Pair->Sides[Worker->Side];
    HANDSHAKE_SIDE *Other = &Worker->Pair->Sides[!Worker->Side];
    LPOVERLAPPED Overlapped;
    ULONG_PTR Key;
    DWORD Bytes;
    LONG Work;

    if (Worker->Side == 0)
        HandshakePost(Other);
    while (Worker->Pair->Rounds < HANDSHAKE_ROUNDS)
    {
        Work = InterlockedExchange(&Self->Incoming, 0);
        if (Work)
        {
            if (InterlockedIncrement(&Worker->Pair->Rounds) <= HANDSHAKE_ROUNDS)
                HandshakePost(Other);
            continue;
        }
        if (GetQueuedCompletionStatus(Self->Port, &Bytes, &Key, &Overlapped, 1000))
            InterlockedExchange(&Self->State, 0);
        else if (Self->Incoming)
            InterlockedIncrement(&Worker->Pair->LostWakeups);
    }
    HandshakePost(Other);
    return 0;
}

static
VOID
TestCompletionPortHandshake(VOID)
{
    static HANDSHAKE_PAIR Pairs[HANDSHAKE_PAIRS];
    HANDSHAKE_WORKER Workers[HANDSHAKE_PAIRS * 2];
    HANDLE Threads[HANDSHAKE_PAIRS * 2];
    LONG Lost = 0, Rounds = 0;
    DWORD Index, Start = GetTickCount();

    RtlZeroMemory(Pairs, sizeof(Pairs));
    for (Index = 0; Index < HANDSHAKE_PAIRS * 2; Index++)
    {
        HANDSHAKE_PAIR *Pair = &Pairs[Index / 2];

        Pair->Sides[Index % 2].Port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
        CHECK(Pair->Sides[Index % 2].Port != NULL);
    }
    for (Index = 0; Index < HANDSHAKE_PAIRS * 2; Index++)
    {
        Workers[Index].Pair = &Pairs[Index / 2];
        Workers[Index].Side = Index % 2;
        Threads[Index] = CreateThread(NULL, 0, HandshakeWorker, &Workers[Index], 0, NULL);
        CHECK(Threads[Index] != NULL);
    }
    for (Index = 0; Index < HANDSHAKE_PAIRS * 2; Index++)
    {
        if (!Threads[Index])
            continue;
        CHECK(WaitForSingleObject(Threads[Index], 120000) == WAIT_OBJECT_0);
        CloseHandle(Threads[Index]);
    }
    for (Index = 0; Index < HANDSHAKE_PAIRS; Index++)
    {
        Lost += Pairs[Index].LostWakeups;
        Rounds += min(Pairs[Index].Rounds, HANDSHAKE_ROUNDS);
        CloseHandle(Pairs[Index].Sides[0].Port);
        CloseHandle(Pairs[Index].Sides[1].Port);
    }
    CHECK(Rounds == HANDSHAKE_PAIRS * HANDSHAKE_ROUNDS);
    CHECK(Lost == 0);
    printf("EMUTEST: %ld completion port handshakes, %ld lost wakeups, %lu ms\n", Rounds, Lost, GetTickCount() - Start);
}

static
VOID
TestFiles(VOID)
{
    static const CHAR Message[] = "emulated guest file round trip";
    WCHAR Directory[MAX_PATH], Name[MAX_PATH];
    CHAR Buffer[sizeof(Message)];
    HANDLE File;
    DWORD Count;

    CHECK(GetTempPathW(RTL_NUMBER_OF(Directory), Directory) != 0);
    CHECK(GetTempFileNameW(Directory, L"emu", 0, Name) != 0);
    File = CreateFileW(Name,
                       GENERIC_READ | GENERIC_WRITE,
                       0,
                       NULL,
                       CREATE_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY,
                       NULL);
    CHECK(File != INVALID_HANDLE_VALUE);
    if (File == INVALID_HANDLE_VALUE) return;

    Count = 0;
    CHECK(WriteFile(File, Message, sizeof(Message), &Count, NULL) && Count == sizeof(Message));
    CHECK(GetFileSize(File, NULL) == sizeof(Message));
    CHECK(SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0);
    Count = 0;
    RtlZeroMemory(Buffer, sizeof(Buffer));
    CHECK(ReadFile(File, Buffer, sizeof(Buffer), &Count, NULL) && Count == sizeof(Message));
    CHECK(!memcmp(Message, Buffer, sizeof(Message)));
    CloseHandle(File);
    CHECK(GetFileAttributesW(Name) != INVALID_FILE_ATTRIBUTES);
    CHECK(DeleteFileW(Name));
    CHECK(GetFileAttributesW(Name) == INVALID_FILE_ATTRIBUTES);
    printf("EMUTEST: file round trip of %lu bytes: \"%s\"\n", Count, Buffer);
}

static
LONG
ExceptionFilter(
    _In_ PEXCEPTION_POINTERS Pointers,
    _Out_ volatile ULONG_PTR *Parameter)
{
    *Parameter = 0;
    if (Pointers->ExceptionRecord->ExceptionCode != TEST_EXCEPTION) return EXCEPTION_CONTINUE_SEARCH;
    if (Pointers->ExceptionRecord->NumberParameters == 2) *Parameter = Pointers->ExceptionRecord->ExceptionInformation[1];
    return EXCEPTION_EXECUTE_HANDLER;
}

static
VOID
TestStructuredExceptions(VOID)
{
    ULONG_PTR Arguments[2] = { 1, 0x5EC0DE };
    volatile LONG Caught = 0, Unwound = 0;
    volatile ULONG_PTR Parameter = 0;
    DWORD OldProtect;
    PVOID Page;

    Page = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(Page != NULL);
    if (Page)
    {
        CHECK(VirtualProtect(Page, 4096, PAGE_READONLY, &OldProtect));
        _SEH2_TRY
        {
            *(volatile LONG *)Page = 1;
        }
        _SEH2_EXCEPT(_SEH2_GetExceptionCode() == STATUS_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            Caught = 1;
        }
        _SEH2_END;
        CHECK(Caught == 1 && *(LONG *)Page == 0);
        CHECK(VirtualFree(Page, 0, MEM_RELEASE));
    }

    Caught = 0;
    _SEH2_TRY
    {
        _SEH2_TRY
        {
            RaiseException(TEST_EXCEPTION, 0, RTL_NUMBER_OF(Arguments), Arguments);
        }
        _SEH2_FINALLY
        {
            Unwound = 1;
        }
        _SEH2_END;
    }
    _SEH2_EXCEPT(ExceptionFilter(_SEH2_GetExceptionInformation(), &Parameter))
    {
        Caught = 1;
    }
    _SEH2_END;
    CHECK(Caught == 1 && Unwound == 1 && Parameter == 0x5EC0DE);
    printf("EMUTEST: SEH caught an access violation and exception %08lx\n", (ULONG)TEST_EXCEPTION);
}

#if defined(_M_AMD64) || defined(__x86_64__)
NTSYSAPI
DWORD
NTAPI
RtlAddGrowableFunctionTable(
    _Out_ PVOID *DynamicTable,
    _In_reads_(MaximumEntryCount) PRUNTIME_FUNCTION FunctionTable,
    _In_ DWORD EntryCount,
    _In_ DWORD MaximumEntryCount,
    _In_ ULONG_PTR RangeBase,
    _In_ ULONG_PTR RangeEnd);

NTSYSAPI
VOID
NTAPI
RtlDeleteGrowableFunctionTable(
    _In_ PVOID DynamicTable);

static
VOID
WINAPI
RaiseThroughDynamicCode(VOID)
{
    RaiseException(TEST_EXCEPTION, 0, 0, NULL);
}

static
PRUNTIME_FUNCTION
CALLBACK
LookupDynamicCode(
    _In_ DWORD64 ControlPc,
    _In_opt_ PVOID Context)
{
    return Context;
}

static
BOOLEAN
CallDynamicCode(
    _In_ PVOID Code)
{
    volatile BOOLEAN Caught = FALSE;

    _SEH2_TRY
    {
        ((VOID (WINAPI *)(VOID))Code)();
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == TEST_EXCEPTION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        Caught = TRUE;
    }
    _SEH2_END;
    return Caught;
}

static
VOID
TestDynamicFunctionTables(VOID)
{
    static const UCHAR Function[] =
    {
        0x48, 0x83, 0xEC, 0x28,
        0xFF, 0x15, 0x26, 0x00, 0x00, 0x00,
        0x48, 0x83, 0xC4, 0x28,
        0xC3
    };
    static const UCHAR UnwindInfo[] = { 0x01, 0x04, 0x01, 0x00, 0x04, 0x42, 0x00, 0x00 };
    RUNTIME_FUNCTION Entry;
    PRUNTIME_FUNCTION Found;
    DWORD64 ImageBase, Identifier;
    PVOID Growable = NULL;
    PUCHAR Base;

    Base = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    CHECK(Base != NULL);
    if (!Base) return;

    memcpy(Base + 0x10, Function, sizeof(Function));
    *(PVOID *)(Base + 0x40) = (PVOID)RaiseThroughDynamicCode;
    memcpy(Base + 0x80, UnwindInfo, sizeof(UnwindInfo));
    CHECK(FlushInstructionCache(GetCurrentProcess(), Base, 4096));
    Entry.BeginAddress = 0x10;
    Entry.EndAddress = 0x10 + sizeof(Function);
    Entry.UnwindData = 0x80;

    CHECK(RtlAddFunctionTable(&Entry, 1, (DWORD64)Base));
    ImageBase = 0;
    CHECK(RtlLookupFunctionEntry((DWORD64)Base + 0x1A, &ImageBase, NULL) == &Entry && ImageBase == (DWORD64)Base);
    CHECK(CallDynamicCode(Base + 0x10));
    CHECK(RtlDeleteFunctionTable(&Entry));
    CHECK(RtlLookupFunctionEntry((DWORD64)Base + 0x1A, &ImageBase, NULL) == NULL);

    Identifier = (DWORD64)Base | 3;
    CHECK(RtlInstallFunctionTableCallback(Identifier, (DWORD64)Base, 4096, LookupDynamicCode, &Entry, NULL));
    ImageBase = 0;
    Found = RtlLookupFunctionEntry((DWORD64)Base + 0x1A, &ImageBase, NULL);
    CHECK(Found == &Entry && ImageBase == (DWORD64)Base);
    CHECK(CallDynamicCode(Base + 0x10));
    CHECK(RtlDeleteFunctionTable((PRUNTIME_FUNCTION)Identifier));

    CHECK(RtlAddGrowableFunctionTable(&Growable, &Entry, 1, 1, (ULONG_PTR)Base, (ULONG_PTR)Base + 4096) == 0);
    CHECK(Growable != NULL);
    ImageBase = 0;
    CHECK(RtlLookupFunctionEntry((DWORD64)Base + 0x1A, &ImageBase, NULL) == &Entry && ImageBase == (DWORD64)Base);
    CHECK(CallDynamicCode(Base + 0x10));
    if (Growable) RtlDeleteGrowableFunctionTable(Growable);
    CHECK(RtlLookupFunctionEntry((DWORD64)Base + 0x1A, &ImageBase, NULL) == NULL);

    CHECK(VirtualFree(Base, 0, MEM_RELEASE));
    printf("EMUTEST: exceptions crossed code described by dynamic function tables\n");
}

static
PVOID
FindExportInDirectory(
    _In_ HMODULE Module,
    _In_ PCSTR Name)
{
    PUCHAR Base = (PUCHAR)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_EXPORT_DIRECTORY Exports =
        (PIMAGE_EXPORT_DIRECTORY)(Base + Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress);
    PULONG Functions = (PULONG)(Base + Exports->AddressOfFunctions);
    PULONG ExportNames = (PULONG)(Base + Exports->AddressOfNames);
    PUSHORT Ordinals = (PUSHORT)(Base + Exports->AddressOfNameOrdinals);
    ULONG Index;

    for (Index = 0; Index < Exports->NumberOfNames; Index++)
    {
        if (!strcmp((PCSTR)(Base + ExportNames[Index]), Name)) return Base + Functions[Ordinals[Index]];
    }
    return NULL;
}

static
VOID
TestServiceStubs(VOID)
{
    static const PCSTR Names[] = { "NtClose", "ZwClose" };
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    NTSTATUS (NTAPI *Close)(HANDLE);
    const UCHAR *Code;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Names); Index++)
    {
        Code = (const UCHAR *)GetProcAddress(Ntdll, Names[Index]);
        CHECK(Code && Code[0] == 0x4C && Code[1] == 0x8B && Code[2] == 0xD1 && Code[3] == 0xB8);
        if (!Code) continue;
        Close = (NTSTATUS (NTAPI *)(HANDLE))Code;
        CHECK(Close((HANDLE)(ULONG_PTR)0x7FFFFFF0) == STATUS_INVALID_HANDLE);
    }
    CHECK(FindExportInDirectory(Ntdll, "NtCreateFile") == (PVOID)GetProcAddress(Ntdll, "NtCreateFile"));
}
#else
static
VOID
TestDynamicFunctionTables(VOID)
{
}


static
VOID
TestServiceStubs(VOID)
{
}
#endif

#if defined(_M_IX86) || defined(_M_AMD64) || defined(__i386__) || defined(__x86_64__)
static
DWORD
WINAPI
RewriteCodeThread(
    _In_ PVOID Parameter)
{
    static const UCHAR Code[] = { 0xB8, 0x78, 0x56, 0x34, 0x12, 0xC3 };

    memcpy(Parameter, Code, sizeof(Code));
    return 0;
}

static
VOID
TestSelfModifyingCode(VOID)
{
    static const UCHAR Code[] = { 0xB8, 0x00, 0x00, 0x00, 0x00, 0xC3 };
    ULONG (*Function)(VOID);
    PUCHAR Base;
    HANDLE Thread;
    ULONG Round, Stale = 0;

    Base = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    CHECK(Base != NULL);
    if (!Base) return;

    memcpy(Base, Code, sizeof(Code));
    Function = (ULONG (*)(VOID))Base;
    CHECK(Function() == 0);
    for (Round = 1; Round <= 64; Round++)
    {
        *(volatile ULONG *)(Base + 1) = Round;
        if (Function() != Round)
            Stale++;
    }
    CHECK(Stale == 0);

    Thread = CreateThread(NULL, 0, RewriteCodeThread, Base, 0, NULL);
    CHECK(Thread != NULL);
    if (Thread)
    {
        CHECK(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0);
        CloseHandle(Thread);
        CHECK(Function() == 0x12345678);
    }

    CHECK(VirtualFree(Base, 0, MEM_RELEASE));
    printf("EMUTEST: code rewritten without FlushInstructionCache ran %lu stale times of 64\n", Stale);
}
#else
static
VOID
TestSelfModifyingCode(VOID)
{
}
#endif

static
LONG
NTAPI
ContinueHandler(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    volatile double Scratch[16];
    UCHAR Buffer[512];
    DWORD OldProtect;
    ULONG Index;

    if (Pointers->ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION ||
        Pointers->ExceptionRecord->NumberParameters < 2 ||
        (PVOID)Pointers->ExceptionRecord->ExceptionInformation[1] != FaultPage)
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Scratch); Index++) Scratch[Index] = -1.0 / (Index + 1);
    memset(Buffer, 0xA5, sizeof(Buffer));
    if (Scratch[3] == 0.0 || Buffer[17] != 0xA5) return EXCEPTION_CONTINUE_SEARCH;
    if (!VirtualProtect(FaultPage, 4096, PAGE_READWRITE, &OldProtect)) return EXCEPTION_CONTINUE_SEARCH;
    InterlockedIncrement(&FaultsContinued);
    return EXCEPTION_CONTINUE_EXECUTION;
}

static
DECLSPEC_NOINLINE
double
SumAcrossStore(
    _Out_ volatile LONG *Target,
    _In_ const volatile double *Seed)
{
    double V0 = Seed[0] * 1.25, V1 = Seed[1] * 2.5, V2 = Seed[2] * 3.75, V3 = Seed[3] * 5.0;
    double V4 = Seed[4] * 6.25, V5 = Seed[5] * 7.5, V6 = Seed[6] * 8.75, V7 = Seed[7] * 10.0;
    double V8 = Seed[8] * 11.25, V9 = Seed[9] * 12.5, V10 = Seed[10] * 13.75, V11 = Seed[11] * 15.0;

    *Target = 1;
    return V0 + V1 * 2 + V2 * 3 + V3 * 4 + V4 * 5 + V5 * 6 + V6 * 7 + V7 * 8 + V8 * 9 + V9 * 10 + V10 * 11 + V11 * 12;
}

static LONG UserApcs;
static ULONG_PTR UserApcData;
static LONG IoCompletions;
static DWORD IoCompletionBytes;
static LONG TimerApcs;

static
VOID
CALLBACK
UserApc(
    _In_ ULONG_PTR Data)
{
    UserApcData = Data;
    InterlockedIncrement(&UserApcs);
}

static
VOID
CALLBACK
IoCompletion(
    _In_ DWORD ErrorCode,
    _In_ DWORD Bytes,
    _In_ LPOVERLAPPED Overlapped)
{
    CHECK(ErrorCode == ERROR_SUCCESS);
    IoCompletionBytes = Bytes;
    InterlockedIncrement(&IoCompletions);
}

static
VOID
CALLBACK
TimerCompletion(
    _In_opt_ PVOID Context,
    _In_ DWORD Low,
    _In_ DWORD High)
{
    CHECK(Context == (PVOID)(ULONG_PTR)0x7135);
    InterlockedIncrement(&TimerApcs);
}

static
VOID
TestApcs(VOID)
{
    static const CHAR Message[] = "asynchronous procedure call";
    WCHAR Directory[MAX_PATH], Name[MAX_PATH];
    OVERLAPPED Overlapped = { 0 };
    LARGE_INTEGER Due;
    HANDLE File, Timer;
    ULONG Index;

    CHECK(QueueUserAPC(UserApc, GetCurrentThread(), 0x5A5A) != 0);
    CHECK(UserApcs == 0);
    CHECK(SleepEx(0, TRUE) == WAIT_IO_COMPLETION);
    CHECK(UserApcs == 1 && UserApcData == 0x5A5A);
    CHECK(SleepEx(0, TRUE) == 0);

    CHECK(GetTempPathW(RTL_NUMBER_OF(Directory), Directory) != 0);
    CHECK(GetTempFileNameW(Directory, L"apc", 0, Name) != 0);
    File = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    CHECK(File != INVALID_HANDLE_VALUE);
    if (File != INVALID_HANDLE_VALUE)
    {
        CHECK(WriteFileEx(File, Message, sizeof(Message), &Overlapped, IoCompletion));
        for (Index = 0; Index < 100 && !IoCompletions; Index++) SleepEx(10, TRUE);
        CHECK(IoCompletions == 1 && IoCompletionBytes == sizeof(Message));
        CloseHandle(File);
    }

    Timer = CreateWaitableTimerW(NULL, FALSE, NULL);
    CHECK(Timer != NULL);
    if (Timer)
    {
        Due.QuadPart = -10 * 1000 * 10;
        CHECK(SetWaitableTimer(Timer, &Due, 0, TimerCompletion, (PVOID)(ULONG_PTR)0x7135, FALSE));
        for (Index = 0; Index < 100 && !TimerApcs; Index++) SleepEx(10, TRUE);
        CHECK(TimerApcs == 1);
        CloseHandle(Timer);
    }

    printf("EMUTEST: %ld user, %ld I/O and %ld timer APCs delivered\n", UserApcs, IoCompletions, TimerApcs);
}

#if defined(_M_AMD64) || defined(__x86_64__)
#define CONTEXT_PC(Context) ((Context)->Rip)
#define CONTEXT_SP(Context) ((Context)->Rsp)
#define CONTEXT_ARG0(Context) ((Context)->Rcx)
#define CALL_RETURN_SLOT    sizeof(PVOID)
#elif defined(_M_IX86) || defined(__i386__)
#define CONTEXT_PC(Context) ((Context)->Eip)
#define CONTEXT_SP(Context) ((Context)->Esp)
#define CONTEXT_ARG0(Context) ((Context)->Eax)
#define CALL_RETURN_SLOT    sizeof(PVOID)
#elif defined(__riscv)
#define CONTEXT_PC(Context) ((Context)->Pc)
#define CONTEXT_SP(Context) ((Context)->Sp)
#define CONTEXT_ARG0(Context) ((Context)->A0)
#define CALL_RETURN_SLOT    0
#else
#define CONTEXT_PC(Context) ((Context)->Pc)
#define CONTEXT_SP(Context) ((Context)->Sp)
#define CONTEXT_ARG0(Context) ((Context)->X0)
#define CALL_RETURN_SLOT    0
#endif

static volatile LONG SpinStop;
static volatile LONG SpinRounds;
static volatile ULONG_PTR SpinMarker;
static volatile LONG WaiterStarted;

static
DWORD
WINAPI
Spinner(
    _In_ PVOID Parameter)
{
    volatile UCHAR Marker = 0;
    double Sum = 0.0;
    LONG Rounds = 0;

    SpinMarker = (ULONG_PTR)&Marker;
    while (!SpinStop)
    {
        Sum += 1.0;
        Rounds++;
        SpinRounds = Rounds;
    }
    return Sum == (double)Rounds ? 0 : 1;
}

static
DECLSPEC_NOINLINE
VOID
WINAPI
Redirected(VOID)
{
    ExitThread(0x42);
}

static
DWORD
WINAPI
Waiter(
    _In_ PVOID Parameter)
{
    InterlockedExchange(&WaiterStarted, 1);
    return WaitForSingleObject((HANDLE)Parameter, INFINITE) == WAIT_OBJECT_0 ? 0x33 : 1;
}

static
BOOLEAN
InModule(
    _In_ ULONG_PTR Address,
    _In_opt_ HMODULE Module)
{
    PIMAGE_NT_HEADERS Headers = Module ? RtlImageNtHeader(Module) : NULL;

    return Headers && Address >= (ULONG_PTR)Module &&
           Address < (ULONG_PTR)Module + Headers->OptionalHeader.SizeOfImage;
}

static
HANDLE
StartSpinner(VOID)
{
    HANDLE Thread;
    ULONG Index;

    SpinStop = 0;
    SpinRounds = 0;
    Thread = CreateThread(NULL, 0, Spinner, NULL, 0, NULL);
    CHECK(Thread != NULL);
    for (Index = 0; Thread && Index < 5000 && !SpinRounds; Index++) Sleep(1);
    CHECK(SpinRounds != 0);
    return Thread;
}

static
VOID
TestThreadContext(VOID)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    CONTEXT Context, Again;
    HANDLE Thread, Event;
    BOOLEAN Waiting;
    DWORD ExitCode;
    LONG Before;
    ULONG Index;

    Thread = StartSpinner();
    if (!Thread) return;
    for (Index = 0; Index < 16; Index++)
    {
        CHECK(SuspendThread(Thread) == 0);
        Context.ContextFlags = CONTEXT_FULL;
        CHECK(GetThreadContext(Thread, &Context));
        Before = SpinRounds;
        Sleep(5);
        CHECK(SpinRounds == Before);
        CHECK(InModule(CONTEXT_PC(&Context), GetModuleHandleW(NULL)));
        CHECK(CONTEXT_SP(&Context) <= SpinMarker && SpinMarker - CONTEXT_SP(&Context) < 0x1000);
        CHECK(ResumeThread(Thread) == 1);
        Sleep(1);
    }

    CHECK(SuspendThread(Thread) == 0);
    CHECK(SuspendThread(Thread) == 1);
    Context.ContextFlags = CONTEXT_FULL;
    Again.ContextFlags = CONTEXT_FULL;
    CHECK(GetThreadContext(Thread, &Context));
    CHECK(GetThreadContext(Thread, &Again));
    CHECK(CONTEXT_PC(&Context) == CONTEXT_PC(&Again) && CONTEXT_SP(&Context) == CONTEXT_SP(&Again));
    CHECK(ResumeThread(Thread) == 2);
    CONTEXT_PC(&Context) = (ULONG_PTR)Redirected;
    CONTEXT_SP(&Context) = ((CONTEXT_SP(&Context) - 0x100) & ~(ULONG_PTR)15) - CALL_RETURN_SLOT;
    CHECK(SetThreadContext(Thread, &Context));
    CHECK(ResumeThread(Thread) == 1);
    CHECK(WaitForSingleObject(Thread, 30000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(Thread, &ExitCode) && ExitCode == 0x42);
    CloseHandle(Thread);

    Thread = StartSpinner();
    if (!Thread) return;
    for (Index = 0; Index < 32; Index++)
    {
        CHECK(SuspendThread(Thread) == 0);
        Context.ContextFlags = CONTEXT_FULL | CONTEXT_FLOATING_POINT;
        CHECK(GetThreadContext(Thread, &Context));
        CHECK(ResumeThread(Thread) == 1);
        Sleep(1);
    }
    SpinStop = 1;
    CHECK(WaitForSingleObject(Thread, 30000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(Thread, &ExitCode) && ExitCode == 0);
    CloseHandle(Thread);

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(Event != NULL);
    if (!Event) return;
    WaiterStarted = 0;
    Thread = CreateThread(NULL, 0, Waiter, Event, 0, NULL);
    CHECK(Thread != NULL);
    if (Thread)
    {
        for (Index = 0; Index < 5000 && !WaiterStarted; Index++) Sleep(1);
        CHECK(WaiterStarted != 0);
        Waiting = FALSE;
        for (Index = 0; Index < 500; Index++)
        {
            Sleep(10);
            CHECK(SuspendThread(Thread) == 0);
            Context.ContextFlags = CONTEXT_FULL;
            CHECK(GetThreadContext(Thread, &Context));
            Waiting = InModule(CONTEXT_PC(&Context), Ntdll);
            if (Waiting || sizeof(PVOID) != 8) break;
            CHECK(ResumeThread(Thread) == 1);
        }
        if (sizeof(PVOID) == 8) CHECK(Waiting);
        CHECK(ResumeThread(Thread) == 1);
        CHECK(SetEvent(Event));
        CHECK(WaitForSingleObject(Thread, 30000) == WAIT_OBJECT_0);
        CHECK(GetExitCodeThread(Thread, &ExitCode) && ExitCode == 0x33);
        CloseHandle(Thread);
    }
    CloseHandle(Event);
    printf("EMUTEST: suspended thread contexts read, redirected and resumed\n");
}

static
VOID
TestFloatingStateAcrossFault(VOID)
{
    volatile double Seed[12];
    volatile LONG Plain = 0;
    double Expected, Actual;
    DWORD OldProtect;
    PVOID Handler;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Seed); Index++) Seed[Index] = 1.0 + Index / 7.0;

    FaultPage = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(FaultPage != NULL);
    if (!FaultPage) return;

    Handler = AddVectoredExceptionHandler(1, ContinueHandler);
    CHECK(Handler != NULL);
    CHECK(VirtualProtect(FaultPage, 4096, PAGE_READONLY, &OldProtect));

    Expected = SumAcrossStore(&Plain, Seed);
    Actual = SumAcrossStore((volatile LONG *)FaultPage, Seed);
    CHECK(FaultsContinued == 1);
    CHECK(*(LONG *)FaultPage == 1 && Plain == 1);
    CHECK(Actual == Expected);

    if (Handler) RemoveVectoredExceptionHandler(Handler);
    CHECK(VirtualFree(FaultPage, 0, MEM_RELEASE));
    printf("EMUTEST: floating-point registers survived a continued fault (%ld continued)\n", FaultsContinued);
}

typedef int (*PINDIRECT_INT)(int, short, float, double);
typedef double (*PINDIRECT_DOUBLE)(float, double, int);

static
int
IndirectInt(
    _In_ int A,
    _In_ short B,
    _In_ float C,
    _In_ double D)
{
    return A * B - (int)(C * 2) - (int)D;
}

static
double
IndirectDouble(
    _In_ float A,
    _In_ double B,
    _In_ int C)
{
    return A * B + C;
}

static
VOID
TestIndirectCalls(VOID)
{
    static PINDIRECT_INT volatile IntTarget = IndirectInt;
    static PINDIRECT_DOUBLE volatile DoubleTarget = IndirectDouble;

    CHECK(IntTarget(-6, 7, 1.5f, 4.0) == -49);
    CHECK(DoubleTarget(0.5f, -3.0, 9) == 7.5);
}

#if defined(_M_AMD64) || defined(__x86_64__)
#include <emmintrin.h>
#endif

static
VOID
TestMisalignedVectors(VOID)
{
    DECLSPEC_ALIGN(16) UCHAR Source[64];
    DECLSPEC_ALIGN(16) UCHAR Target[64];
    ULONG Offset, Index;
    LONG Mismatches = 0;

    for (Index = 0; Index < sizeof(Source); Index++) Source[Index] = (UCHAR)(Index * 7 + 1);
    for (Offset = 1; Offset < 16; Offset++)
    {
        RtlZeroMemory(Target, sizeof(Target));
#if defined(_M_AMD64) || defined(__x86_64__)
        _mm_storeu_si128((__m128i *)(Target + Offset), _mm_loadu_si128((const __m128i *)(Source + Offset)));
        _mm_storel_epi64((__m128i *)(Target + Offset + 16), _mm_loadl_epi64((const __m128i *)(Source + Offset + 16)));
        _mm_store_ss((float *)(Target + Offset + 24), _mm_load_ss((const float *)(Source + Offset + 24)));
#else
        memcpy(Target + Offset, Source + Offset, 28);
#endif
        for (Index = 0; Index < sizeof(Target); Index++)
        {
            if (Target[Index] != ((Index >= Offset && Index < Offset + 28) ? Source[Index] : 0)) Mismatches++;
        }
    }
    CHECK(Mismatches == 0);
    printf("EMUTEST: misaligned 128-bit, 64-bit and 32-bit vector moves verified\n");
}

#if defined(_M_AMD64) || defined(__x86_64__)
#include <libernt/emuhost.h>
#include "rv64xtest.h"

#define RV64X_STRING2(Value) #Value
#define RV64X_STRING(Value) RV64X_STRING2(Value)

__attribute__((naked))
static
ULONG64
Rv64xLoadHost(
    _In_ PCWSTR Name)
{
    __asm__ __volatile__("movq %rcx, %r10\n\t"
                         "movl $" RV64X_STRING(EMU_HOST_SERVICE_LOAD) ", %eax\n\t"
                         "syscall\n\t"
                         "ret");
}

static
int
Rv64xIntCallback(
    _In_ int A,
    _In_ short B,
    _In_ unsigned char C,
    _In_ float D,
    _In_ double E,
    _In_ int F,
    _In_ float G,
    _In_ long long H,
    _In_ int I,
    _In_ double J)
{
    CHECK(A == -7 && B == -2 && C == 250 && D == 1.5f && E == -2.25 && F == 100000 && G == 0.5f &&
          H == -5000000000LL && I == 3 && J == 9.0);
    return -5;
}

static
float
Rv64xFloatCallback(
    _In_ float A,
    _In_ double B)
{
    CHECK(A == 1.25f && B == 2.5);
    return A + (float)B;
}

static
VOID
TestRv64X(VOID)
{
    WCHAR Directory[MAX_PATH];
    PRV64X_TEST_TABLE Table;
    char Buffer[64] = { 0 };
    RV64X_PAIR First = { 0x1111, 0x2222 }, Second = { 0x300000000ULL, (ULONG64)-9 };
    const LONG64 PairExpected = -3 + 0x1111 * 2 + 0x2222 * 3 + 5 * 5 + -7 * 7 + 11 * 11 + 13 * 13 +
                                0x300000000LL * 17 + -9 * 19 + -17 * 23;
    UINT Length;

    Length = GetWindowsDirectoryW(Directory, MAX_PATH - 16);
    if (!Length || Length >= MAX_PATH - 16) return;
    wcscat(Directory, L"\\SystemAMD64");
    if (GetFileAttributesW(Directory) == INVALID_FILE_ATTRIBUTES) return;

    Table = (PRV64X_TEST_TABLE)(ULONG_PTR)Rv64xLoadHost(RV64X_TEST_LIBRARY);
    if (!Table)
    {
        printf("EMUTEST: no RV64X host library\n");
        return;
    }
    CHECK(Table->Size >= sizeof(*Table));
    CHECK(GetModuleHandleW(RV64X_TEST_LIBRARY) != NULL);
    CHECK(((int (*)(int, short, unsigned char, long long))(ULONG_PTR)Table->Add)(-5, -300, 200, 10000000000LL) ==
          (int)(-5 - 300 + 200 + 10000000000LL));
    CHECK(((double (*)(float, double, int, float, double, int, float, double, signed char, unsigned short))
           (ULONG_PTR)Table->Mix)(1.5f, 2.25, -3, 4.5f, -5.25, 6, 7.5f, 8.25, -9, 65000) ==
          1.5f + 2.25 * 2 + -3 * 4 + 4.5f * 8 + -5.25 * 16 + 6 * 32 + 7.5f * 64 + 8.25 * 128 + -9 * 256 + 65000 * 512.0);
    CHECK(((int (*)(PRV64X_INT_CALLBACK))(ULONG_PTR)Table->CallInt)(Rv64xIntCallback) == -15);
    CHECK(((float (*)(PRV64X_FLOAT_CALLBACK))(ULONG_PTR)Table->CallFloat)(Rv64xFloatCallback) == 7.5f);
    CHECK(((int (*)(PRV64X_FORMAT_CALLBACK, char *, size_t))(ULONG_PTR)Table->CallFormat)(
              (PRV64X_FORMAT_CALLBACK)_snprintf, Buffer, sizeof(Buffer)) == 13);
    CHECK(!strcmp(Buffer, "42 3.25 x 0.5"));
    CHECK(((int (*)(int, short, unsigned char, long long))(ULONG_PTR)Table->NativeAdd)(7, -2, 255, -1LL) == 259);
    CHECK(((double (*)(float, double, int, float, double, int, float, double, signed char, unsigned short))
           (ULONG_PTR)Table->NativeMix)(0.5f, 1.0, 2, 0.25f, -1.0, 1, 2.0f, 0.5, 1, 2) ==
          0.5f + 1.0 * 2 + 2 * 4 + 0.25f * 8 + -1.0 * 16 + 1 * 32 + 2.0f * 64 + 0.5 * 128 + 1 * 256 + 2 * 512.0);
    CHECK(((int (*)(char *, size_t, const char *, ...))(ULONG_PTR)Table->NativeFormat)(
              Buffer, sizeof(Buffer), "%.2f %d %s %lld %d %d %d %.1f", 3.25, 42, "x", 5000000000LL, 1, 2, 3, 0.5) == 30);
    CHECK(!strcmp(Buffer, "3.25 42 x 5000000000 1 2 3 0.5"));
    CHECK(((PRV64X_PAIR_FUNCTION)(ULONG_PTR)Table->Pair)(-3, First, 5, -7, 11, 13, Second, -17) == PairExpected);
    CHECK(((PRV64X_PAIR_FUNCTION)(ULONG_PTR)Table->NativePair)(-3, First, 5, -7, 11, 13, Second, -17) == PairExpected);
    printf("EMUTEST: RV64X entry descriptors, exit thunks and direct native entry verified\n");
}
#else
static
VOID
TestRv64X(VOID)
{
}
#endif

static
VOID
TestMachines(VOID)
{
    typedef BOOL (WINAPI *PIS_WOW64_PROCESS2)(HANDLE, PUSHORT, PUSHORT);
    typedef HRESULT (WINAPI *PGET_MACHINE_TYPE_ATTRIBUTES)(USHORT, MACHINE_ATTRIBUTES *);
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    PIS_WOW64_PROCESS2 pIsWow64Process2 = (PIS_WOW64_PROCESS2)GetProcAddress(Kernel32, "IsWow64Process2");
    PGET_MACHINE_TYPE_ATTRIBUTES pGetMachineTypeAttributes =
        (PGET_MACHINE_TYPE_ATTRIBUTES)GetProcAddress(Kernel32, "GetMachineTypeAttributes");
    MACHINE_ATTRIBUTES Attributes;
    USHORT ProcessMachine, NativeMachine;

    if (!pIsWow64Process2 || !pGetMachineTypeAttributes ||
        !pIsWow64Process2(GetCurrentProcess(), &ProcessMachine, &NativeMachine) ||
        NativeMachine != IMAGE_FILE_MACHINE_RISCV64)
    {
        return;
    }

    CHECK(SUCCEEDED(pGetMachineTypeAttributes(IMAGE_FILE_MACHINE_RISCV64, &Attributes)) &&
          (Attributes & UserEnabled) && (Attributes & KernelEnabled));
    CHECK(SUCCEEDED(pGetMachineTypeAttributes(IMAGE_FILE_MACHINE_AMD64, &Attributes)) &&
          (Attributes & UserEnabled) && !(Attributes & KernelEnabled) && !(Attributes & Wow64Container));
    CHECK(SUCCEEDED(pGetMachineTypeAttributes(IMAGE_FILE_MACHINE_I386, &Attributes)) &&
          (Attributes & UserEnabled) && (Attributes & Wow64Container));
    CHECK(SUCCEEDED(pGetMachineTypeAttributes(IMAGE_FILE_MACHINE_ARM64, &Attributes)) && !Attributes);
    printf("EMUTEST: a riscv64 machine runs riscv64, AMD64 and x86 user mode\n");
}

static
BOOL
TestArm64EcStackProbeExports(VOID)
{
    typedef BOOL (WINAPI *PIS_WOW64_PROCESS2)(HANDLE, PUSHORT, PUSHORT);
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");
    PIS_WOW64_PROCESS2 pIsWow64Process2 = Kernel32 ? (PIS_WOW64_PROCESS2)GetProcAddress(Kernel32, "IsWow64Process2") : NULL;
    USHORT ProcessMachine, NativeMachine;
    FARPROC FromKernelBase, FromKernel32;

    if (RtlImageNtHeader(GetModuleHandleW(NULL))->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        !pIsWow64Process2 || !pIsWow64Process2(GetCurrentProcess(), &ProcessMachine, &NativeMachine) ||
        NativeMachine != IMAGE_FILE_MACHINE_ARM64)
    {
        return FALSE;
    }

    CHECK(KernelBase != NULL);
    FromKernelBase = GetProcAddress(KernelBase, "__chkstk_arm64ec");
    CHECK(FromKernelBase != NULL);
    FromKernel32 = GetProcAddress(Kernel32, "__chkstk_arm64ec");
    CHECK(FromKernel32 != NULL);
    CHECK(FromKernel32 == FromKernelBase);
    printf("EMUTEST: an AMD64 process on ARM64 resolves __chkstk_arm64ec: kernelbase %p, kernel32 %p\n",
           FromKernelBase, FromKernel32);
    return TRUE;
}

#define SANDBOX_CHILD_EXIT_CODE 23

static
VOID
TestUnhandledException(VOID)
{
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 32];
    STARTUPINFOW Si = { sizeof(Si) };
    PROCESS_INFORMATION Pi = { NULL };
    DWORD ExitCode = 0;

    CHECK(GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)) != 0);
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine) - 1, L"\"%ls\" unhandled", Path);
    CommandLine[ARRAYSIZE(CommandLine) - 1] = UNICODE_NULL;
    CHECK(CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Si, &Pi));
    if (!Pi.hProcess) return;
    CHECK(WaitForSingleObject(Pi.hProcess, 30000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeProcess(Pi.hProcess, &ExitCode) && ExitCode == (DWORD)STATUS_ACCESS_VIOLATION);
    CloseHandle(Pi.hThread);
    CloseHandle(Pi.hProcess);
    printf("EMUTEST: an unhandled access violation ended the child with %08lx\n", ExitCode);
}

#define LOCKDOWN_CHILD_EXIT_CODE 24

static
VOID
TestWin32kLockdownChild(VOID)
{
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 32];
    STARTUPINFOEXW Si = { { sizeof(Si) } };
    PROCESS_INFORMATION Pi = { NULL };
    DWORD64 Policy = PROCESS_CREATION_MITIGATION_POLICY_WIN32K_SYSTEM_CALL_DISABLE_ALWAYS_ON;
    SIZE_T Size = 0;
    DWORD ExitCode = 0;

    CHECK(GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)) != 0);
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine) - 1, L"\"%ls\" lockdownchild", Path);
    CommandLine[ARRAYSIZE(CommandLine) - 1] = UNICODE_NULL;
    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Si.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    CHECK(Si.lpAttributeList && InitializeProcThreadAttributeList(Si.lpAttributeList, 1, 0, &Size));
    if (!Si.lpAttributeList) return;
    CHECK(UpdateProcThreadAttribute(Si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY, &Policy,
                                    sizeof(Policy), NULL, NULL));
    CHECK(CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                         &Si.StartupInfo, &Pi));
    DeleteProcThreadAttributeList(Si.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, Si.lpAttributeList);
    if (!Pi.hProcess) return;
    CHECK(WaitForSingleObject(Pi.hProcess, 30000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeProcess(Pi.hProcess, &ExitCode) && ExitCode == (DWORD)STATUS_DLL_INIT_FAILED);
    CloseHandle(Pi.hThread);
    CloseHandle(Pi.hProcess);
    printf("EMUTEST: user32 failed to initialize in a child without win32k system calls (exit %08lx)\n", ExitCode);
}

static
VOID
TestSandboxedChild(VOID)
{
    DWORD64 Mitigations = PROCESS_CREATION_MITIGATION_POLICY_DEP_ENABLE |
                          PROCESS_CREATION_MITIGATION_POLICY_SEHOP_ENABLE |
                          PROCESS_CREATION_MITIGATION_POLICY_HEAP_TERMINATE_ALWAYS_ON |
                          PROCESS_CREATION_MITIGATION_POLICY_BOTTOM_UP_ASLR_ALWAYS_ON;
    SID_IDENTIFIER_AUTHORITY LabelAuthority = SECURITY_MANDATORY_LABEL_AUTHORITY;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;
    JOBOBJECT_BASIC_UI_RESTRICTIONS Ui;
    SID_AND_ATTRIBUTES Restricting[64];
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 32];
    WCHAR DesktopName[] = L"WinSta0\\emutest_sandbox";
    STARTUPINFOEXW Si;
    PROCESS_INFORMATION Pi;
    TOKEN_MANDATORY_LABEL *Label;
    BYTE UserBuffer[256], LabelBuffer[64];
    PTOKEN_GROUPS Groups = NULL;
    PTOKEN_USER User = (PTOKEN_USER)UserBuffer;
    HANDLE Token = NULL, Restricted = NULL, Job = NULL, StdOut = NULL;
    SECURITY_INFORMATION DesktopInfo = DACL_SECURITY_INFORMATION;
    SECURITY_ATTRIBUTES DesktopSecurity = { sizeof(DesktopSecurity), NULL, FALSE };
    PSECURITY_DESCRIPTOR LowLabel = NULL;
    BOOL SaclPresent = FALSE, SaclDefaulted = FALSE, HaveUser;
    PACL Sacl = NULL;
    HDESK Desktop = NULL;
    PSID LowSid = NULL;
    SIZE_T AttributeSize = 0;
    DWORD Length = 0, Count = 0, ExitCode = 0, Index;

    CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token));
    HaveUser = GetTokenInformation(Token, TokenUser, UserBuffer, sizeof(UserBuffer), &Length);
    CHECK(HaveUser);
    if (!HaveUser)
    {
        if (Token)
            CloseHandle(Token);
        return;
    }
    Restricting[Count].Sid = User->User.Sid;
    Restricting[Count++].Attributes = 0;
    GetTokenInformation(Token, TokenGroups, NULL, 0, &Length);
    Groups = HeapAlloc(GetProcessHeap(), 0, Length);
    CHECK(Groups && GetTokenInformation(Token, TokenGroups, Groups, Length, &Length));
    for (Index = 0; Groups && Index < Groups->GroupCount && Count < ARRAYSIZE(Restricting); Index++)
    {
        if (Groups->Groups[Index].Attributes & SE_GROUP_INTEGRITY)
            continue;
        Restricting[Count].Sid = Groups->Groups[Index].Sid;
        Restricting[Count++].Attributes = 0;
    }
    CHECK(CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, Count, Restricting, &Restricted));

    CHECK(AllocateAndInitializeSid(&LabelAuthority, 1, SECURITY_MANDATORY_LOW_RID, 0, 0, 0, 0, 0, 0, 0, &LowSid));
    Label = (TOKEN_MANDATORY_LABEL *)LabelBuffer;
    Label->Label.Sid = LowSid;
    Label->Label.Attributes = SE_GROUP_INTEGRITY;
    CHECK(Restricted && LowSid &&
          SetTokenInformation(Restricted, TokenIntegrityLevel, Label, sizeof(*Label) + GetLengthSid(LowSid)));

    Job = CreateJobObjectW(NULL, NULL);
    CHECK(Job != NULL);
    ZeroMemory(&Limits, sizeof(Limits));
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                              JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION |
                                              JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    Limits.BasicLimitInformation.ActiveProcessLimit = 1;
    CHECK(SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)));
    Ui.UIRestrictionsClass = JOB_OBJECT_UILIMIT_ALL;
    CHECK(SetInformationJobObject(Job, JobObjectBasicUIRestrictions, &Ui, sizeof(Ui)));

    GetUserObjectSecurity(GetThreadDesktop(GetCurrentThreadId()), &DesktopInfo, NULL, 0, &Length);
    DesktopSecurity.lpSecurityDescriptor = HeapAlloc(GetProcessHeap(), 0, Length);
    CHECK(DesktopSecurity.lpSecurityDescriptor &&
          GetUserObjectSecurity(GetThreadDesktop(GetCurrentThreadId()), &DesktopInfo,
                                DesktopSecurity.lpSecurityDescriptor, Length, &Length));
    Desktop = CreateDesktopW(L"emutest_sandbox", NULL, NULL, 0, GENERIC_ALL, &DesktopSecurity);
    CHECK(Desktop != NULL);
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"S:(ML;;NW;;;LW)", SDDL_REVISION_1,
                                                               &LowLabel, NULL));
    CHECK(LowLabel && GetSecurityDescriptorSacl(LowLabel, &SaclPresent, &Sacl, &SaclDefaulted));
    CHECK(Desktop && Sacl &&
          SetSecurityInfo(Desktop, SE_WINDOW_OBJECT, LABEL_SECURITY_INFORMATION, NULL, NULL, NULL, Sacl) ==
              ERROR_SUCCESS);

    CHECK(DuplicateHandle(GetCurrentProcess(), GetStdHandle(STD_OUTPUT_HANDLE), GetCurrentProcess(), &StdOut,
                          0, TRUE, DUPLICATE_SAME_ACCESS));
    InitializeProcThreadAttributeList(NULL, 2, 0, &AttributeSize);
    ZeroMemory(&Si, sizeof(Si));
    Si.StartupInfo.cb = sizeof(Si);
    Si.StartupInfo.lpDesktop = DesktopName;
    Si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    Si.StartupInfo.hStdOutput = StdOut;
    Si.StartupInfo.hStdError = StdOut;
    Si.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, AttributeSize);
    CHECK(Si.lpAttributeList && InitializeProcThreadAttributeList(Si.lpAttributeList, 2, 0, &AttributeSize));
    CHECK(UpdateProcThreadAttribute(Si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY,
                                    &Mitigations, sizeof(Mitigations), NULL, NULL));
    CHECK(UpdateProcThreadAttribute(Si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                    &StdOut, sizeof(StdOut), NULL, NULL));

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    ZeroMemory(CommandLine, sizeof(CommandLine));
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine) - 1, L"\"%ls\" sandboxchild", Path);
    ZeroMemory(&Pi, sizeof(Pi));
    CHECK(CreateProcessAsUserW(Restricted, Path, CommandLine, NULL, NULL, TRUE,
                               CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                               &Si.StartupInfo, &Pi));
    if (Pi.hProcess)
    {
        PVOID NtCreateFileAddress = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateFile");
        PROCESS_BASIC_INFORMATION ChildBasic;
        PVOID ChildImage = NULL;
        CONTEXT ChildContext;
        BYTE Remote[16];
        SIZE_T Read = 0;

        CHECK(NtCreateFileAddress &&
              ReadProcessMemory(Pi.hProcess, NtCreateFileAddress, Remote, sizeof(Remote), &Read) &&
              Read == sizeof(Remote) && !memcmp(Remote, NtCreateFileAddress, sizeof(Remote)));
        ZeroMemory(&ChildContext, sizeof(ChildContext));
        ChildContext.ContextFlags = CONTEXT_FULL;
        CHECK(GetThreadContext(Pi.hThread, &ChildContext));
        CHECK(NT_SUCCESS(NtQueryInformationProcess(Pi.hProcess, ProcessBasicInformation, &ChildBasic,
                                                   sizeof(ChildBasic), NULL)) &&
              ReadProcessMemory(Pi.hProcess, &ChildBasic.PebBaseAddress->ImageBaseAddress, &ChildImage,
                                sizeof(ChildImage), &Read));
        CHECK(CONTEXT_ARG0(&ChildContext) ==
              (ULONG_PTR)ChildImage + RtlImageNtHeader(GetModuleHandleW(NULL))->OptionalHeader.AddressOfEntryPoint);
        CHECK(AssignProcessToJobObject(Job, Pi.hProcess));
        CHECK(ResumeThread(Pi.hThread) != (DWORD)-1);
        CHECK(WaitForSingleObject(Pi.hProcess, 120000) == WAIT_OBJECT_0);
        CHECK(GetExitCodeProcess(Pi.hProcess, &ExitCode) && ExitCode == SANDBOX_CHILD_EXIT_CODE);
        if (ExitCode != SANDBOX_CHILD_EXIT_CODE)
            printf("EMUTEST: sandboxed child exit code 0x%08lx\n", ExitCode);
        CloseHandle(Pi.hThread);
        CloseHandle(Pi.hProcess);
    }

    if (Si.lpAttributeList)
    {
        DeleteProcThreadAttributeList(Si.lpAttributeList);
        HeapFree(GetProcessHeap(), 0, Si.lpAttributeList);
    }
    if (StdOut)
        CloseHandle(StdOut);
    if (Desktop)
        CloseDesktop(Desktop);
    if (LowLabel)
        LocalFree(LowLabel);
    if (DesktopSecurity.lpSecurityDescriptor)
        HeapFree(GetProcessHeap(), 0, DesktopSecurity.lpSecurityDescriptor);
    if (Job)
        CloseHandle(Job);
    if (LowSid)
        FreeSid(LowSid);
    if (Restricted)
        CloseHandle(Restricted);
    if (Groups)
        HeapFree(GetProcessHeap(), 0, Groups);
    if (Token)
        CloseHandle(Token);
    printf("EMUTEST: a restricted, low-integrity child in a job on another desktop starts\n");
}

int
main(
    int ArgumentCount,
    char **Arguments)
{
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(GetModuleHandleW(NULL));
    SYSTEM_INFO System;

    if (wcsrchr(GetCommandLineW(), L' ') && !wcscmp(wcsrchr(GetCommandLineW(), L' ') + 1, L"sandboxchild"))
        return SANDBOX_CHILD_EXIT_CODE;

    if (wcsrchr(GetCommandLineW(), L' ') && !wcscmp(wcsrchr(GetCommandLineW(), L' ') + 1, L"lockdownchild"))
        return LOCKDOWN_CHILD_EXIT_CODE;

    if (wcsrchr(GetCommandLineW(), L' ') && !wcscmp(wcsrchr(GetCommandLineW(), L' ') + 1, L"unhandled"))
    {
        static LONG *volatile Target = NULL;

        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        *Target = 1;
        return 0;
    }

    setvbuf(stdout, NULL, _IONBF, 0);
    if (ArgumentCount == 2 && !strcmp(Arguments[1], "stackprobe"))
    {
        BOOL Ran = TestArm64EcStackProbeExports();
        if (!Ran)
        {
            printf("EMUTEST: stackprobe requires an AMD64 process on an ARM64 host (unsupported environment)\n");
        }
        printf("EMUTEST: END checks=%ld failures=%ld\n", EmuTestChecks, EmuTestFailures);
        return (!Ran || EmuTestFailures) ? 1 : 0;
    }

    GetSystemInfo(&System);
    printf("EMUTEST: hello from a machine %04x image, %u-bit pointers, processor architecture %u\n",
           Headers->FileHeader.Machine,
           (unsigned)(8 * sizeof(PVOID)),
           System.wProcessorArchitecture);
    CHECK(ArgumentCount >= 1 && Arguments[0] != NULL && Arguments[ArgumentCount] == NULL);
    CHECK(System.dwNumberOfProcessors > 0 && System.dwPageSize == 4096);
    CHECK(Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
          System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64);
    CHECK(ProbeStack(16) == 459);

    TestMachines();
    TestArm64EcStackProbeExports();
    TestThreads();
    TestThreadCommit();
    TestCompletionPortHandshake();
    TestFiles();
    TestApcs();
    TestThreadContext();
    TestStructuredExceptions();
    TestDynamicFunctionTables();
    TestSelfModifyingCode();
    TestServiceStubs();
    TestFloatingStateAcrossFault();
    EmuTestCxxExceptions();
    TestMisalignedVectors();
    TestIndirectCalls();
    TestRv64X();
    TestUnhandledException();
    TestWin32kLockdownChild();
    TestSandboxedChild();

    printf("EMUTEST: END checks=%ld failures=%ld\n", EmuTestChecks, EmuTestFailures);
    DbgPrint("EMUTEST: END checks=%ld failures=%ld\n", EmuTestChecks, EmuTestFailures);
    if (EmuTestFailures) return 1;
    if (ArgumentCount == 3 && !strcmp(Arguments[1], "exit")) ExitProcess(strtoul(Arguments[2], NULL, 0));
    return 0;
}
