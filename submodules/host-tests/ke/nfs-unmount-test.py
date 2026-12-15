# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check who owns the requests that the NFS client makes with a security context of their own
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
static int Interrupted(void) { return errno == EINTR; }
#undef errno
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define OUT
#define VOID void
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
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NETWORK_UNREACHABLE ((NTSTATUS)0xC000023C)
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define InterlockedIncrement64(p) (++*(p))
#define KeInitializeEvent(...) ((void)0)
#define KeSetEvent(e, i, w) Signal(e)
#define ExInitializeFastMutex(m) ((void)0)
#define ExAcquireFastMutex(m) ((void)0)
#define ExReleaseFastMutex(m) Released()
#define SeStopImpersonatingClient() ((void)0)
#define MmUnmapLockedPages(...) ((void)0)
#define IoFreeMdl(...) ((void)0)
#define RxLowIoCompletion(...) ((void)0)
#define map_readwrite_errors(x) (x)
#define map_mount_errors(x) ((NTSTATUS)(x))
#define print_hexbuf(...) ((void)0)
#define SeCaptureSubjectContext(c) ((void)0)
#define SeReleaseSubjectContext(c) ((void)0)
#define RELATIVE(x) (-(x))
#define SECONDS(x) ((long long)(x) * 10000000)
#define UPCALL_TIMEOUT_DEFAULT 50
#define RxAllocatePoolWithTag(t, n, g) Allocate##g(n)
#define RxFreePool Free
typedef int NTSTATUS, LONG;
typedef unsigned int DWORD, ULONG;
typedef long long LONGLONG;
typedef unsigned char BOOLEAN;
typedef void *HANDLE, *PVOID, *PFILE_FS_ATTRIBUTE_INFORMATION;
typedef HANDLE *PHANDLE;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { unsigned short Length; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { void *ClientToken; } SECURITY_CLIENT_CONTEXT, *PSECURITY_CLIENT_CONTEXT;
typedef struct { UNICODE_STRING SrvName, MntPt; DWORD ReadSize, WriteSize, timeout; } NFS41_MOUNT_CONFIG, *PNFS41_MOUNT_CONFIG;
typedef struct { struct { struct { ULONG InputBufferLength; PVOID pInputBuffer; } IoCtl; } ParamsFor; } LOWIO_CONTEXT, *PLOWIO_CONTEXT;
typedef struct { LOWIO_CONTEXT LowIoContext; NTSTATUS StoredStatus; ULONG InformationToReturn; } RX_CONTEXT, *PRX_CONTEXT;
typedef struct { int Dummy; } SECURITY_SUBJECT_CONTEXT;
typedef struct { ULONG Length; int ImpersonationLevel; BOOLEAN ContextTrackingMode, EffectiveOnly; } SECURITY_QUALITY_OF_SERVICE;
enum { NFS41_SHUTDOWN = 1, NFS41_MOUNT, NFS41_UNMOUNT, NFS41_CLOSE, NFS41_UNLOCK, NFS41_WRITE, NFS41_READ, NFS41_OPEN, NFS41_DIR_QUERY,
       NFS41_FILE_QUERY, NFS41_EA_GET, NFS41_SYMLINK, NFS41_VOLUME_QUERY, NFS41_ACL_QUERY, NFS41_FILE_SET, NFS41_EA_SET, NFS41_ACL_SET };
enum { SECURITY_DYNAMIC_TRACKING = 1, SecurityImpersonation, SynchronizationEvent, Executive, KernelMode, UserMode };
typedef struct { LIST_ENTRY head; } nfs41_updowncall_list;
typedef struct _updowncall_entry {
    DWORD version, opcode, errno;
    LONGLONG xid;
    NTSTATUS status;
    int state, lock, cond;
    LIST_ENTRY next;
    BOOLEAN async_op;
    SECURITY_CLIENT_CONTEXT sec_ctx;
    PSECURITY_CLIENT_CONTEXT psec_ctx;
    HANDLE open_state, session;
    PUNICODE_STRING filename;
    PVOID buf;
    ULONG buf_len;
    LONGLONG ChangeTime;
    union {
        struct { PUNICODE_STRING srv_name, root; PVOID FsAttrs; DWORD sec_flavor, rsize, wsize, lease_time; } Mount;
        struct { PVOID MdlAddress; PRX_CONTEXT rxcontext; } ReadWrite;
        struct { PVOID EaMdl, EaBuffer; } Open;
        struct { PVOID mdl, mdl_buf; } QueryFile;
    } u;
} nfs41_updowncall_entry;
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static UNICODE_STRING SLASH, EMPTY_STRING;
static nfs41_updowncall_list upcall = {{&upcall.head, &upcall.head}}, downcall = {{&downcall.head, &downcall.head}};
static LONGLONG xid;

static void Broken(const char *What) { printf("  %s\n", What); fflush(stdout); _exit(1); }

/* One request is made in each case; its memory stays, so that its use after the release is seen */
static int NoMemory, NoSecurity, Tokens, Token;
static void *Entry, *Answered;
static int Live, Signaled;
static void *AllocateNFS41_MM_POOLTAG_UP(size_t n) { if (NoMemory) return NULL; Live = 1; return Entry = malloc(n); }
static void *AllocateNFS41_MM_POOLTAG_DOWN(size_t n) { return Answered = malloc(n); }
static void Free(void *p)
{
    if (p && p == Answered) { free(p); Answered = NULL; return; }
    if (p != Entry || !Live) Broken("memory released that is not owned");
    if (Signaled) Broken("memory released before the daemon is done with it");
    memset(p, 0xEE, sizeof(nfs41_updowncall_entry));
    Live = 0;
}
static int upcallEvent;
static void Signal(int *Event)
{
    if (Event == &upcallEvent) return;
    if (!Live || Event != &((nfs41_updowncall_entry *)Entry)->cond) Broken("the answer is reported to a request that is gone");
    Signaled = 1;
}
static void Released(void);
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
#define unmarshal_nfs41_mount(...) ((void)0)
#define unmarshal_nfs41_getattr(...) ((void)0)
#define unmarshal_nfs41_eaget(...) ((void)0)
#define unmarshal_nfs41_symlink(...) ((void)0)
#define unmarshal_nfs41_attrget(...) ((void)0)
#define unmarshal_nfs41_setattr(...) ((void)0)
#define unmarshal_nfs41_rw(...) STATUS_SUCCESS
#define unmarshal_nfs41_open(...) STATUS_SUCCESS
#define unmarshal_nfs41_dirquery(...) STATUS_SUCCESS
#define unmarshal_nfs41_getacl(...) STATUS_SUCCESS
'''

MAIN = r'''
/* The daemon: it takes the request with the rights of the caller, and answers it */
enum { Answer, Nothing, Take, Cross, AnswerUnseen } static Daemon;
static void TakeRequest(void)
{
    nfs41_updowncall_entry *entry = CONTAINING_RECORD(upcall.head.Flink, nfs41_updowncall_entry, next);
    if (entry->psec_ctx->ClientToken != &Token) Broken("the daemon is given a security context that is gone");
    RemoveEntryList(&entry->next);
    InsertTailList(&downcall.head, &entry->next);
    if (entry->state == NFS41_WAITING_FOR_UPCALL) entry->state = NFS41_WAITING_FOR_DOWNCALL;
}
static NTSTATUS AnswerRequest(void)
{
    nfs41_updowncall_entry *entry = Entry;
    unsigned char Buffer[sizeof(entry->xid) + sizeof(entry->opcode) + sizeof(entry->status) + sizeof(entry->errno)] = {0};
    RX_CONTEXT Context = {{{{sizeof(Buffer), Buffer}}}};
    memcpy(Buffer, &entry->xid, sizeof(entry->xid));
    memcpy(Buffer + sizeof(entry->xid), &entry->opcode, sizeof(entry->opcode));
    return nfs41_downcall(&Context);
}
static NTSTATUS KeWaitForSingleObject(void *Event, int Reason, int Mode, BOOLEAN Alertable, LARGE_INTEGER *Timeout)
{
    if (Signaled) { Signaled = 0; return STATUS_SUCCESS; }
    if (!Timeout) Broken("the wait for the daemon never ends");
    if (Daemon == Nothing) return STATUS_TIMEOUT;
    TakeRequest();
    if (Daemon != Answer && Daemon != AnswerUnseen) return STATUS_USER_APC;
    AnswerRequest();
    if (Daemon == AnswerUnseen) return STATUS_USER_APC;
    Signaled = 0;
    return STATUS_SUCCESS;
}
/* The answer crosses the end of the wait: it comes at the first moment at which nobody waits any more */
static void Released(void)
{
    if (Daemon != Cross || !Live || ((nfs41_updowncall_entry *)Entry)->state != NFS41_NOT_WAITING) return;
    Daemon = Nothing;
    AnswerRequest();
}
static NTSTATUS Mount(void)
{
    static NFS41_MOUNT_CONFIG Config;
    HANDLE Session = INVALID_HANDLE_VALUE;
    DWORD Version = 1;
    return nfs41_mount(&Config, 0, &Session, &Version, NULL);
}
static NTSTATUS Unmount(void) { return nfs41_unmount(INVALID_HANDLE_VALUE, 1, 50); }
static NTSTATUS Shutdown(void) { return nfs41_shutdown_daemon(1); }
static const struct { const char *Name; NTSTATUS (*Make)(void); } Requests[] = { {"mount", Mount}, {"unmount", Unmount}, {"shutdown", Shutdown} }, *Request;

static int Gone(void) { return !Live && !Tokens && upcall.head.Flink == &upcall.head && downcall.head.Flink == &downcall.head; }
static int Memory(void) { NoMemory = 1; return Request->Make() == STATUS_INSUFFICIENT_RESOURCES && Gone(); }
static int Security(void) { NoSecurity = 1; return Request->Make() == STATUS_INSUFFICIENT_RESOURCES && Gone(); }
static int Reply(void) { Daemon = Answer; return Request->Make() == STATUS_SUCCESS && Entry && Gone(); }
/* The wait ends without the answer, but it is there when the caller looks at the request */
static int Unseen(void) { Daemon = AnswerUnseen; return Request->Make() == STATUS_SUCCESS && Entry && Gone(); }
/* A request that nobody waits for belongs, with its security context, to the queue it is in until it is answered */
static int Abandoned(int How, NTSTATUS Status, PLIST_ENTRY Queue)
{
    nfs41_updowncall_entry *entry;
    Daemon = How;
    if (Request->Make() != Status || !Live) return 0;
    entry = Entry;
    if (Queue->Flink != &entry->next || entry->state != NFS41_NOT_WAITING) return 0;
    if (Queue == &upcall.head) TakeRequest();
    return AnswerRequest() == STATUS_UNSUCCESSFUL && Gone();
}
static int Late(void) { return Abandoned(Nothing, STATUS_NETWORK_UNREACHABLE, &upcall.head); }
static int Stopped(void) { return Abandoned(Take, STATUS_USER_APC, &downcall.head); }
static int Crossed(void) { Daemon = Cross; return Request->Make() == STATUS_USER_APC && Daemon == Nothing && Gone(); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && Interrupted()) ;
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
    printf("FAIL %s %s%s\n", Request->Name, What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
int main(void)
{
    for (Request = Requests; Request != Requests + 3; Request++)
    {
        Case("without memory", Memory);
        Case("without a security context", Security);
        Case("that is answered", Reply);
        Case("that is answered just before the wait ends", Unseen);
        Case("that the daemon takes after the end of the wait", Late);
        Case("that is interrupted and answered later", Stopped);
        Case("that is answered just after the wait ends", Crossed);
    }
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
        *(piece(r'^(?:NTSTATUS|VOID|void) ' + name + r'\([^;{]*?\)\s*\{.*?^\}\n') for name in (
            *(['nfs41_FreeEntry'] if 'nfs41_FreeEntry(' in source else []), 'nfs41_UpcallCreate', 'nfs41_UpcallWaitForReply', 'unmarshal_nfs41_header',
            'nfs41_downcall', 'nfs41_shutdown_daemon', 'nfs41_unmount', 'nfs41_mount')),
        MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    # A pointer that nothing set must not happen to be zero
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-ftrivial-auto-var-init=pattern',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
