/*
 * PROJECT:         ReactOS API Tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test for the NtProtectVirtualMemory API
 * PROGRAMMERS:     Jérôme Gardou <jerome.gardou@reactos.org>
 *                  Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"

static
void
TestReadWrite(void)
{
    ULONG* allocationStart = NULL;
    NTSTATUS status;
    SIZE_T allocationSize;
    ULONG oldProtection;

    /* Reserve a page */
    allocationSize = PAGE_SIZE;
    status = NtAllocateVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        0,
        &allocationSize,
        MEM_RESERVE,
        PAGE_NOACCESS);
    ok(NT_SUCCESS(status), "Reserving memory failed\n");

    /* Commit the page (RW) */
    status = NtAllocateVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        0,
        &allocationSize,
        MEM_COMMIT,
        PAGE_READWRITE);
    ok(NT_SUCCESS(status), "Commiting memory failed\n");

    /* Try writing it */
    StartSeh()
    {
        *allocationStart = 0xFF;
    } EndSeh(STATUS_SUCCESS);

    /* Try reading it */
    StartSeh()
    {
        ok(*allocationStart == 0xFF, "Memory was not written\n");
    } EndSeh(STATUS_SUCCESS);

    /* Set it as read only */
    status = NtProtectVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        &allocationSize,
        PAGE_READONLY,
        &oldProtection);
    ok(NT_SUCCESS(status), "NtProtectVirtualMemory failed.\n");
    ok(oldProtection == PAGE_READWRITE, "Expected PAGE_READWRITE, got %08lx.\n", oldProtection);

    /* Try writing it */
    StartSeh()
    {
        *allocationStart = 0xAA;
    } EndSeh(STATUS_ACCESS_VIOLATION);

    /* Try reading it */
    StartSeh()
    {
        ok(*allocationStart == 0xFF, "read-only memory were changed.\n");
    } EndSeh(STATUS_SUCCESS);

    /* Set it as no access */
    status = NtProtectVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        &allocationSize,
        PAGE_NOACCESS,
        &oldProtection);
    ok(NT_SUCCESS(status), "NtProtectVirtualMemory failed.\n");
    ok(oldProtection == PAGE_READONLY, "Expected PAGE_READONLY, got %08lx.\n", oldProtection);

    /* Try writing it */
    StartSeh()
    {
        *allocationStart = 0xAA;
    } EndSeh(STATUS_ACCESS_VIOLATION);

    /* Try reading it */
    StartSeh()
    {
        ok(*allocationStart == 0, "Test should not go as far as this.\n");
    } EndSeh(STATUS_ACCESS_VIOLATION);

    /* Set it as readable again */
    status = NtProtectVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        &allocationSize,
        PAGE_READONLY,
        &oldProtection);
    ok(NT_SUCCESS(status), "NtProtectVirtualMemory failed.\n");
    ok(oldProtection == PAGE_NOACCESS, "Expected PAGE_READONLY, got %08lx.\n", oldProtection);

    /* Try writing it */
    StartSeh()
    {
        *allocationStart = 0xAA;
    } EndSeh(STATUS_ACCESS_VIOLATION);

    /* Try reading it */
    StartSeh()
    {
        ok(*allocationStart == 0xFF, "Memory content was not preserved.\n");
    } EndSeh(STATUS_SUCCESS);

    /* Free memory */
    status = NtFreeVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        &allocationSize,
        MEM_RELEASE);
    ok(NT_SUCCESS(status), "Failed freeing memory.\n");
}

/* Regression test for CORE-13311 */
static
void
TestFreeNoAccess(void)
{
    PVOID Mem;
    SIZE_T Size;
    NTSTATUS Status;
    ULONG Iteration, PageNumber;
    PUCHAR Page;
    ULONG OldProtection;

    for (Iteration = 0; Iteration < 1000; Iteration++)
    {
        Mem = NULL;
        Size = 16 * PAGE_SIZE;
        Status = NtAllocateVirtualMemory(NtCurrentProcess(),
                                         &Mem,
                                         0,
                                         &Size,
                                         MEM_COMMIT,
                                         PAGE_READWRITE);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
        {
            break;
        }

        for (PageNumber = 0; PageNumber < 16; PageNumber++)
        {
            Page = Mem;
            Page += PageNumber * PAGE_SIZE;
            ok(*Page == 0,
               "[%lu, %lu] Got non-zero memory. %x at %p\n",
               Iteration, PageNumber, *Page, Page);
            *Page = 123;
        }

        Status = NtProtectVirtualMemory(NtCurrentProcess(),
                                        &Mem,
                                        &Size,
                                        PAGE_NOACCESS,
                                        &OldProtection);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok_hex(OldProtection, PAGE_READWRITE);

        Size = 0;
        Status = NtFreeVirtualMemory(NtCurrentProcess(),
                                     &Mem,
                                     &Size,
                                     MEM_RELEASE);
        ok_ntstatus(Status, STATUS_SUCCESS);
    }
}

#define REVOKE_PAGES 16
#define REVOKE_ROUNDS 200
#define REVOKE_STEP_TIMEOUT 10000
#define REVOKE_MAX_PROCESSORS 64

typedef struct _REVOKE_SNAPSHOT
{
    SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Processor[REVOKE_MAX_PROCESSORS];
    ULONG PageFaults;
} REVOKE_SNAPSHOT, *PREVOKE_SNAPSHOT;

typedef struct _REVOKE_CONTEXT
{
    volatile UCHAR *Region;
    HANDLE Request;
    HANDLE Reply;
    HANDLE ProtectRequest;
    HANDLE ProtectReply;
    DWORD WorkerId;
    DWORD ProtectorId;
    ULONG Processors;
    volatile LONG Command;
    volatile LONG Written;
    volatile LONG Faulted;
    volatile DWORD Protection;
    volatile BOOL Protected;
    volatile DWORD ProtectError;
    REVOKE_SNAPSHOT Before;
    REVOKE_SNAPSHOT After;
} REVOKE_CONTEXT, *PREVOKE_CONTEXT;

/* FIXME: clang -O1 -fasync-exceptions keeps a caller's loop counter in a volatile register across an inlined faulting store, so the write stays in its own frame */
static
DECLSPEC_NOINLINE
BOOLEAN
TryWrite(
    _In_ volatile UCHAR *Address)
{
    BOOLEAN Faulted = FALSE;

    _SEH2_TRY
    {
        *Address = 1;
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == STATUS_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                      : EXCEPTION_CONTINUE_SEARCH)
    {
        Faulted = TRUE;
    }
    _SEH2_END;
    return Faulted;
}

static
DWORD
WINAPI
RevokeWorker(
    _In_ PVOID Parameter)
{
    PREVOKE_CONTEXT Context = Parameter;
    ULONG Page;

    for (;;)
    {
        WaitForSingleObject(Context->Request, INFINITE);
        if (Context->Command == 0)
            break;
        for (Page = 0; Page < REVOKE_PAGES; Page++)
        {
            if (TryWrite(Context->Region + Page * PAGE_SIZE))
                InterlockedIncrement(&Context->Faulted);
            else
                InterlockedIncrement(&Context->Written);
        }
        SetEvent(Context->Reply);
    }
    return 0;
}

static
DWORD
WINAPI
RevokeProtector(
    _In_ PVOID Parameter)
{
    PREVOKE_CONTEXT Context = Parameter;
    DWORD Old;

    for (;;)
    {
        WaitForSingleObject(Context->ProtectRequest, INFINITE);
        if (Context->Protection == 0)
            break;
        Context->Protected = VirtualProtect((PVOID)Context->Region, REVOKE_PAGES * PAGE_SIZE, Context->Protection, &Old);
        Context->ProtectError = Context->Protected ? ERROR_SUCCESS : GetLastError();
        SetEvent(Context->ProtectReply);
    }
    return 0;
}

static
VOID
TakeSnapshot(
    _In_ PREVOKE_CONTEXT Context,
    _Out_ PREVOKE_SNAPSHOT Snapshot)
{
    VM_COUNTERS Counters;
    NTSTATUS Status;

    RtlZeroMemory(Snapshot, sizeof(*Snapshot));
    Status = NtQuerySystemInformation(SystemProcessorPerformanceInformation,
                                      Snapshot->Processor,
                                      Context->Processors * sizeof(Snapshot->Processor[0]),
                                      NULL);
    if (!NT_SUCCESS(Status))
        RtlZeroMemory(Snapshot->Processor, sizeof(Snapshot->Processor));
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessVmCounters, &Counters, sizeof(Counters), NULL);
    if (NT_SUCCESS(Status))
        Snapshot->PageFaults = Counters.PageFaultCount;
}

static
VOID
TraceRunnableThreads(
    _In_ PREVOKE_CONTEXT Context)
{
    PSYSTEM_PROCESS_INFORMATION Process;
    PSYSTEM_THREAD_INFORMATION Thread;
    THREAD_BASIC_INFORMATION Basic;
    PVOID Buffer = NULL;
    ULONG Size = 0x40000, Index;
    NTSTATUS Status = STATUS_INFO_LENGTH_MISMATCH;
    HANDLE Handle;
    DWORD Tid;

    while (Status == STATUS_INFO_LENGTH_MISMATCH && Size <= 0x1000000)
    {
        Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
        if (Buffer == NULL)
            return;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL);
        if (Status == STATUS_INFO_LENGTH_MISMATCH)
        {
            HeapFree(GetProcessHeap(), 0, Buffer);
            Buffer = NULL;
            Size *= 2;
        }
    }
    if (!NT_SUCCESS(Status))
    {
        trace("SystemProcessInformation failed: 0x%08lx\n", Status);
        if (Buffer != NULL)
            HeapFree(GetProcessHeap(), 0, Buffer);
        return;
    }

    Process = Buffer;
    for (;;)
    {
        Thread = (PSYSTEM_THREAD_INFORMATION)(Process + 1);
        for (Index = 0; Index < Process->NumberOfThreads; Index++, Thread++)
        {
            Tid = (DWORD)(ULONG_PTR)Thread->ClientId.UniqueThread;
            if (Thread->ThreadState != Ready && Thread->ThreadState != Running &&
                Thread->ThreadState != Standby && Thread->ThreadState != DeferredReady &&
                Tid != Context->WorkerId && Tid != Context->ProtectorId && Tid != GetCurrentThreadId())
            {
                continue;
            }
            Basic.AffinityMask = 0;
            Handle = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, Tid);
            if (Handle != NULL)
            {
                if (!NT_SUCCESS(NtQueryInformationThread(Handle, ThreadBasicInformation, &Basic, sizeof(Basic), NULL)))
                    Basic.AffinityMask = 0;
                CloseHandle(Handle);
            }
            trace("%s %.*ls pid %lu tid %lu state %lu prio %ld base %ld wait %lu affinity 0x%Ix kernel %I64u ms user %I64u ms switches %lu start %p\n",
                  Tid == Context->WorkerId ? "writer" : Tid == Context->ProtectorId ? "protector" :
                  Tid == GetCurrentThreadId() ? "main" : "runnable",
                  Process->ImageName.Buffer != NULL ? (int)(Process->ImageName.Length / sizeof(WCHAR)) : 4,
                  Process->ImageName.Buffer != NULL ? Process->ImageName.Buffer : L"Idle",
                  (ULONG)(ULONG_PTR)Process->UniqueProcessId, Tid, Thread->ThreadState, Thread->Priority,
                  Thread->BasePriority, Thread->WaitReason, (size_t)Basic.AffinityMask,
                  Thread->KernelTime.QuadPart / 10000, Thread->UserTime.QuadPart / 10000,
                  Thread->ContextSwitches, Thread->StartAddress);
        }
        if (Process->NextEntryOffset == 0)
            break;
        Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset);
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
}

static
VOID
TraceStall(
    _In_ PREVOKE_CONTEXT Context)
{
    PSYSTEM_PROCESSOR_PERFORMANCE_INFORMATION Before, After;
    ULONG Cpu;

    TakeSnapshot(Context, &Context->After);
    for (Cpu = 0; Cpu < 2; Cpu++)
    {
        Before = &Context->Before.Processor[Cpu];
        After = &Context->After.Processor[Cpu];
        trace("CPU%lu during the step: idle %I64u ms busy kernel %I64u ms user %I64u ms dpc %I64u ms interrupt %I64u ms, %lu interrupts\n",
              Cpu, (After->IdleTime.QuadPart - Before->IdleTime.QuadPart) / 10000,
              ((After->KernelTime.QuadPart - Before->KernelTime.QuadPart) -
               (After->IdleTime.QuadPart - Before->IdleTime.QuadPart)) / 10000,
              (After->UserTime.QuadPart - Before->UserTime.QuadPart) / 10000,
              (After->DpcTime.QuadPart - Before->DpcTime.QuadPart) / 10000,
              (After->InterruptTime.QuadPart - Before->InterruptTime.QuadPart) / 10000,
              After->InterruptCount - Before->InterruptCount);
    }
    trace("Page faults during the step: %lu; writer wrote %ld and faulted on %ld of %u pages\n",
          Context->After.PageFaults - Context->Before.PageFaults, Context->Written, Context->Faulted, REVOKE_PAGES);
    TraceRunnableThreads(Context);
}

static
BOOLEAN
RunStep(
    _Inout_ PREVOKE_CONTEXT Context,
    _In_ HANDLE Start,
    _In_ HANDLE Done,
    _In_ PCSTR Step,
    _In_ ULONG Round)
{
    DWORD Result;

    TakeSnapshot(Context, &Context->Before);
    SetEvent(Start);
    Result = WaitForSingleObject(Done, REVOKE_STEP_TIMEOUT);
    if (Result == WAIT_OBJECT_0)
        return TRUE;
    ok(0, "Round %lu: %s did not finish within %u ms (wait result %lu)\n", Round, Step, REVOKE_STEP_TIMEOUT, Result);
    TraceStall(Context);
    return FALSE;
}

static
BOOLEAN
RunWorker(
    _Inout_ PREVOKE_CONTEXT Context,
    _In_ ULONG Round,
    _Out_ PLONG Written,
    _Out_ PLONG Faulted)
{
    Context->Written = 0;
    Context->Faulted = 0;
    Context->Command = 1;
    if (!RunStep(Context, Context->Request, Context->Reply, "the writer on CPU1", Round))
        return FALSE;
    *Written = Context->Written;
    *Faulted = Context->Faulted;
    return TRUE;
}

static
BOOLEAN
RunProtect(
    _Inout_ PREVOKE_CONTEXT Context,
    _In_ ULONG Round,
    _In_ DWORD Protection)
{
    Context->Protection = Protection;
    if (!RunStep(Context, Context->ProtectRequest, Context->ProtectReply,
                 Protection == PAGE_READWRITE ? "VirtualProtect(PAGE_READWRITE) on CPU0" : "VirtualProtect(PAGE_READONLY) on CPU0",
                 Round))
    {
        return FALSE;
    }
    ok(Context->Protected, "Round %lu: VirtualProtect(0x%lx) failed: %lu\n", Round, Protection, Context->ProtectError);
    return TRUE;
}

/*
 * Once write access is revoked, no processor may keep writing through a translation it cached
 * while the pages were writable, whether or not the pages were touched since the last change.
 */
static
VOID
TestRevokeAcrossThreads(VOID)
{
    PREVOKE_CONTEXT Context;
    SYSTEM_INFO Info;
    HANDLE Threads[2];
    ULONG Round;
    LONG Written, Faulted;
    LONG LateWrites = 0, MissedWrites = 0;
    BOOLEAN Stalled = FALSE;
    DWORD Result;

    GetSystemInfo(&Info);
    if (Info.dwNumberOfProcessors < 2)
    {
        skip("Revoking write access across processors needs two processors\n");
        return;
    }

    Context = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Context));
    ok(Context != NULL, "HeapAlloc failed\n");
    if (Context == NULL)
        return;
    Context->Processors = min(Info.dwNumberOfProcessors, REVOKE_MAX_PROCESSORS);
    Context->Region = VirtualAlloc(NULL, REVOKE_PAGES * PAGE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Context->Request = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context->Reply = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context->ProtectRequest = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context->ProtectReply = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Context->Region != NULL && Context->Request != NULL && Context->Reply != NULL &&
       Context->ProtectRequest != NULL && Context->ProtectReply != NULL, "Setup failed: %lu\n", GetLastError());
    if (Context->Region == NULL || Context->Request == NULL || Context->Reply == NULL ||
        Context->ProtectRequest == NULL || Context->ProtectReply == NULL)
    {
        return;
    }
    Threads[0] = CreateThread(NULL, 0, RevokeWorker, Context, CREATE_SUSPENDED, &Context->WorkerId);
    ok(Threads[0] != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Threads[0] == NULL)
        return;
    Threads[1] = CreateThread(NULL, 0, RevokeProtector, Context, CREATE_SUSPENDED, &Context->ProtectorId);
    ok(Threads[1] != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Threads[1] == NULL)
    {
        TerminateThread(Threads[0], 1);
        return;
    }
    SetThreadAffinityMask(Threads[1], 1);
    SetThreadAffinityMask(Threads[0], 2);
    ResumeThread(Threads[0]);
    ResumeThread(Threads[1]);

    for (Round = 0; Round < REVOKE_ROUNDS; Round++)
    {
        if (!RunProtect(Context, Round, PAGE_READWRITE))
        {
            Stalled = TRUE;
            break;
        }
        if (Round & 1)
        {
            if (!RunWorker(Context, Round, &Written, &Faulted))
            {
                Stalled = TRUE;
                break;
            }
            MissedWrites += Faulted;
        }
        if (!RunProtect(Context, Round, PAGE_READONLY) ||
            !RunWorker(Context, Round, &Written, &Faulted))
        {
            Stalled = TRUE;
            break;
        }
        LateWrites += Written;
    }
    ok(LateWrites == 0, "%ld writes went through after write access was revoked\n", LateWrites);
    ok(MissedWrites == 0, "%ld writes faulted while the pages were writable\n", MissedWrites);
    /* FIXME: a stalled helper keeps the context, the region and its handles; they are left to process exit */
    if (Stalled)
        return;

    Context->Command = 0;
    SetEvent(Context->Request);
    Context->Protection = 0;
    SetEvent(Context->ProtectRequest);
    Result = WaitForMultipleObjects(2, Threads, TRUE, REVOKE_STEP_TIMEOUT);
    ok(Result == WAIT_OBJECT_0, "The writer and the protector did not exit: %lu\n", Result);
    if (Result != WAIT_OBJECT_0)
        return;
    CloseHandle(Threads[0]);
    CloseHandle(Threads[1]);
    CloseHandle(Context->Request);
    CloseHandle(Context->Reply);
    CloseHandle(Context->ProtectRequest);
    CloseHandle(Context->ProtectReply);
    VirtualFree((PVOID)Context->Region, 0, MEM_RELEASE);
    HeapFree(GetProcessHeap(), 0, Context);
}

START_TEST(NtProtectVirtualMemory)
{
    TestReadWrite();
    TestFreeNoAccess();
    TestRevokeAcrossThreads();
}
