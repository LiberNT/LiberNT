# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check who owns the request with which the NFS client tells its daemon to unmount
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define OUT
#define TRUE 1
#define FALSE 0
#define DbgP(...) ((void)0)
#define DbgEn() ((void)0)
#define DbgEx() ((void)0)
#define print_error(...) ((void)0)
#define print_wait_status(...) ((void)0)
#define opcode2string(x) ""
#define STATUS_SUCCESS 0
#define STATUS_USER_APC 0xC0
#define STATUS_ALERTED 0x101
#define STATUS_TIMEOUT 0x102
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NETWORK_UNREACHABLE ((NTSTATUS)0xC000023C)
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define InterlockedIncrement64(p) (++*(p))
#define KeInitializeEvent(...) ((void)0)
#define KeSetEvent(...) ((void)0)
#define ExInitializeFastMutex(m) ((void)0)
#define ExAcquireFastMutex(m) ((void)0)
#define ExReleaseFastMutex(m) ((void)0)
#define SeCaptureSubjectContext(c) ((void)0)
#define SeReleaseSubjectContext(c) ((void)0)
#define RELATIVE(x) (-(x))
#define SECONDS(x) ((long long)(x) * 10000000)
#define UPCALL_TIMEOUT_DEFAULT 50
#define RxAllocatePoolWithTag(t, n, g) Allocate(n)
#define RxFreePool Free
typedef int NTSTATUS, LONG;
typedef unsigned int DWORD, ULONG;
typedef long long LONGLONG;
typedef unsigned char BOOLEAN;
typedef void *HANDLE, *PVOID;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { unsigned short Length; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { void *ClientToken; } SECURITY_CLIENT_CONTEXT, *PSECURITY_CLIENT_CONTEXT;
typedef struct { int Dummy; } SECURITY_SUBJECT_CONTEXT;
typedef struct { ULONG Length; int ImpersonationLevel; BOOLEAN ContextTrackingMode, EffectiveOnly; } SECURITY_QUALITY_OF_SERVICE;
enum { NFS41_SHUTDOWN = 1, NFS41_UNMOUNT, NFS41_CLOSE, NFS41_UNLOCK };
enum { SECURITY_DYNAMIC_TRACKING = 1, SecurityImpersonation, SynchronizationEvent, Executive, KernelMode, UserMode };
typedef struct { LIST_ENTRY head; } nfs41_updowncall_list;
typedef struct _updowncall_entry {
    DWORD version, opcode;
    LONGLONG xid;
    NTSTATUS status;
    int state, lock, cond;
    LIST_ENTRY next;
    BOOLEAN async_op;
    SECURITY_CLIENT_CONTEXT sec_ctx;
    PSECURITY_CLIENT_CONTEXT psec_ctx;
    HANDLE open_state, session;
    PUNICODE_STRING filename;
} nfs41_updowncall_entry;
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static UNICODE_STRING SLASH, EMPTY_STRING;
static nfs41_updowncall_list upcall = {{&upcall.head, &upcall.head}}, downcall = {{&downcall.head, &downcall.head}};
static LONGLONG xid;

static void Broken(const char *What) { printf("  %s\n", What); fflush(stdout); _exit(1); }

/* One request is made in each case; its memory stays, so that its use after the release is seen */
static int NoMemory, NoSecurity, Tokens, Token;
static void *Entry;
static int Live;
static void *Allocate(size_t n) { if (NoMemory) return NULL; Live = 1; return Entry = malloc(n); }
static void Free(void *p)
{
    if (p != Entry || !Live) Broken("memory released that is not owned");
    memset(p, 0xEE, sizeof(nfs41_updowncall_entry));
    Live = 0;
}
static NTSTATUS SeCreateClientSecurityFromSubjectContext(SECURITY_SUBJECT_CONTEXT *s, SECURITY_QUALITY_OF_SERVICE *q, BOOLEAN r, PSECURITY_CLIENT_CONTEXT c)
{
    if (NoSecurity) return STATUS_INSUFFICIENT_RESOURCES;
    Tokens++;
    c->ClientToken = &Token;
    return STATUS_SUCCESS;
}
static void SeDeleteClientSecurity(PSECURITY_CLIENT_CONTEXT c)
{
    if (c->ClientToken != &Token) Broken("security context deleted that does not exist");
    c->ClientToken = NULL;
    Tokens--;
}
static NTSTATUS KeWaitForSingleObject(void *Event, int Reason, int Mode, BOOLEAN Alertable, LARGE_INTEGER *Timeout);
'''

MAIN = r'''
/* The daemon: it takes the request with the rights of the caller, and answers it */
enum { Answer, Nothing, Take } static Daemon;
static NTSTATUS KeWaitForSingleObject(void *Event, int Reason, int Mode, BOOLEAN Alertable, LARGE_INTEGER *Timeout)
{
    nfs41_updowncall_entry *entry = CONTAINING_RECORD(upcall.head.Flink, nfs41_updowncall_entry, next);
    if (Daemon == Nothing) return STATUS_TIMEOUT;
    if (entry->psec_ctx->ClientToken != &Token) Broken("the daemon is given a security context that is gone");
    RemoveEntryList(&entry->next);
    InsertTailList(&downcall.head, &entry->next);
    entry->state = Daemon == Take ? NFS41_WAITING_FOR_DOWNCALL : NFS41_DONE_PROCESSING;
    return Daemon == Take ? STATUS_USER_APC : STATUS_SUCCESS;
}
static NTSTATUS Unmount(void) { return nfs41_unmount(INVALID_HANDLE_VALUE, 1, 50); }
static NTSTATUS Shutdown(void) { return nfs41_shutdown_daemon(1); }

static int Empty(void) { return upcall.head.Flink == &upcall.head && downcall.head.Flink == &downcall.head; }
static int Refused(NTSTATUS (*Ask)(void)) { return Ask() == STATUS_INSUFFICIENT_RESOURCES && !Live && !Tokens && Empty(); }
static int Answered(NTSTATUS (*Ask)(void)) { Daemon = Answer; return Ask() == STATUS_SUCCESS && Entry && !Live && !Tokens && Empty(); }
/* A request that nobody waits for belongs to the queue it is in */
static int Abandoned(NTSTATUS (*Ask)(void), int How, NTSTATUS Status, PLIST_ENTRY Queue)
{
    Daemon = How;
    return Ask() == Status && Live && !Tokens && Queue->Flink == &((nfs41_updowncall_entry *)Entry)->next &&
           ((nfs41_updowncall_entry *)Entry)->state == NFS41_NOT_WAITING;
}
static int Memory(void) { NoMemory = 1; return Refused(Unmount); }
static int Security(void) { NoSecurity = 1; return Refused(Unmount); }
static int Reply(void) { return Answered(Unmount); }
static int Silent(void) { return Abandoned(Unmount, Nothing, STATUS_NETWORK_UNREACHABLE, &upcall.head); }
static int Interrupted(void) { return Abandoned(Unmount, Take, STATUS_USER_APC, &downcall.head); }
static int ShutdownMemory(void) { NoMemory = 1; return Refused(Shutdown); }
static int ShutdownSecurity(void) { NoSecurity = 1; return Refused(Shutdown); }
static int ShutdownReply(void) { return Answered(Shutdown); }
static int ShutdownSilent(void) { return Abandoned(Shutdown, Nothing, STATUS_NETWORK_UNREACHABLE, &upcall.head); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) _exit(Test() ? 0 : 1);
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
int main(void)
{
    Case("unmount without memory", Memory);
    Case("unmount without a security context", Security);
    Case("unmount that is answered", Reply);
    Case("unmount that the daemon never takes", Silent);
    Case("unmount that is interrupted", Interrupted);
    Case("shutdown without memory", ShutdownMemory);
    Case("shutdown without a security context", ShutdownSecurity);
    Case("shutdown that is answered", ShutdownReply);
    Case("shutdown that the daemon never takes", ShutdownSilent);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

source = (options.root / 'drivers/filesystems/nfs/nfs41_driver.c').read_text(errors='replace').replace('\r\n', '\n')


def piece(pattern):
    return re.search(pattern, source, re.M | re.S).group(0)


code = [PREFIX, piece(r'^typedef enum _nfs41_updowncall_state \{.*?^\}[^;]*;\n'),
        piece(r'^#define nfs41_AddEntry\(.*?(?<!\\)\n'), piece(r'^#define nfs41_RemoveEntry\(.*?(?<!\\)\n'),
        *(piece(r'^NTSTATUS ' + name + r'\([^;{]*?\)\s*\{.*?^\}\n') for name in ('nfs41_UpcallCreate', 'nfs41_UpcallWaitForReply', 'nfs41_shutdown_daemon', 'nfs41_unmount')),
        MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    command = [options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)]
    # A pointer that nothing set must not happen to be zero
    pattern = '-ftrivial-auto-var-init=pattern'
    path.write_text('int main(void) { return 0; }\n')
    if not subprocess.run([*command, pattern, '-Werror'], capture_output=True).returncode:
        command.append(pattern)
    path.write_text('\n'.join(code))
    subprocess.run(command, check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
