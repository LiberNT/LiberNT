# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run kernel source functions with paged pool made inaccessible while a spin lock is held
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
from pathlib import Path
import re
import subprocess
import tempfile


def function(source, name):
    match = re.search(r'(?m)^(?:[A-Za-z_][\w \t*]*[ \t*])?' + re.escape(name) + r'\([^;{]*?\)\n\{', source)
    if not match:
        raise RuntimeError(f'{name} not found')
    start = match.start()
    while True:
        previous = source.rfind('\n', 0, start - 1) + 1
        line = source[previous:start].strip()
        if not re.fullmatch(r'[A-Za-z_][\w *]*', line):
            break
        start = previous
    return source[start:source.index('\n}', match.end()) + 2] + '\n\n'


def structure(source, name):
    start = source.index('typedef struct ' + name)
    return source[start:source.index(';\n', source.index('\n}', start)) + 2]


def statement(source, name, pattern):
    match = re.search(pattern, function(source, name), re.S)
    if not match:
        raise RuntimeError(f'allocation not found in {name}')
    return match.group(0)


PREFIX = r'''
#include <assert.h>
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define _In_
#define _In_z_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Outptr_
#define _Inout_
#define _Inout_opt_
#define _In_reads_(x)
#define _Out_writes_bytes_opt_(x)
#define IN
#define OUT
#define OPTIONAL
#define NTAPI
#define VOID void
#define TRUE 1
#define FALSE 0
#define UNICODE_NULL 0
#define DBG 1
#define ASSERT assert
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
typedef void *PVOID, *HANDLE;
typedef unsigned char BOOLEAN, *PBOOLEAN, UCHAR, *PUCHAR, KIRQL, *PKIRQL;
typedef unsigned short USHORT, WCHAR, *PWSTR, *PWCHAR;
typedef const WCHAR *PCWSTR;
typedef unsigned int ULONG, *PULONG, ACCESS_MASK;
typedef int LONG, NTSTATUS;
typedef long long LONG64;
typedef unsigned long long ULONG64;
typedef uintptr_t ULONG_PTR, *PULONG_PTR, KSPIN_LOCK, *PKSPIN_LOCK;
typedef size_t SIZE_T;
typedef signed char KPROCESSOR_MODE;
typedef int KMUTEX;
typedef struct { ULONG_PTR Lock; } KLOCK_QUEUE_HANDLE;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
enum { KernelMode, UserMode };
enum { NonPagedPool, PagedPool };
enum { Executive };
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xC000000E)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_OBJECT_NAME_INVALID ((NTSTATUS)0xC0000033)
#define STATUS_PRIVILEGE_NOT_HELD ((NTSTATUS)0xC0000061)
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_RETRY ((NTSTATUS)0xC000022D)
#define MAXULONG 0xffffffffu
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define InterlockedIncrement(p) __sync_add_and_fetch((p), 1)
#define InterlockedCompareExchange(p, x, c) __sync_val_compare_and_swap((p), (c), (x))
#define InterlockedCompareExchange64(p, x, c) __sync_val_compare_and_swap((p), (c), (x))
#define PAGED_CODE() assert(!SpinLockDepth)

static struct { void *Base; size_t Size; int Paged, Used; } Blocks[64];
static int SpinLockDepth, Outstanding;
static void *UserBase;
static size_t PageSize;
static sigjmp_buf *FaultTarget;

static void SetPagedAccess(int Protection)
{
    for (size_t i = 0; i < RTL_NUMBER_OF(Blocks); i++)
        if (Blocks[i].Used && Blocks[i].Paged)
            assert(!mprotect(Blocks[i].Base, Blocks[i].Size, Protection));
}

static void OnFault(int Signal, siginfo_t *Info, void *Context)
{
    static const char Paged[] = "FAIL paged pool touched while a spin lock is held\n";
    static const char Unhandled[] = "FAIL fault outside an exception handler\n";
    char *Address = Info->si_addr;

    for (size_t i = 0; SpinLockDepth && i < RTL_NUMBER_OF(Blocks); i++)
        if (Blocks[i].Used && Blocks[i].Paged && Address >= (char *)Blocks[i].Base &&
            Address < (char *)Blocks[i].Base + Blocks[i].Size)
        {
            (void)!write(2, Paged, sizeof(Paged) - 1);
            _exit(1);
        }
    if (FaultTarget)
        siglongjmp(*FaultTarget, 1);
    (void)!write(2, Unhandled, sizeof(Unhandled) - 1);
    _exit(1);
}

static void *ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{
    size_t Bytes = (Size + PageSize) & ~(PageSize - 1);

    assert(!SpinLockDepth || Pool == NonPagedPool);
    for (size_t i = 0; i < RTL_NUMBER_OF(Blocks); i++)
    {
        if (Blocks[i].Used)
            continue;
        Blocks[i].Base = mmap(NULL, Bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        assert(Blocks[i].Base != MAP_FAILED);
        memset(Blocks[i].Base, 0xA5, Bytes);
        Blocks[i].Size = Bytes;
        Blocks[i].Paged = Pool == PagedPool;
        Blocks[i].Used = 1;
        Outstanding++;
        return Blocks[i].Base;
    }
    abort();
}

static void *ExAllocatePoolZero(int Pool, size_t Size, ULONG Tag)
{
    return memset(ExAllocatePoolWithTag(Pool, Size, Tag), 0, Size);
}

static void ExFreePoolWithTag(void *Pointer, ULONG Tag)
{
    for (size_t i = 0; i < RTL_NUMBER_OF(Blocks); i++)
    {
        if (!Blocks[i].Used || Blocks[i].Base != Pointer)
            continue;
        assert(!munmap(Blocks[i].Base, Blocks[i].Size));
        Blocks[i].Used = 0;
        Outstanding--;
        return;
    }
    abort();
}

static void KeAcquireSpinLock(PKSPIN_LOCK Lock, PKIRQL OldIrql)
{
    assert(!SpinLockDepth);
    *OldIrql = 0;
    SetPagedAccess(PROT_NONE);
    SpinLockDepth = 1;
}

static void KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL OldIrql)
{
    assert(SpinLockDepth == 1);
    SpinLockDepth = 0;
    SetPagedAccess(PROT_READ | PROT_WRITE);
}

static void KeAcquireInStackQueuedSpinLock(PKSPIN_LOCK Lock, KLOCK_QUEUE_HANDLE *Handle)
{
    KIRQL OldIrql;
    KeAcquireSpinLock(Lock, &OldIrql);
}

static void KeReleaseInStackQueuedSpinLock(KLOCK_QUEUE_HANDLE *Handle)
{
    KeReleaseSpinLock(NULL, 0);
}

static void KeWaitForSingleObject(void *Object, int Reason, int Mode, int Alertable, void *Timeout)
{
    assert(!SpinLockDepth);
}

static void KeReleaseMutex(KMUTEX *Mutex, int Wait)
{
    assert(!SpinLockDepth);
}

static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN IsListEmpty(const LIST_ENTRY *Head) { return Head->Flink == Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}

static void ProbeForRead(const void *Address, size_t Length, ULONG Alignment)
{
    (void)*(const volatile char *)Address;
}

#define _SEH2_TRY { sigjmp_buf Frame; if (!sigsetjmp(Frame, 1)) { FaultTarget = &Frame;
#define _SEH2_EXCEPT(x) FaultTarget = NULL; } else { FaultTarget = NULL;
#define _SEH2_END } }
#define _SEH2_YIELD(x) do { FaultTarget = NULL; x; } while (0)
#define _SEH2_GetExceptionCode() STATUS_ACCESS_VIOLATION

static void Setup(void)
{
    struct sigaction Action;

    memset(&Action, 0, sizeof(Action));
    Action.sa_sigaction = OnFault;
    Action.sa_flags = SA_SIGINFO;
    assert(!sigaction(SIGSEGV, &Action, NULL) && !sigaction(SIGBUS, &Action, NULL));
    PageSize = (size_t)sysconf(_SC_PAGESIZE);
    UserBase = mmap(NULL, 2 * PageSize, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    assert(UserBase != MAP_FAILED);
}
'''


def run(cc, code):
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp) / 'test.c'
        binary = Path(temp) / 'test'
        path.write_text(PREFIX + code)
        subprocess.run([cc, '-std=gnu11', '-O0', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                        '-o', str(binary), str(path)], check=True)
        return subprocess.run([str(binary)]).returncode
