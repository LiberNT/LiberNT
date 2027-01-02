/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The logon context of a client of the LSA port lives until the port of the client is closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/lsasrv/lsasrv.h"
#undef RtlGetProcessHeap
#define RtlGetProcessHeap() NULL
#include "dll/win32/lsasrv/authport.c"
#include <hostcheck.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define PROCESS_HANDLE ((HANDLE)0x100)
#define PORT_HANDLE ((HANDLE)0x200)
#define CONTEXT_SIZE 4096

typedef struct _STEP
{
    USHORT Type;
    ULONG ApiNumber;
    NTSTATUS Expected;
} STEP;

static const STEP *Script;
static int Position;
static PVOID Context;
static BOOL ContextFreed, PortClosed;
static int ProcessCloses, PortCloses, Calls, StaleCalls, LocalDeletes;

static VOID Fault(int Signal, siginfo_t *Information, PVOID Machine)
{
    ULONG_PTR Offset = (ULONG_PTR)Information->si_addr - (ULONG_PTR)Context;

    fprintf(stderr, Context && Offset < CONTEXT_SIZE ? "FAIL: the freed logon context was used\n" : "FAIL: fault at %p\n",
            Information->si_addr);
    _exit(1);
}

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    Context = mmap(NULL, CONTEXT_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return Context;
}

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block)
{
    HOST_CHECK_MSG(Block == Context && !ContextFreed, "a block was freed twice");
    ContextFreed = TRUE;
    mprotect(Block, CONTEXT_SIZE, PROT_NONE);
    return TRUE;
}

NTSTATUS NTAPI NtOpenProcess(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PCLIENT_ID ClientId)
{
    *Handle = PROCESS_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    if (Handle == PROCESS_HANDLE)
        ProcessCloses++;
    else if (Handle == PORT_HANDLE)
        PortCloses++;
    else
        HOST_CHECK_MSG(FALSE, "an unknown handle was closed: %p", Handle);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtAlpcAcceptConnectPort(PHANDLE PortHandle, HANDLE ConnectionPort, ULONG Flags, POBJECT_ATTRIBUTES Attributes,
                                       PALPC_PORT_ATTRIBUTES PortAttributes, PVOID PortContext, PPORT_MESSAGE Request,
                                       PALPC_MESSAGE_ATTRIBUTES MessageAttributes, BOOLEAN Accept)
{
    HOST_CHECK_MSG(Accept && PortContext == Context, "the client was refused or got another context");
    *PortHandle = PORT_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtAlpcSendWaitReceivePort(HANDLE PortHandle, ULONG Flags, PPORT_MESSAGE SendMessage,
                                         PALPC_MESSAGE_ATTRIBUTES SendAttributes, PPORT_MESSAGE ReceiveMessage,
                                         PSIZE_T BufferLength, PALPC_MESSAGE_ATTRIBUTES ReceiveAttributes,
                                         PLARGE_INTEGER Timeout)
{
    PLSA_API_MSG Message = (PLSA_API_MSG)ReceiveMessage;
    const STEP *Step = &Script[Position];

    if (SendMessage)
    {
        const STEP *Answered = &Script[Position - 1];

        HOST_CHECK_MSG(((PLSA_API_MSG)SendMessage)->Status == Answered->Expected, "message %d: request %u got 0x%x",
                       Position - 1, (unsigned)Answered->ApiNumber, (unsigned)((PLSA_API_MSG)SendMessage)->Status);
    }
    if (!ReceiveMessage)
        return STATUS_SUCCESS;
    HOST_CHECK_MSG(PortClosed || !PortCloses, "message %d: the port was closed before that of the client", Position - 1);
    if (!Step->Type)
        return STATUS_PORT_CLOSED;

    RtlZeroMemory(Message, sizeof(*Message));
    Message->h.u2.s2.Type = Step->Type;
    if (Step->Type == LPC_CONNECTION_REQUEST)
    {
        Message->ConnectInfo.CreateContext = TRUE;
        Message->ConnectInfo.TrustedCaller = NO;
    }
    else
    {
        Message->ApiNumber = Step->ApiNumber;
        ReceiveAttributes->ValidAttributes = ALPC_MESSAGE_CONTEXT_ATTRIBUTE;
        ((PALPC_CONTEXT_ATTR)(ReceiveAttributes + 1))->PortContext = Context;
    }
    PortClosed = Step->Type == LPC_PORT_CLOSED;
    Position++;
    return STATUS_SUCCESS;
}

VOID LsapLockLogonSessions(VOID) { }
VOID LsapUnlockLogonSessions(VOID) { }

static NTSTATUS Called(PLSAP_LOGON_CONTEXT LogonContext)
{
    Calls++;
    if (LogonContext && LogonContext->ClientProcessHandle != PROCESS_HANDLE)
        StaleCalls++;
    return STATUS_SUCCESS;
}

NTSTATUS LsapCallAuthenticationPackage(PLSA_API_MSG Message, PLSAP_LOGON_CONTEXT LogonContext) { return Called(LogonContext); }
NTSTATUS LsapLogonUser(PLSA_API_MSG Message, PLSAP_LOGON_CONTEXT LogonContext) { return Called(LogonContext); }
NTSTATUS LsapLocalCall(PLSA_API_MSG Message, PLSAP_LOGON_CONTEXT LogonContext) { return Called(LogonContext); }
NTSTATUS LsapSspiNetworkLogon(PLSA_API_MSG Message, PLSAP_LOGON_CONTEXT LogonContext) { return Called(LogonContext); }
NTSTATUS LsapLookupAuthenticationPackage(PLSA_API_MSG Message, PLSAP_LOGON_CONTEXT LogonContext) { return Called(LogonContext); }

VOID LsapDeleteLocalCalls(PLSAP_LOGON_CONTEXT LogonContext)
{
    HOST_CHECK_MSG(LogonContext == Context && !ContextFreed, "the local calls of a freed context were deleted");
    LocalDeletes++;
}

static VOID RunScript(const STEP *Steps, int ExpectedCalls)
{
    Script = Steps;
    InitializeListHead(&LsapLogonContextList);
    AuthPortThreadRoutine(NULL);
    HOST_CHECK_MSG(ContextFreed && IsListEmpty(&LsapLogonContextList), "the context was not freed with the port of the client");
    HOST_CHECK_MSG(ProcessCloses == 1 && PortCloses == 1, "the process handle was closed %d times, the port %d times",
                   ProcessCloses, PortCloses);
    HOST_CHECK_MSG(LocalDeletes == 1, "the local calls were deleted %d times", LocalDeletes);
    HOST_CHECK_MSG(Calls == ExpectedCalls && !StaleCalls, "%d requests were carried out, %d without a process", Calls, StaleCalls);
}

#define REQUEST(Api, Status) { LPC_REQUEST, LSASS_REQUEST_ ## Api, Status }

static const STEP Plain[] =
{
    { LPC_CONNECTION_REQUEST }, REQUEST(LOGON_USER, STATUS_SUCCESS), REQUEST(DEREGISTER_LOGON_PROCESS, STATUS_SUCCESS),
    { LPC_PORT_CLOSED }, { 0 }
};
static const STEP Twice[] =
{
    { LPC_CONNECTION_REQUEST }, REQUEST(DEREGISTER_LOGON_PROCESS, STATUS_SUCCESS),
    REQUEST(DEREGISTER_LOGON_PROCESS, STATUS_SUCCESS), { LPC_PORT_CLOSED }, { 0 }
};
static const STEP Late[] =
{
    { LPC_CONNECTION_REQUEST }, REQUEST(DEREGISTER_LOGON_PROCESS, STATUS_SUCCESS),
    REQUEST(LOGON_USER, STATUS_ACCESS_DENIED), REQUEST(CALL_AUTHENTICATION_PACKAGE, STATUS_ACCESS_DENIED),
    REQUEST(SSPI_NETWORK_LOGON, STATUS_ACCESS_DENIED), REQUEST(LOCAL_CALL, STATUS_ACCESS_DENIED),
    REQUEST(LOOKUP_AUTHENTICATION_PACKAGE, STATUS_SUCCESS),
    { LPC_PORT_CLOSED }, { 0 }
};
static const STEP NoDeregister[] =
{
    { LPC_CONNECTION_REQUEST }, REQUEST(LOGON_USER, STATUS_SUCCESS), { LPC_PORT_CLOSED }, { 0 }
};

static const struct
{
    const char *Name;
    const STEP *Steps;
    int Calls;
} Tests[] =
{
    { "deregister once", Plain, 1 },
    { "deregister twice", Twice, 0 },
    { "requests after deregistering", Late, 1 },
    { "close without deregistering", NoDeregister, 1 },
};

int main(void)
{
    int Failed = 0, Status, i;
    pid_t Child;

    for (i = 0; i < (int)(sizeof(Tests) / sizeof(Tests[0])); i++)
    {
        fflush(NULL);
        Child = fork();
        if (!Child)
        {
            struct sigaction Action = { .sa_sigaction = Fault, .sa_flags = SA_SIGINFO };

            sigaction(SIGSEGV, &Action, NULL);
            RunScript(Tests[i].Steps, Tests[i].Calls);
            Status = HOST_CHECK_DONE();
            fflush(NULL);
            _exit(Status);
        }
        if (Child < 0 || waitpid(Child, &Status, 0) != Child || !WIFEXITED(Status) || WEXITSTATUS(Status))
        {
            printf("FAILED: %s\n", Tests[i].Name);
            Failed++;
        }
    }
    printf("logon context: %d of %d cases failed\n", Failed, i);
    return Failed != 0;
}
