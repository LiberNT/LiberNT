# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check job trees, WNF subscriptions and duplicated handles against misuse from user mode
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile

PREFIX = r'''
#include <assert.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_
#define _Outptr_
#define NTAPI
#define CODE_SEG(x)
#define PAGED_CODE() ((void)0)
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define ASSERT assert
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_PRIVILEGE_NOT_HELD ((NTSTATUS)0xC0000061)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_PROCESS_IS_TERMINATING ((NTSTATUS)0xC000010A)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define UserMode 1
#define KernelMode 0
#define KeEnterCriticalRegion() ((void)0)
#define KeLeaveCriticalRegion() ((void)0)
#define InterlockedIncrement(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedIncrement64 InterlockedIncrement
#define InterlockedDecrement(p) __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p, v, c) __sync_val_compare_and_swap((p), (c), (v))
typedef void VOID, *PVOID, *HANDLE, **PHANDLE;
typedef unsigned char UCHAR, BOOLEAN, *PBOOLEAN;
typedef signed char KPROCESSOR_MODE;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG, ACCESS_MASK, *PACCESS_MASK;
typedef int NTSTATUS, LONG, *PLONG;
typedef long long LONGLONG, LONG64;
typedef unsigned long long ULONG64, *PULONG64;
typedef uintptr_t ULONG_PTR;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static BOOLEAN RemoveEntryList(PLIST_ENTRY e) { PLIST_ENTRY f = e->Flink, b = e->Blink; b->Flink = f; f->Blink = b; return f == b; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e; }
#define IsListEmpty(h) ((h)->Flink == (h))
static sigjmp_buf Handler;
static volatile int Guarded;
static pthread_t Guard;
static void Fault(int s)
{
    if (Guarded && pthread_equal(pthread_self(), Guard)) { Guarded = 0; siglongjmp(Handler, 1); }
    signal(s, SIG_DFL);
}
#define _SEH2_TRY if (Guard = pthread_self(), !sigsetjmp(Handler, 1)) { Guarded = 1;
#define _SEH2_EXCEPT(x) Guarded = 0; } else
#define _SEH2_END
#define _SEH2_YIELD(x) x
#define _SEH2_GetExceptionCode() STATUS_ACCESS_VIOLATION
#define ExSystemExceptionFilter() 1
#define EXCEPTION_EXECUTE_HANDLER 1
enum { NonPagedPool, PagedPool };
static struct { unsigned char *Memory; size_t Size; int Freed; } Blocks[256];
static pthread_mutex_t PoolLock = PTHREAD_MUTEX_INITIALIZER;
static int Count, FreedTwice, Checks, Failures;
static void Check(int Good, const char *What)
{
    Checks++;
    if (!Good) { printf("FAIL %s\n", What); fflush(stdout); Failures++; }
}
static void *ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{
    void *p = calloc(1, Size);
    pthread_mutex_lock(&PoolLock);
    assert(Count < 256);
    Blocks[Count].Size = Size;
    Blocks[Count++].Memory = p;
    pthread_mutex_unlock(&PoolLock);
    return p;
}
#define ExAllocatePoolZero ExAllocatePoolWithTag
static void ExFreePoolWithTag(void *p, ULONG Tag)
{
    int i;
    pthread_mutex_lock(&PoolLock);
    for (i = 0; i < Count; i++)
        if (Blocks[i].Memory == p && !Blocks[i].Freed) { memset(p, 0xDD, Blocks[i].Size); Blocks[i].Freed = 1; break; }
    FreedTwice += i == Count;
    pthread_mutex_unlock(&PoolLock);
}
static int Outstanding(void)
{
    int i, n = 0;
    for (i = 0; i < Count; i++) n += !Blocks[i].Freed;
    return n;
}
static int Touched(void)
{
    int i, n = 0;
    size_t j;
    for (i = 0; i < Count; i++)
        for (j = 0; Blocks[i].Freed && j < Blocks[i].Size; j++) n += Blocks[i].Memory[j] != 0xDD;
    return n;
}
static int Done(void)
{
    Check(!FreedTwice, "no block is freed twice");
    Check(!Touched(), "no freed block is written");
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
static KPROCESSOR_MODE Mode = UserMode;
#define ExGetPreviousMode() Mode
#define ProbeForRead(...) ((void)0)
#define ProbeForWrite(...) ((void)0)
'''

JOB = r'''
#define TAG_EJOB 1
#define PSP_MAX_JOB_SET_MEMBERS 64
#define JOB_OBJECT_ASSIGN_PROCESS 1
#define PSP_JOB_ACCOUNTING_FOLDED 1
#define KeMaximumIncrement 1
typedef struct { int Dummy; } ERESOURCE, PROPERTY_SET;
typedef struct _EPROCESS { LIST_ENTRY JobLinks; ULONG Flags2; struct { ULONG KernelTime, UserTime; } Pcb; } EPROCESS, *PEPROCESS;
typedef struct _EJOB
{
    LIST_ENTRY JobLinks, ProcessListHead, ChildJobListHead, SiblingJobLinks;
    ERESOURCE JobLock; struct _EJOB *ParentJob, *RootJob; ULONG UIRestrictionsClass, TotalProcesses, AncestorCount;
    UCHAR NestingDepth; void *CompletionPort; PROPERTY_SET PropertySet; LONG References;
} EJOB, *PEJOB;
typedef struct { HANDLE JobHandle; ULONG MemberLevel, Flags; } JOB_SET_ARRAY, *PJOB_SET_ARRAY;
typedef NTSTATUS (*PJOB_ENUMERATOR_CALLBACK)(PEPROCESS, PVOID);
static ERESOURCE PspJobListLock;
static int Held, Deleted, Deferred;
static PEJOB Reaper[4];
#define ExAcquireResourceSharedLite(r, w) ((void)(r)->Dummy, Held++)
#define ExAcquireResourceExclusiveLite ExAcquireResourceSharedLite
#define ExReleaseResourceLite(r) ((void)(r)->Dummy, Held--)
#define ExDeleteResourceLite(r) ((void)0)
#define PspRundownPropertySet(p) ((void)0)
#define PsJobType NULL
#define ObReferenceObject(o) ((o)->References++)
static void PspDeleteJob(PVOID);
static void Release(PEJOB j) { if (--j->References == 0) { PspDeleteJob(j); Deleted++; } }
#define ObDereferenceObject(o) Release((PEJOB)(o))
static void ObDereferenceObjectDeferDelete(PEJOB j) { if (--j->References == 0) Reaper[Deferred++] = j; }
static NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG a, void *t, int m, PVOID *o, void *i) { ((PEJOB)h)->References++; *o = h; return 0; }
'''

JOB_MAIN = r'''
static void NewJob(PEJOB j)
{
    memset(j, 0, sizeof(*j));
    InitializeListHead(&j->ProcessListHead); InitializeListHead(&j->ChildJobListHead); InitializeListHead(&j->SiblingJobLinks);
    j->References = 1;
}
static NTSTATUS Seen(PEPROCESS p, PVOID c) { ++*(int *)c; return p->Flags2 == 7 ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS; }
static EJOB Jobs[4];
static PEJOB Chain(int n)
{
    PEJOB j = malloc(n * sizeof(*j));
    int i;
    for (i = 0; i < n; i++)
    {
        NewJob(&j[i]);
        if (i) { j[i].ParentJob = &j[i - 1]; j[i - 1].References++; InsertTailList(&j[i - 1].ChildJobListHead, &j[i].SiblingJobLinks); }
    }
    return j;
}
int main(int argc, char **argv)
{
    enum { Deep = 300000 };
    LARGE_INTEGER Kernel = {0}, User = {0};
    EPROCESS Process[4] = {{{0}}};
    PEJOB j;
    int i, n = 0;
    for (i = 0; i < 4; i++) { NewJob(&Jobs[i]); Process[i].Pcb.KernelTime = 1 << i; Process[i].Pcb.UserTime = 16 << i; }
    switch (atoi(argv[1]))
    {
        case 0:
        {
            JOB_SET_ARRAY Set[3] = {{0}, {&Jobs[0], 1}, {&Jobs[0], 2}};
            Check(!NT_SUCCESS(NtCreateJobSet(3, Set, 0)), "a set that names one job twice is refused");
            Check(Jobs[0].ParentJob == NULL && IsListEmpty(&Jobs[0].ChildJobListHead) && Jobs[0].References == 1, "the job is unchanged");
            break;
        }
        case 1:
        {
            JOB_SET_ARRAY Set[4] = {{0}, {&Jobs[0], 1}, {&Jobs[1], 2}, {&Jobs[0], 3}};
            Check(!NT_SUCCESS(NtCreateJobSet(4, Set, 0)), "a set that comes back to its first job is refused");
            Check(Jobs[0].ParentJob == NULL && Jobs[1].ParentJob == NULL && Jobs[1].References == 1, "no job is linked");
            break;
        }
        case 2:
        {
            JOB_SET_ARRAY Set[4] = {{0}, {&Jobs[0], 1}, {&Jobs[1], 2}, {&Jobs[2], 3}};
            Check(NtCreateJobSet(4, Set, 0) == STATUS_SUCCESS, "a set of three jobs is made");
            Check(Jobs[1].ParentJob == &Jobs[0] && Jobs[2].ParentJob == &Jobs[1] && !Jobs[0].ParentJob, "each job is nested in the one before");
            InsertTailList(&Jobs[0].ChildJobListHead, &Jobs[3].SiblingJobLinks); Jobs[3].ParentJob = &Jobs[0];
            for (i = 0; i < 4; i++) InsertTailList(&Jobs[i].ProcessListHead, &Process[i].JobLinks);
            Check(PspEnumerateJobTree(&Jobs[0], Seen, &n) == STATUS_SUCCESS && n == 4, "every process of the tree is visited once");
            n = 0; Check(PspEnumerateJobTree(&Jobs[1], Seen, &n) == STATUS_SUCCESS && n == 2, "a walk stays below its own job");
            n = 0; Process[1].Flags2 = 7;
            Check(PspEnumerateJobTree(&Jobs[0], Seen, &n) == STATUS_UNSUCCESSFUL && n == 2, "a failed callback ends the walk");
            Process[1].Flags2 = 0; Process[2].Flags2 = PSP_JOB_ACCOUNTING_FOLDED;
            PspAddRunningJobTimes(&Jobs[0], &Kernel, &User);
            Check(Kernel.QuadPart == 11 && User.QuadPart == 176, "the times of the running processes are added up");
            Check(!PspIsJobTreeUiRestricted(&Jobs[0]), "no job restricts the desktop");
            Jobs[0].UIRestrictionsClass = 1; Check(!PspIsJobTreeUiRestricted(&Jobs[0]), "the job itself does not count");
            Jobs[3].UIRestrictionsClass = 1; Check(PspIsJobTreeUiRestricted(&Jobs[0]) && !PspIsJobTreeUiRestricted(&Jobs[1]), "a job below counts");
            break;
        }
        case 3:
            j = Chain(Deep); InsertTailList(&j[Deep - 1].ProcessListHead, &Process[0].JobLinks);
            Check(PspEnumerateJobTree(j, Seen, &n) == STATUS_SUCCESS && n == 1, "a deep chain is walked");
            break;
        case 4:
            j = Chain(Deep); InsertTailList(&j[Deep - 1].ProcessListHead, &Process[0].JobLinks);
            PspAddRunningJobTimes(j, &Kernel, &User); Check(Kernel.QuadPart == 1, "the times of a deep chain are added up");
            break;
        case 5:
            j = Chain(Deep); j[Deep - 1].UIRestrictionsClass = 1; Check(PspIsJobTreeUiRestricted(j), "a deep restriction is found");
            break;
        case 6:
            j = Chain(Deep);
            for (i = 0; i < Deep - 1; i++) j[i].References--;
            Release(&j[Deep - 1]);
            while (Deferred) { PspDeleteJob(Reaper[--Deferred]); Deleted++; }
            Check(Deleted == Deep, "a deep chain is deleted");
            break;
    }
    Check(!Held, "every lock is released");
    return Done();
}
'''

WNF = r'''
#define IO_NO_INCREMENT 0
#define Executive 0
#define DelayedWorkQueue 0
#define SeCreatePermanentPrivilege 0
#define SeDebugPrivilege 0
#define SeSinglePrivilegeCheck(p, m) FALSE
#define SeCaptureSecurityDescriptor(a, b, c, d, e) STATUS_SUCCESS
#define SeReleaseSecurityDescriptor(a, b, c) ((void)0)
#define RtlCompareMemory(a, b, n) (memcmp((a), (b), (n)) ? 0 : (n))
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_INVALID_INFO_CLASS ((NTSTATUS)0xC0000003)
#define ProbeForWriteUlong(p) ((void)0)
typedef ULONG LOGICAL;
typedef void *PSECURITY_DESCRIPTOR, *PETHREAD;
typedef struct _EPROCESS { int Id; } *PEPROCESS;
typedef struct { ULONG Data[4]; } GUID;
typedef struct { ULONG Data[2]; } WNF_STATE_NAME, *PWNF_STATE_NAME;
typedef struct { int Signaled; } KEVENT;
typedef struct { void (*Routine)(void *); void *Context; } WORK_QUEUE_ITEM;
typedef pthread_rwlock_t EX_PUSH_LOCK, *PEX_PUSH_LOCK;
typedef LONG EX_RUNDOWN_REF;
static struct _EPROCESS First, Second;
static __thread PEPROCESS Current;
static pthread_t Other;
static int Armed, OtherDone;
static void Race(void);
#define PsGetCurrentProcess() (Current ? Current : &First)
#define PsGetCurrentThread() NULL
#define ExInitializePushLock(l) pthread_rwlock_init((l), NULL)
#define ExAcquirePushLockExclusive(l) pthread_rwlock_wrlock(l)
#define ExAcquirePushLockShared(l) (Race(), pthread_rwlock_rdlock(l))
#define ExReleasePushLockExclusive(l) pthread_rwlock_unlock(l)
#define ExReleasePushLockShared(l) pthread_rwlock_unlock(l)
#define ExInitializeRundownProtection(r) (*(r) = 0)
#define ExAcquireRundownProtection(r) (InterlockedIncrement(r), TRUE)
#define ExReleaseRundownProtection(r) InterlockedDecrement(r)
#define ExWaitForRundownProtectionRelease(r) while (__atomic_load_n((r), __ATOMIC_SEQ_CST)) usleep(100)
#define KeInitializeEvent(e, NotificationEvent, s) ((e)->Signaled = (s))
#define KeSetEvent(e, i, w) __atomic_store_n(&(e)->Signaled, 1, __ATOMIC_SEQ_CST)
#define KeWaitForSingleObject(e, r, m, a, t) while (!__atomic_load_n(&((KEVENT *)(e))->Signaled, __ATOMIC_SEQ_CST)) usleep(100)
#define ExInitializeWorkItem(w, r, c) ((w)->Routine = (void *)(r), (w)->Context = (c))
#define ExQueueWorkItem(w, q) ((void)(w))
'''

WNF_MAIN = r'''
static WNF_STATE_NAME Known;
static void *Unsubscribe(void *p) { NtUnsubscribeWnfStateChange(&Known); __atomic_store_n(&OtherDone, 1, __ATOMIC_SEQ_CST); return p; }
static void Race(void)
{
    int i;
    if (Armed != 1 || (Other && pthread_equal(pthread_self(), Other))) return;
    if (!ExpWnfNextSubscriptionId) return;
    Armed = 2;
    pthread_create(&Other, NULL, Unsubscribe, NULL);
    for (i = 0; i < 300 && !__atomic_load_n(&OtherDone, __ATOMIC_SEQ_CST); i++) usleep(1000);
}
static void Encode(ULONG64 Lifetime, ULONG64 Unique)
{
    WNF_STATE_NAME_INTERNAL n = {.Value = 0};
    n.Version = WNF_STATE_NAME_VERSION; n.NameLifetime = Lifetime; n.Unique = Unique;
    ExpWnfEncodeToStateName(n.Value, &Known);
}
int main(int argc, char **argv)
{
    ULONG64 Id = 0;
    WNF_STATE_NAME Temporary;
    signal(SIGSEGV, Fault); signal(SIGBUS, Fault);
    ExpWnfInitialization();
    Encode(WnfWellKnownStateName, 5);
    switch (atoi(argv[1]))
    {
        case 0:
            Check(NtUpdateWnfStateData(&Known, NULL, 0, NULL, NULL, 0, FALSE) == STATUS_SUCCESS, "the name gets newer data");
            Armed = 1;
            Check(NtSubscribeWnfStateChange(&Known, 0, 1, &Id) == STATUS_SUCCESS, "the subscription is made");
            pthread_join(Other, NULL);
            Check(Armed == 2 && Id == 1, "the caller gets the number of its subscription");
            Check(Outstanding() == 1, "only the name is left");
            break;
        case 1:
            Armed = 1;
            Check(NtSubscribeWnfStateChange(&Known, 0, 1, (PULONG64)8) == STATUS_ACCESS_VIOLATION, "a bad address fails the call");
            pthread_join(Other, NULL);
            Check(Armed == 2 && Outstanding() == 1, "only the name is left");
            break;
        case 2:
            Check(NtSubscribeWnfStateChange(&Known, 0, 1, (PULONG64)8) == STATUS_ACCESS_VIOLATION, "a bad address fails the call");
            Check(Outstanding() == 1, "only the name is left");
            Check(NtSubscribeWnfStateChange(&Known, 0, 1, &Id) == STATUS_SUCCESS, "a good address works");
            Check(NtUnsubscribeWnfStateChange(&Known) == STATUS_SUCCESS && Outstanding() == 1, "the subscription is removed");
            Check(NtUnsubscribeWnfStateChange(&Known) == STATUS_NOT_FOUND, "there is nothing left to remove");
            break;
        case 3:
            Check(NtCreateWnfStateName(&Temporary, WnfTemporaryStateName, 0, FALSE, NULL, 0, NULL) == STATUS_SUCCESS, "a temporary name is made");
            NtSubscribeWnfStateChange(&Known, 0, 1, &Id); NtSubscribeWnfStateChange(&Known, 0, 1, &Id); NtSubscribeWnfStateChange(&Temporary, 0, 1, &Id);
            Current = &Second; NtSubscribeWnfStateChange(&Known, 0, 1, &Id); NtSubscribeWnfStateChange(&Temporary, 0, 1, &Id); Current = &First;
            Exit(&First);
            Check(Outstanding() == 2, "only the well-known name and the subscription of the other process are left");
            Check(NtUnsubscribeWnfStateChange(&Known) == STATUS_NOT_FOUND, "a new process at the same address owns no subscription");
            Check(NtDeleteWnfStateName(&Known) == STATUS_ACCESS_DENIED, "a new process at the same address does not own the name");
            Check(NtDeleteWnfStateName(&Temporary) == STATUS_OBJECT_NAME_NOT_FOUND, "the temporary name is gone");
            Current = &Second; Check(NtUnsubscribeWnfStateChange(&Known) == STATUS_SUCCESS, "the other process keeps its subscription");
            break;
    }
    return Done();
}
'''

HANDLE_CODE = r'''
#define OBJ_INHERIT 2
#define DUPLICATE_CLOSE_SOURCE 1
#define DUPLICATE_SAME_ACCESS 2
#define DUPLICATE_SAME_ATTRIBUTES 4
#define OBP_RESERVED_ACCESS_BITS 0x0C000000
#define ACCESS_SYSTEM_SECURITY 0x01000000
#define MAXIMUM_ALLOWED 0x02000000
#define OBJ_KERNEL_HANDLE 0x200
#define OB_OPERATION_HANDLE_DUPLICATE 2
#define ObDuplicateHandle 2
#define NtCurrentProcess() ((HANDLE)(intptr_t)-1)
#define NtCurrentThread() ((HANDLE)(intptr_t)-2)
typedef struct { int Dummy; } KAPC_STATE, OBP_HANDLE_CALLBACK_STATE, AUX_ACCESS_DATA;
typedef struct { struct { int GenericMapping; ACCESS_MASK ValidAccessMask; } TypeInfo; } OBJECT_TYPE, *POBJECT_TYPE;
typedef struct { LONG_PTR_ PointerCount; int Body; } OBJECT_HEADER, *POBJECT_HEADER;
typedef struct { union { void *Object; ULONG_PTR ObAttributes; }; ACCESS_MASK GrantedAccess; } HANDLE_TABLE_ENTRY, *PHANDLE_TABLE_ENTRY;
typedef struct { HANDLE_TABLE_ENTRY Entries[4]; } HANDLE_TABLE, *PHANDLE_TABLE;
typedef struct _EPROCESS { PHANDLE_TABLE ObjectTable; struct { int Dummy; } Pcb; } EPROCESS, *PEPROCESS;
typedef struct { ULONG HandleAttributes; ACCESS_MASK GrantedAccess; } OBJECT_HANDLE_INFORMATION, *POBJECT_HANDLE_INFORMATION;
typedef struct { ACCESS_MASK RemainingDesiredAccess, PreviouslyGrantedAccess; } ACCESS_STATE;
static OBJECT_TYPE Type, *IoFileObjectType;
static HANDLE_TABLE Mine, Theirs, *ObpKernelHandleTable;
static EPROCESS Me = {&Mine}, Them = {&Theirs}, *PsInitialSystemProcess;
static OBJECT_HEADER Secret __attribute__((aligned(16))), Own __attribute__((aligned(16)));
static int Held, Normal, Swap;
#define PsGetCurrentProcess() (&Me)
#define PsGetCurrentThread() NULL
#define OBJECT_TO_OBJECT_HEADER(o) CONTAINING_RECORD((o), OBJECT_HEADER, Body)
#define ObpGetObjectTypeFromHeader(h) (&Type)
#define ObDereferenceObject(o) (OBJECT_TO_OBJECT_HEADER(o)->PointerCount--)
#define InterlockedIncrementSizeT(p) (++*(p))
static PHANDLE_TABLE ObReferenceProcessHandleTable(PEPROCESS p) { Held++; return p->ObjectTable; }
#define ObDereferenceProcessHandleTable(p) (Held--)
static PHANDLE_TABLE_ENTRY ExMapHandleToPointer(PHANDLE_TABLE t, HANDLE h)
{
    ULONG_PTR i = (ULONG_PTR)h / 4;
    if (!t || i >= 4 || !t->Entries[i].Object) return NULL;
    Held++; return &t->Entries[i];
}
static void ExUnlockHandleTableEntry(PHANDLE_TABLE t, PHANDLE_TABLE_ENTRY e)
{
    Held--;
    if (Swap == 1) e->Object = &Secret;
    if (Swap == 2) e->GrantedAccess = 1;
    if (Swap == 3) e->GrantedAccess |= ObpAccessProtectCloseBit;
    Swap = 0;
}
static NTSTATUS ObReferenceObjectByHandle(HANDLE h, ACCESS_MASK a, void *t, int m, PVOID *o, POBJECT_HANDLE_INFORMATION i) { return STATUS_INVALID_HANDLE; }
#define ObpTableForNewHandle(a, m, k) ((PHANDLE_TABLE)NULL)
#define ObpCloseSourceHandle(p, h, m) ((void)0)
static NTSTATUS SeCreateAccessStateEx(void *t, PEPROCESS p, ACCESS_STATE *s, AUX_ACCESS_DATA *x, ACCESS_MASK a, void *g) { Normal++; return STATUS_UNSUCCESSFUL; }
#define SeDeleteAccessState(s) ((void)0)
#define ObpBeginHandleCallbacks(s, t, o) STATUS_SUCCESS
#define ObpCallPreHandleCallbacks(...) ((void)0)
#define ObpIncrementHandleCount(...) STATUS_SUCCESS
#define KeStackAttachProcess(p, s) ((void)(s))
#define KeUnstackDetachProcess(s) ((void)(s))
#define ObpInsertHandleEntry(t, e, h) ((HANDLE)NULL)
#define ObpRollbackHandleCount(h, t, p) ((void)0)
#define ObpEndHandleCallbacks(s, t, a) ((void)0)
'''.replace('LONG_PTR_', 'intptr_t')

HANDLE_MAIN = r'''
int main(int argc, char **argv)
{
    HANDLE Out = NULL, Four = (HANDLE)4;
    NTSTATUS Status;
    Mine.Entries[1] = (HANDLE_TABLE_ENTRY){{&Secret}, 1};
    Theirs.Entries[1] = (HANDLE_TABLE_ENTRY){{&Own}, 0x1FFFFF};
    switch (atoi(argv[1]))
    {
        case 0:
            Status = ObDuplicateObject(&Them, Four, &Them, &Out, 0, OBJ_INHERIT, DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE, UserMode);
            Check(Mine.Entries[1].GrantedAccess == 1 && Mine.Entries[1].Object == &Secret, "the handle of the caller is unchanged");
            Check(Status == STATUS_SUCCESS && Out == Four, "the handle keeps its value");
            Check(Theirs.Entries[1].GrantedAccess == 0x1FFFFF && (Theirs.Entries[1].ObAttributes & OBJ_INHERIT), "the handle of the other process gets the attributes");
            break;
        case 1:
            Mine.Entries[1] = Theirs.Entries[1];
            Status = ObDuplicateObject(&Me, Four, &Me, &Out, 3, 0, DUPLICATE_CLOSE_SOURCE, UserMode);
            Check(Status == STATUS_SUCCESS && Out == Four && Mine.Entries[1].GrantedAccess == 3, "a handle of the caller can give up rights in place");
            break;
        default:
            Mine.Entries[1] = Theirs.Entries[1]; Swap = atoi(argv[1]) - 1;
            ObDuplicateObject(&Me, Four, &Me, &Out, 0, 0, DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE, UserMode);
            if (atoi(argv[1]) == 3) Check(Mine.Entries[1].GrantedAccess == 1, "a handle that lost rights meanwhile does not get them back");
            if (atoi(argv[1]) == 4) Check((Mine.Entries[1].GrantedAccess & ObpAccessProtectCloseBit) != 0, "a handle protected meanwhile stays protected");
            Check(Normal == 1, "the duplicate is made the long way");
            break;
    }
    Check(!Held && !Own.PointerCount && !Secret.PointerCount, "every lock and reference is given back");
    return Done();
}
'''

CASES = {'job': ['one job twice', 'a job again at the end', 'tree', 'deep walk', 'deep times', 'deep restriction', 'deep delete'],
         'wnf': ['unsubscribe during subscribe', 'unsubscribe during a failed subscribe', 'subscribe', 'process exit'],
         'handle': ['other process', 'same process', 'reused meanwhile', 'reduced meanwhile', 'protected meanwhile']}


def function(source, name, optional=False):
    match = re.search(r'(?m)^(?:static\n)?[A-Z][\w *]*\n(?:NTAPI\n)?' + name + r'\([^;{]*?\)\s*\{.*?^\}', source, re.S)
    if not match:
        assert optional, name
        return ''
    text = match.group(0)
    return (text if text.startswith('static') else 'static ' + text) + '\n\n'


def programs(root):
    read = lambda path: (root / path).read_text(encoding='latin-1')
    job = read('ntos/ps/psjob.c')
    yield 'job', PREFIX + JOB + function(job, 'PspNextJobInTree', True) + ''.join(function(job, n) for n in (
        'PspIsJobTreeUiRestricted', 'PspAddRunningJobTimes', 'PspEnumerateJobTree', 'PspDeleteJob', 'NtCreateJobSet')) + JOB_MAIN
    wnf = read('ntos/ex/wnf.c')
    leave = '#define Exit ' + ('ExpWnfExitProcess' if 'ExpWnfExitProcess' in wnf else '(void)') + '\n'
    yield 'wnf', PREFIX + WNF + read('ntos/include/internal/wnf.h').replace('#pragma once', '') + re.sub(
        r'#(include|define NDEBUG).*', '', wnf) + leave + WNF_MAIN
    ob = read('ntos/include/internal/ob.h')
    macros = ob[ob.index('#define OBJ_PROTECT_CLOSE'):ob.index('#define ObpGetHeaderForSd')]
    handles = read('ntos/ob/obhandles.c')
    yield 'handle', PREFIX + macros + HANDLE_CODE + ''.join(function(handles, n) for n in (
        'ObpReferenceProcessObjectByHandle', 'ObpReuseHandleForDuplicate', 'ObDuplicateObject')) + HANDLE_MAIN


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, default=Path(__file__).resolve().parents[3])
    parser.add_argument('--cc', default='cc')
    args = parser.parse_args()
    checks = failures = 0
    with tempfile.TemporaryDirectory() as folder:
        for part, text in programs(args.root):
            source, program = Path(folder, part + '.c'), Path(folder, part)
            source.write_text(text)
            subprocess.run([args.cc, '-std=gnu11', '-w', '-g', '-pthread', str(source), '-o', str(program)], check=True)
            part_checks = part_failures = 0
            for case, name in enumerate(CASES[part]):
                try:
                    run = subprocess.run([str(program), str(case)], capture_output=True, text=True, timeout=20)
                    total = re.search(r'(\d+) checks, (\d+) failures', run.stdout)
                    lines = [line[5:] for line in run.stdout.splitlines() if line.startswith('FAIL ')]
                except subprocess.TimeoutExpired:
                    total, lines = None, []
                if not total:
                    lines.append('the kernel code crashes or never ends')
                part_checks += int(total.group(1)) if total else 1
                part_failures += len(lines)
                for line in lines:
                    print(f'FAIL {part}, {name}: {line}')
            print(f'{part}: {part_checks} checks, {part_failures} failures')
            checks += part_checks
            failures += part_failures
    print(f'{checks} checks, {failures} failures')
    return failures != 0


if __name__ == '__main__':
    sys.exit(main())
