# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that system services copy no unwritten stack bytes to their caller
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define NTAPI
#define _In_
#define _Out_
#define _In_opt_
#define _Out_opt_
#define _Out_writes_to_(a, b)
#define TRUE 1
#define FALSE 0
#define PAGED_CODE() ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_TIMEOUT 0x102
#define STATUS_USER_APC 0xC0
#define STATUS_ALERTED 0x101
#define STATUS_ABANDONED 0x80
#define STATUS_INVALID_INFO_CLASS ((NTSTATUS)0xC0000003)
#define STATUS_INFO_LENGTH_MISMATCH ((NTSTATUS)0xC0000004)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define EXCEPTION_EXECUTE_HANDLER 1
#define ExSystemExceptionFilter() 1
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(x) else
#define _SEH2_END
#define _SEH2_YIELD(x) x
#define _SEH2_GetExceptionCode() STATUS_ACCESS_VIOLATION
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define ProbeForWrite(p, n, a) ((void)0)
#define ProbeForWriteUlong(p) ((void)0)
#define ProbeForWritePointer(p) ((void)0)
#define ProbeForWriteIoStatusBlock(p) ((void)0)
#define ProbeForReadLargeInteger(p) (*(p))
#define UserMode 1
#define KernelMode 0
#define ExGetPreviousMode() UserMode
#define ObDereferenceObject(p) ((void)(p))
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char BOOLEAN;
typedef char KPROCESSOR_MODE;
typedef int LONG, NTSTATUS;
typedef unsigned int ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef union { long long QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { union { NTSTATUS Status; PVOID Pointer; }; ULONG_PTR Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
static void *Object;
static NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG a, void *t, KPROCESSOR_MODE m, PVOID *o, void *i) { *o = Object; return STATUS_SUCCESS; }
static int Check(const void *Output, size_t Size, size_t Start, size_t End)
{
    const unsigned char *Byte = Output;
    for (size_t n = Start; n < End; n++)
    {
        if (Byte[n])
        {
            printf("FAIL byte %zu of %zu holds what was on the stack\n", n, Size);
            return 1;
        }
    }
    return 0;
}
'''


def function(source, name):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\n\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w *]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n\n'


def structure(read, name):
    source = read('sdk/include/ndk/extypes.h')
    start = source.index('typedef struct ' + name)
    return source[start:source.index(';', source.index('}', start)) + 1] + '\n'


def query_timer(read):
    return r'''
typedef enum { TimerBasicInformation } TIMER_INFORMATION_CLASS;
typedef struct { struct { LARGE_INTEGER DueTime; BOOLEAN State; } KeTimer; } ETIMER, *PETIMER;
enum { TIMER_QUERY_STATE }; static void *ExTimerObjectType;
#define KeReadStateTimer(t) ((t)->State)
#define KeQuerySystemTime(t) ((t)->QuadPart = 100)
''' + structure(read, '_TIMER_BASIC_INFORMATION') + function(read('ntos/ex/extimer.c'), 'NtQueryTimer') + r'''
int main(void)
{
    ETIMER Timer = {{{500}, 0}};
    TIMER_BASIC_INFORMATION Output = {0};
    Object = &Timer;
    assert(NtQueryTimer(0, TimerBasicInformation, &Output, sizeof(Output), NULL) == STATUS_SUCCESS);
    assert(Output.TimeRemaining.QuadPart == 400 && !Output.SignalState);
    if (Check(&Output, sizeof(Output), offsetof(TIMER_BASIC_INFORMATION, SignalState) + 1, sizeof(Output))) return 1;
    Timer.KeTimer.State = 1;
    assert(NtQueryTimer(0, TimerBasicInformation, &Output, sizeof(Output), NULL) == STATUS_SUCCESS);
    assert(!Output.TimeRemaining.QuadPart && Output.SignalState == 1);
    return 0;
}
'''


def query_mutant(read):
    return r'''
typedef struct { HANDLE UniqueProcess, UniqueThread; } CLIENT_ID;
typedef enum { MutantBasicInformation, MutantOwnerInformation } MUTANT_INFORMATION_CLASS;
typedef struct { LONG Count; void *OwnerThread; BOOLEAN Abandoned; } KMUTANT, *PKMUTANT;
enum { MUTANT_QUERY_STATE }; static void *ExMutantObjectType; static char Current;
#define KeReadStateMutant(m) ((m)->Count)
#define KeGetCurrentThread() ((void *)&Current)
#define ExpQueryMutantOwner(m, c) (*(c) = (CLIENT_ID){(HANDLE)4, (HANDLE)8})
''' + structure(read, '_MUTANT_BASIC_INFORMATION') + structure(read, '_MUTANT_OWNER_INFORMATION') + \
        function(read('ntos/ex/exsemaphore.c'), 'NtQueryMutant') + r'''
int main(void)
{
    KMUTANT Mutant = {-1, &Current, 1};
    MUTANT_BASIC_INFORMATION Output = {0};
    MUTANT_OWNER_INFORMATION Owner = {0};
    Object = &Mutant;
    assert(NtQueryMutant(0, MutantOwnerInformation, &Owner, sizeof(Owner), NULL) == STATUS_SUCCESS);
    assert(Owner.ClientId.UniqueProcess == (HANDLE)4 && Owner.ClientId.UniqueThread == (HANDLE)8);
    assert(NtQueryMutant(0, MutantBasicInformation, &Output, sizeof(Output), NULL) == STATUS_SUCCESS);
    assert(Output.CurrentCount == -1 && Output.OwnedByCaller == 1 && Output.AbandonedState == 1);
    return Check(&Output, sizeof(Output), offsetof(MUTANT_BASIC_INFORMATION, AbandonedState) + 1, sizeof(Output));
}
'''


def cancel(name, arguments):
    return lambda read: r'''
typedef struct { int IrpList, IrpListLock; } ETHREAD, *PETHREAD, FILE_OBJECT, *PFILE_OBJECT;
typedef struct { PVOID FileObject, Match, Spare[2]; BOOLEAN SynchronousOnly, Other; } IOP_CANCEL_FILTER;
enum { THREAD_TERMINATE }; static void *PsThreadType, *IoFileObjectType;
#define PsGetCurrentProcess() NULL
#define PsGetCurrentThread() NULL
#define PsGetThreadProcess(t) NULL
#define IopCancelListIrps(l, k, f) TRUE
#define IopCancelProcessThreadIrps(p, f) TRUE
#define IopCancelFileIrps(f, m, t, p) TRUE
#define IopCancelThreadIrpsForFile(f, m) ((void)0)
#define IopIs32BitFileIo(f, m) FALSE
#define IopGetWow64IoStatusBlock(i) (i)
#define IopWriteIoStatusBlock(d, s, w) (*(d) = *(s))
''' + function(read('ntos/io/iomgr/iocancel.c'), name) + r'''
int main(void)
{
    FILE_OBJECT File = {0};
    IO_STATUS_BLOCK Output = {.Information = 5};
    Object = &File;
    assert(%s(%s) == STATUS_SUCCESS);
    assert(Output.Status == STATUS_SUCCESS && !Output.Information);
    return Check(&Output, sizeof(Output), sizeof(NTSTATUS), sizeof(PVOID));
}
''' % (name, arguments)


def completion(name, call, output):
    return lambda read: r'''
enum { IopCompletionPacketIrp, IopCompletionPacketMini, IopCompletionPacketWait, IO_COMPLETION_MODIFY_STATE };
typedef struct { LIST_ENTRY ListEntry; ULONG PacketType; PVOID KeyContext, ApcContext; NTSTATUS IoStatus; ULONG_PTR IoStatusInformation; } IOP_MINI_COMPLETION_PACKET, *PIOP_MINI_COMPLETION_PACKET;
typedef struct { union { LIST_ENTRY ListEntry; struct { LIST_ENTRY ListEntry; } Overlay; PVOID CompletionKey; } Tail; struct { struct { PVOID UserApcContext; } AsynchronousParameters; } Overlay; } IRP, *PIRP;
typedef struct _FILE_IO_COMPLETION_INFORMATION { PVOID KeyContext, ApcContext; IO_STATUS_BLOCK IoStatusBlock; } FILE_IO_COMPLETION_INFORMATION;
typedef int KQUEUE, *PKQUEUE;
static void *IoCompletionType;
static IOP_MINI_COMPLETION_PACKET Packet = {{0}, IopCompletionPacketMini, (PVOID)1, (PVOID)2, STATUS_ACCESS_DENIED, 7};
#define IopFinishPortIrp(i, f, b) ((void)0)
#define IopReleaseWaitCompletionPacket(p) ((void)0)
#define IopFreeMiniPacket(p) ((void)0)
#define KeRemoveQueue(q, m, t) (&Packet.ListEntry)
#define KiRemoveQueue(q, m, a, t) (&Packet.ListEntry)
''' + function(read('ntos/io/iomgr/iocompport.c'), 'IopUnpackCompletionEntry') + function(read('ntos/io/iomgr/iocompport.c'), name) + r'''
int main(void)
{
    PVOID Key = NULL, Context = NULL;
    IO_STATUS_BLOCK Output = {0};
    FILE_IO_COMPLETION_INFORMATION Entries[2] = {0};
    ULONG Removed = 2;
    Object = &Removed;
    assert(%s == STATUS_SUCCESS);
    assert(Removed == 2 && %s.Status == STATUS_ACCESS_DENIED && %s.Information == 7);
    return Check(&%s, sizeof(Output), sizeof(NTSTATUS), sizeof(PVOID));
}
''' % (call, output, output, output)


CASES = {
    'query_timer': query_timer,
    'query_mutant': query_mutant,
    'cancel_file': cancel('NtCancelIoFile', '0, &Output'),
    'cancel_file_request': cancel('NtCancelIoFileEx', '0, NULL, &Output'),
    'cancel_synchronous': cancel('NtCancelSynchronousIoFile', '0, NULL, &Output'),
    'remove_completion': completion('NtRemoveIoCompletion', 'NtRemoveIoCompletion(0, &Key, &Context, &Output, NULL)', 'Output'),
    'remove_completions': completion('NtRemoveIoCompletionEx', 'NtRemoveIoCompletionEx(0, Entries, 2, &Removed, NULL, FALSE)', 'Entries[1].IoStatusBlock'),
}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
options = parser.parse_args()
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(PREFIX + CASES[options.case](
        lambda name: (options.root / name).read_text(errors='replace').replace('\r\n', '\n')))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-ftrivial-auto-var-init=pattern',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
