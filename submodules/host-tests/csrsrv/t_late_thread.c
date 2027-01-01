/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process that csrss has given up takes no thread that is announced late
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/csr/csrsrv/srv.h"

static TEB Teb = { .ClientId = { (HANDLE)0x10, (HANDLE)0x14 } };
#define NtCurrentTeb() (&Teb)

#include "subsystems/csr/csrsrv/thredsup.c"
#include "subsystems/csr/csrsrv/procsup.c"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: %s\n", Case, __LINE__, #e); } } while (0)

#define PROCESS_HANDLE ((HANDLE)0x100)
#define FIRST_HANDLE   ((HANDLE)0x201)
#define SECOND_HANDLE  ((HANDLE)0x202)

static const char *Case = "";
static unsigned Checks, Failures, Allocations, ProcessCloses, ThreadCloses;
static ULONG SecondTerminated;

HANDLE CsrHeap;
RTL_CRITICAL_SECTION CsrWaitListsLock;
PCSR_SERVER_DLL CsrLoadedServerDll[CSR_SERVER_DLL_MAX];
ULONG CsrTotalPerProcessDataLength;

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    Allocations++;
    return calloc(1, Size);
}

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Memory)
{
    CHECK(Allocations != 0);
    Allocations--;
    free(Memory);
    return TRUE;
}

NTSTATUS NTAPI RtlEnterCriticalSection(PRTL_CRITICAL_SECTION Section)
{
    Section->RecursionCount++;
    Section->OwningThread = NtCurrentTeb()->ClientId.UniqueThread;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlLeaveCriticalSection(PRTL_CRITICAL_SECTION Section)
{
    CHECK(Section->RecursionCount > 0);
    if (--Section->RecursionCount == 0)
        Section->OwningThread = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryObject(HANDLE Handle, OBJECT_INFORMATION_CLASS Class, PVOID Data, ULONG Length, PULONG Returned)
{
    memset(Data, 0, Length);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetInformationObject(HANDLE Handle, OBJECT_INFORMATION_CLASS Class, PVOID Data, ULONG Length)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryInformationThread(HANDLE Thread, THREADINFOCLASS Class, PVOID Data, ULONG Length, PULONG Returned)
{
    memset(Data, 0, Length);
    if (Class == ThreadIsTerminated)
        *(PULONG)Data = Thread == SECOND_HANDLE ? SecondTerminated : FALSE;
    else
        CHECK(Class == ThreadTimes);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    if (Handle == PROCESS_HANDLE)
        ProcessCloses++;
    else
        ThreadCloses++;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI CsrNotifyWaitBlock(PCSR_WAIT_BLOCK Block, PLIST_ENTRY List, PVOID Argument1, PVOID Argument2, ULONG Flags,
                                 BOOLEAN DereferenceThread)
{
    abort();
}

static NTSTATUS Announce(PCSR_PROCESS Process, ULONG_PTR Id, HANDLE Handle)
{
    CLIENT_ID ClientId = { Process->ClientId.UniqueProcess, (HANDLE)Id };
    NTSTATUS Status = CsrCreateThread(Process, Handle, &ClientId, FALSE);

    if (!NT_SUCCESS(Status))
        NtClose(Handle);
    return Status;
}

static void Run(const char *Name, BOOLEAN GivenUp, BOOLEAN Terminated, NTSTATUS Expected)
{
    PCSR_PROCESS Process;
    PCSR_THREAD Worker;
    CLIENT_ID First = { (HANDLE)0x40, (HANDLE)0x44 }, Second = { (HANDLE)0x40, (HANDLE)0x48 };

    Case = Name;
    ProcessCloses = ThreadCloses = 0;
    SecondTerminated = Terminated;

    CsrAcquireProcessLock();
    Process = CsrAllocateProcess();
    Process->ClientId = First;
    Process->ProcessHandle = PROCESS_HANDLE;
    CsrInsertProcess(NULL, Process);
    CsrReleaseProcessLock();
    CHECK(Announce(Process, 0x44, FIRST_HANDLE) == STATUS_SUCCESS);

    CsrAcquireProcessLock();
    Worker = CsrLocateThreadByClientId(NULL, &First);
    CHECK(Worker != NULL);
    CsrLockedReferenceThread(Worker);
    CsrReleaseProcessLock();

    if (GivenUp)
        CHECK(CsrDestroyProcess(&First, 0) == STATUS_SUCCESS);
    CHECK(ProcessCloses == 0);

    CHECK(Announce(Process, 0x48, SECOND_HANDLE) == Expected);
    CHECK((CsrLocateThreadByClientId(NULL, &Second) != NULL) == NT_SUCCESS(Expected));
    CHECK(Process->ThreadCount == (NT_SUCCESS(Expected) ? 2 : 1));

    CsrDereferenceThread(Worker);
    if (!GivenUp)
        CHECK(CsrDestroyProcess(&First, 0) == STATUS_SUCCESS);

    CHECK(ProcessCloses == 1);
    CHECK(ThreadCloses == 2);
    CHECK(Allocations == 0);
    CHECK(CsrProcessLock.RecursionCount == 0);
    CHECK(CsrRootProcess->ListLink.Flink == &CsrRootProcess->ListLink);
}

int main(void)
{
    static CSR_PROCESS Root;
    unsigned i;

    CsrRootProcess = &Root;
    InitializeListHead(&Root.ListLink);
    for (i = 0; i < NUMBER_THREAD_HASH_BUCKETS; i++)
        InitializeListHead(&CsrThreadHashTable[i]);

    Run("running process", FALSE, FALSE, STATUS_SUCCESS);
    Run("ended thread", FALSE, TRUE, STATUS_THREAD_IS_TERMINATING);
    Run("given up, ended thread", TRUE, TRUE, STATUS_THREAD_IS_TERMINATING);
    Run("given up, thread not ended yet", TRUE, FALSE, STATUS_PROCESS_IS_TERMINATING);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
