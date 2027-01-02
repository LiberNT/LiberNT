/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console record of a new VDM process is used only under the lock of the console records
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/basesrv/basesrv.h"

static TEB Teb = { .ClientId = { (HANDLE)0x10, (HANDLE)0x14 } };
#define NtCurrentTeb() (&Teb)

#include "subsystems/win/basesrv/proc.c"
#include "subsystems/win/basesrv/vdm.c"
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <sys/mman.h>

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: %s\n", Case, __LINE__, #e); } } while (0)

#define PAGE 0x10000

static const char *Case = "";
static unsigned Checks, Failures, Enters;
static PVDM_CONSOLE_RECORD Record;
static CSR_PROCESS Parent;
static CSR_THREAD Caller;
static sigjmp_buf Unlocked;

static void Protect(int Access)
{
    if (mprotect(Record, PAGE, Access))
        abort();
}

static void Fault(int Signal, siginfo_t *Info, void *Context)
{
    if ((ULONG_PTR)Info->si_addr - (ULONG_PTR)Record >= PAGE)
        abort();
    siglongjmp(Unlocked, 1);
}

NTSTATUS NTAPI RtlEnterCriticalSection(PRTL_CRITICAL_SECTION Section)
{
    CHECK(Section == &DosCriticalSection);
    CHECK(Section->RecursionCount == 0);
    Section->RecursionCount++;
    Enters++;
    Protect(PROT_READ | PROT_WRITE);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlLeaveCriticalSection(PRTL_CRITICAL_SECTION Section)
{
    CHECK(Section->RecursionCount == 1);
    Section->RecursionCount--;
    Protect(PROT_NONE);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtDuplicateObject(HANDLE SourceProcess, HANDLE Source, HANDLE TargetProcess, PHANDLE Target,
                                 ACCESS_MASK Access, ULONG Attributes, ULONG Options)
{
    *Target = Source;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryInformationThread(HANDLE Thread, THREADINFOCLASS Class, PVOID Data, ULONG Length, PULONG Returned)
{
    THREAD_BASIC_INFORMATION *Info = Data;

    Info->ClientId.UniqueProcess = (HANDLE)0x40;
    Info->ClientId.UniqueThread = (HANDLE)0x44;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryInformationProcess(HANDLE Process, PROCESSINFOCLASS Class, PVOID Data, ULONG Length, PULONG Returned)
{
    ((PROCESS_BASIC_INFORMATION *)Data)->UniqueProcessId = 0x40;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetInformationProcess(HANDLE Process, PROCESSINFOCLASS Class, PVOID Data, ULONG Length)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI CsrCreateProcess(HANDLE Process, HANDLE Thread, PCLIENT_ID ClientId, PCSR_NT_SESSION Session,
                                ULONG Flags, PCLIENT_ID DebugClientId)
{
    CHECK(DosCriticalSection.RecursionCount == 0);
    return STATUS_SUCCESS;
}

static void Run(const char *Name, ULONG BinaryType, ULONG Task, ULONG_PTR Console, NTSTATUS Expected,
                ULONG ProcessId, unsigned Locks)
{
    BASE_API_MESSAGE Message = { 0 };
    PBASE_CREATE_PROCESS Request = &Message.Data.CreateProcessRequest;
    CSR_REPLY_CODE Reply = CsrReplyImmediately;
    NTSTATUS Status;

    Case = Name;
    Enters = 0;
    Protect(PROT_READ | PROT_WRITE);
    Record->ProcessId = 0;
    Protect(PROT_NONE);

    Request->ProcessHandle = (HANDLE)0x100;
    Request->ThreadHandle = (HANDLE)0x200;
    Request->ClientId.UniqueProcess = (HANDLE)0x40;
    Request->ClientId.UniqueThread = (HANDLE)0x44;
    Request->VdmBinaryType = BinaryType;
    Request->VdmTask = Task;
    Request->hVDM = (HANDLE)Console;

    if (sigsetjmp(Unlocked, 1))
    {
        CHECK(!"a console record was used without the lock");
        RtlZeroMemory(&DosCriticalSection, sizeof(DosCriticalSection));
        return;
    }
    Status = BaseSrvCreateProcess((PCSR_API_MESSAGE)&Message, &Reply);

    CHECK(Status == Expected);
    CHECK(Enters == Locks);
    CHECK(DosCriticalSection.RecursionCount == 0);
    Protect(PROT_READ | PROT_WRITE);
    CHECK(Record->ProcessId == ProcessId);
    Protect(PROT_NONE);
}

int main(void)
{
    struct sigaction Action = { .sa_sigaction = Fault, .sa_flags = SA_SIGINFO | SA_NODEFER };

    Record = mmap(NULL, PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Record == MAP_FAILED)
        return 1;
    sigaction(SIGSEGV, &Action, NULL);
    Caller.Process = &Parent;
    Teb.CsrClientThread = &Caller;

    InitializeListHead(&VDMConsoleListHead);
    Record->ConsoleHandle = (HANDLE)0x300;
    Record->SessionId = 7;
    InitializeListHead(&Record->DosListHead);
    InsertTailList(&VDMConsoleListHead, &Record->Entry);

    Run("by console", BINARY_TYPE_DOS, 0, 0x300, STATUS_SUCCESS, 0x40, 1);
    Run("by task", BINARY_TYPE_DOS, 7, 0, STATUS_SUCCESS, 0x40, 1);
    Run("unknown console", BINARY_TYPE_DOS, 0, 0x304, STATUS_NOT_FOUND, 0, 1);
    Run("unknown task", BINARY_TYPE_DOS, 8, 0, STATUS_NOT_FOUND, 0, 1);
    Run("no console", BINARY_TYPE_DOS, 0, 0, STATUS_INVALID_PARAMETER, 0, 1);
    Run("not a VDM", 0, 0, 0x300, STATUS_SUCCESS, 0, 0);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
