# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that IcmpSendEcho and IcmpSendEcho2 allocate enough memory for the request they build
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define TRUE 1
#define FALSE 0
#define WINAPI
#define _In_
#define _In_opt_
#define _Out_
#define NTAPI
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_INVALID_PARAMETER 87
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_IO_PENDING 997
#define HEAP_ZERO_MEMORY 8
#define IOCTL_ICMP_ECHO_REQUEST 0x120000
#define CopyMemory memcpy
typedef void *PVOID, *LPVOID, *HANDLE;
typedef unsigned char BOOLEAN, *PUCHAR, UINT8;
typedef unsigned short WORD, UINT16;
typedef unsigned int ULONG, DWORD, UINT32;
typedef int NTSTATUS;
typedef uintptr_t ULONG_PTR;
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef void (*PIO_APC_ROUTINE)(PVOID, PIO_STATUS_BLOCK, ULONG);
'''

STUBS = r'''
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static DWORD LastError;
#define SetLastError(e) (LastError = (e))
#define RtlNtStatusToDosError(s) ((s) == STATUS_PENDING ? ERROR_IO_PENDING : 0)
#define GetProcessHeap() NULL

/* Each block ends right before memory that cannot be touched. The few bytes that align it must keep their value. */
static int Blocks, NoMemory;
static struct { PUCHAR Map, Data; size_t Size, MapSize; } Block[4];
static PVOID HeapAlloc(HANDLE Heap, DWORD Flags, size_t Size)
{
    size_t Page = getpagesize(), Used = (Size + 7) & ~(size_t)7, Map = (Used + Page - 1) / Page * Page;
    int n = 0;
    if (NoMemory) return NULL;
    while (Block[n].Map) n++;
    Block[n].Map = mmap(NULL, Map + Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    mprotect(Block[n].Map + Map, Page, PROT_NONE);
    Block[n].Data = Block[n].Map + Map - Used; Block[n].Size = Size; Block[n].MapSize = Map + Page;
    memset(Block[n].Data + Size, 0xa5, Used - Size);
    Blocks++;
    return Block[n].Data;
}
static int Find(PVOID p) { int n; for (n = 0; n < 4; n++) if (Block[n].Map && Block[n].Data == p) return n; Fail("frees memory that it did not allocate"); return 0; }
static void HeapFree(HANDLE Heap, DWORD Flags, PVOID p)
{
    int n = Find(p);
    size_t i;
    for (i = Block[n].Size; i % 8; i++) if (Block[n].Data[i] != 0xa5) Fail("writes past the end of its memory");
    munmap(Block[n].Map, Block[n].MapSize); Block[n].Map = NULL; Blocks--;
}

typedef struct { HANDLE Event; PIO_APC_ROUTINE ApcRoutine; PVOID ApcContext; IO_STATUS_BLOCK IoStatusBlock; } ICMP_ASYNC_CONTEXT, *PICMP_ASYNC_CONTEXT;
static ICMP_ASYNC_CONTEXT Async;
static PICMP_ASYNC_CONTEXT IcmpCreateAsyncContext(HANDLE e, PIO_APC_ROUTINE r, PVOID c) { Async.Event = e; return &Async; }
static void IcmpFreeAsyncContext(PICMP_ASYNC_CONTEXT c) { Fail("ends a request that is pending"); }
static int Events;
static HANDLE CreateEventW(PVOID a, int m, int s, PVOID n) { Events++; return &Events; }
static void CloseHandle(HANDLE h) { Events--; }
#define NtWaitForSingleObject(h, a, t) STATUS_SUCCESS

/* What the request has to look like when the driver gets it */
static UINT8 Data[65535];
static WORD DataSize;
static PVOID ReplyTo;
static DWORD ReplyRoom;
static PIP_OPTION_INFORMATION Sent;
static int Requests;
static NTSTATUS NtDeviceIoControlFile(HANDLE h, HANDLE e, PVOID r, PVOID c, PIO_STATUS_BLOCK s, ULONG Code, PVOID In, ULONG InSize, PVOID Out, ULONG OutSize)
{
    PICMP_ECHO_REQUEST q = In;
    PICMP_ECHO_REPLY a = Out;
    UINT8 Options = Sent ? Sent->OptionsSize : 0;
    Requests++;
    if (Out != ReplyTo || OutSize != ReplyRoom) Fail("gives the driver another reply buffer than the one of the caller");
    if (InSize > Block[Find(In)].Size) Fail("gives the driver more memory than it has");
    if (InSize < sizeof(*q) || q->OptionsOffset + q->OptionsSize > InSize || q->DataOffset + q->DataSize > InSize) Fail("the driver refuses the request");
    if (q->Address != 0x0100007f || q->Timeout != 1000 || q->HasOptions != (Sent != NULL)) Fail("wrong request");
    if (Sent && (q->Ttl != Sent->Ttl || q->Tos != Sent->Tos || q->Flags != Sent->Flags)) Fail("wrong option fields");
    if (q->OptionsSize != Options || (Options && memcmp((PUCHAR)In + q->OptionsOffset, Sent->OptionsData, Options))) Fail("wrong options");
    if (q->DataSize != DataSize || memcmp((PUCHAR)In + q->DataOffset, Data, DataSize)) Fail("wrong data");
    if (q->OptionsOffset < sizeof(*q) || q->DataOffset < q->OptionsOffset + Options) Fail("the parts of the request overlap");
    s->Status = STATUS_SUCCESS; s->Information = sizeof(*a);
    a->Status = 0; a->Reserved = 1;
    return STATUS_PENDING;
}
'''

MAIN = r'''
enum { Echo, Echo2, Echo2Event };
static UINT8 Options[255];
static union { uint64_t Align; UINT8 Bytes[200000]; } Reply;
static int Send(int How, WORD Size, int OptionsSize, DWORD ReplySize)
{
    IP_OPTION_INFORMATION o = {64, 1, IP_FLAG_DF, OptionsSize < 0 ? 0 : OptionsSize, Options};
    DWORD n;
    size_t i;
    for (i = 0; i < sizeof(Data); i++) Data[i] = (UINT8)(i * 7 + 1);
    for (i = 0; i < sizeof(Options); i++) Options[i] = (UINT8)(i * 5 + 3);
    ReplyTo = &Reply; ReplyRoom = ReplySize;
    DataSize = Size; Sent = OptionsSize < 0 ? NULL : &o; LastError = 0;
    if (How == Echo) n = IcmpSendEcho(&Reply, 0x0100007f, Data, Size, Sent, &Reply, ReplySize, 1000);
    else n = IcmpSendEcho2(&Reply, How == Echo2Event ? &Events : NULL, NULL, NULL, 0x0100007f, Data, Size, Sent, &Reply, ReplySize, 1000);
    if (Blocks || Events) Fail("keeps memory or an event");
    if (How == Echo2Event) return Requests == 1 && !n && LastError == ERROR_IO_PENDING;
    return Requests == 1 && n == 1 && !LastError;
}
/* The smallest reply buffer that both functions accept for this much data */
static DWORD Smallest(WORD Size) { return sizeof(ICMP_ECHO_REPLY) + (Size > sizeof(IO_STATUS_BLOCK) ? Size : sizeof(IO_STATUS_BLOCK)); }
static int How;
static int NoData(void) { return Send(How, 0, -1, Smallest(0)); }
static int NoOptions(void) { return Send(How, 32, -1, Smallest(32)); }
static int EmptyOptions(void) { return Send(How, 32, 0, Smallest(32)); }
static int AllOptions(void) { return Send(How, 32, 40, Smallest(32)); }
static int OnlyOptions(void) { return Send(How, 0, 40, Smallest(0)); }
static int LargeReply(void) { return Send(How, 32, 40, 100000); }
/* The driver refuses these, not the function */
static int TooManyOptions(void) { return Send(How, 32, 255, Smallest(32)); }
static int MuchData(void) { return Send(How, 60000, 40, Smallest(60000)); }
static int Largest(void) { return Send(How, 65535, 255, Smallest(65535)); }
static int EachSize(void)
{
    int Size, OptionsSize;
    for (Size = 0; Size < 48; Size++) for (OptionsSize = -1; OptionsSize < 60; OptionsSize++) { Requests = 0; if (!Send(How, Size, OptionsSize, Smallest(Size))) { printf("  %d bytes of data, %d of options\n", Size, OptionsSize); return 0; } }
    return 1;
}
static int OutOfMemory(void) { NoMemory = 1; return !Send(How, 32, 40, Smallest(32)) && !Requests && LastError == ERROR_NOT_ENOUGH_MEMORY; }
static int SmallReply(void) { return !Send(How, 32, -1, sizeof(ICMP_ECHO_REPLY) + 31) && !Requests && LastError == IP_GENERAL_FAILURE; }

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
    static const char *const Name[] = {"IcmpSendEcho", "IcmpSendEcho2", "IcmpSendEcho2 with an event"};
    for (How = Echo; How <= Echo2Event; How++)
    {
        int Result;
        pid_t Child;
        fflush(stdout);
        Child = fork();
        if (!Child) { alarm(20); Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
        Result = WaitForCase(Child);
        Cases++;
        if (!Result) continue;
        Failures++;
        printf("FAIL %s: %s%s\n", Name[How], What, WIFSIGNALED(Result) || WEXITSTATUS(Result) > 1 ? " (uses memory that is not its own)" : "");
    }
}
int main(void)
{
    Case("no data", NoData);
    Case("no options", NoOptions);
    Case("options without data", EmptyOptions);
    Case("40 bytes of options", AllOptions);
    Case("40 bytes of options and no data", OnlyOptions);
    Case("40 bytes of options and a large reply buffer", LargeReply);
    Case("255 bytes of options", TooManyOptions);
    Case("40 bytes of options and 60000 bytes of data", MuchData);
    Case("the most data and options that the parameters can hold", Largest);
    Case("each small size", EachSize);
    Case("out of memory", OutOfMemory);
    Case("the reply buffer is too small", SmallReply);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source, export = ((options.root / p).read_text(errors='replace').replace('\r\n', '\n') for p in ('dll/win32/iphlpapi/icmp.c', 'sdk/include/psdk/ipexport.h'))


def function(name):
    return re.search(r'^DWORD\nWINAPI\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source, re.S | re.M).group(0)


code = [PREFIX, 'typedef ULONG IPAddr;']
code += [re.search(r'^typedef struct ' + n + r'\n.*?^\} \w+, \*\w+;$', export, re.S | re.M).group(0) for n in ('ip_option_information', 'icmp_echo_request', 'icmp_echo_reply')]
code += re.findall(r'(?m)^#define IP_\w+ .*$', export) + [STUBS, function('IcmpSendEcho2'), function('IcmpSendEcho'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
