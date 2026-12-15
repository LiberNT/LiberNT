# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check how the WaveRT pin compares a new data format, the size it trusts, and its reads of the caller's buffers
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csetjmp>
#include <csignal>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define NTAPI
#define IN
#define DPRINT(...)
#define UNIMPLEMENTED_ONCE
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define IO_NO_INCREMENT 0
#define NonPagedPool 0
#define TAG_PORTCLASS 0
#define UserMode 1
#define EXCEPTION_EXECUTE_HANDLER 1
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
/* Structured exception handling, with a fault on an inaccessible page as the exception */
static sigjmp_buf SehJump;
static volatile int SehArmed;
static void SehSignal(int Signal)
{
    if (SehArmed)
    {
        SehArmed = 0;
        siglongjmp(SehJump, 1);
    }
    signal(Signal, SIG_DFL);
    raise(Signal);
}
#define _SEH2_TRY { if (!sigsetjmp(SehJump, 1)) { SehArmed = 1;
#define _SEH2_EXCEPT(x) SehArmed = 0; } else {
#define _SEH2_END } }
#define _SEH2_GetExceptionCode() STATUS_ACCESS_VIOLATION
#define min(a, b) ((a) < (b) ? (a) : (b))
#define IOCTL_KS_PROPERTY 1
#define IOCTL_KS_ENABLE_EVENT 2
#define IOCTL_KS_DISABLE_EVENT 3
#define IOCTL_KS_HANDSHAKE 4
#define IOCTL_KS_METHOD 5
#define KSPROPERTY_CONNECTION_STATE 0
#define KSPROPERTY_CONNECTION_DATAFORMAT 3
#define KSPROPERTY_TYPE_GET 1
#define KSPROPERTY_TYPE_SET 2
#define COMPLETED_STATUS ((NTSTATUS)0x7EEDF00D)
typedef int NTSTATUS;
typedef unsigned int ULONG;
typedef unsigned long ULONG_PTR;
typedef unsigned short USHORT;
typedef void *PVOID, *PDEVICE_OBJECT;
typedef struct { unsigned char b[16]; } GUID;
typedef struct { GUID Set; ULONG Id; ULONG Flags; } KSPROPERTY, *PKSPROPERTY;
typedef enum { KSSTATE_STOP, KSSTATE_ACQUIRE, KSSTATE_PAUSE, KSSTATE_RUN } KSSTATE, *PKSSTATE;
typedef struct { ULONG FormatSize, Flags, SampleSize, Reserved; GUID MajorFormat, SubFormat, Specifier; } KSDATAFORMAT, *PKSDATAFORMAT;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; PVOID UserBuffer; char RequestorMode; } IRP, *PIRP;
typedef struct { struct { struct { ULONG OutputBufferLength, InputBufferLength, IoControlCode; PVOID Type3InputBuffer; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { ULONG FilterPropertySetCount; PVOID FilterPropertySet; } SUBDEVICE_DESCRIPTOR, *PSUBDEVICE_DESCRIPTOR;
static const GUID KSPROPSETID_Connection = { { 0x1d, 0x58, 0xc6, 0x1d } };

static IO_STACK_LOCATION Stack;
static int Allocations, Completions;
static NTSTATUS EventStatus, FormatStatus;
static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Stack; }
static void IoCompleteRequest(PIRP Irp, int Boost)
{
    Completions++;
    Irp->IoStatus.Status = COMPLETED_STATUS;
}
static bool IsEqualGUIDAligned(const GUID &A, const GUID &B) { return !memcmp(&A, &B, sizeof(GUID)); }
static PVOID AllocateItem(int Pool, size_t Size, ULONG Tag) { Allocations++; return calloc(1, Size); }
static void FreeItem(PVOID Item, ULONG Tag) { Allocations--; free(Item); }
static size_t RtlCompareMemory(const void *A, const void *B, size_t Length)
{
    size_t i = 0;
    while (i < Length && ((const unsigned char *)A)[i] == ((const unsigned char *)B)[i])
        i++;
    return i;
}
#define RtlMoveMemory(d, s, n) memmove((d), (s), (n))
static NTSTATUS PcHandlePropertyWithTable(PIRP Irp, ULONG Count, PVOID Set, PSUBDEVICE_DESCRIPTOR Descriptor) { return STATUS_NOT_FOUND; }
static NTSTATUS PcHandleEnableEventWithTable(PIRP Irp, PSUBDEVICE_DESCRIPTOR Descriptor) { return EventStatus; }
static NTSTATUS PcHandleDisableEventWithTable(PIRP Irp, PSUBDEVICE_DESCRIPTOR Descriptor) { return EventStatus; }
static NTSTATUS KsDefaultDeviceIoCompletion(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return STATUS_SUCCESS; }

struct STREAM
{
    NTSTATUS SetState(KSSTATE State) { return STATUS_SUCCESS; }
    NTSTATUS SetFormat(PKSDATAFORMAT Format) { return FormatStatus; }
};

class CPortPinWaveRT
{
public:
    STREAM *m_Stream;
    KSSTATE m_State;
    PKSDATAFORMAT m_Format;
    PSUBDEVICE_DESCRIPTOR m_Descriptor;
    NTSTATUS HandleKsProperty(PIRP Irp);
};
'''

MAIN = r'''
static int Checks, Failures;
static void Check(bool Ok, const char *What)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s\n", What);
    }
}

struct WAVE_FORMAT
{
    KSDATAFORMAT DataFormat;
    unsigned char WaveFormatEx[18];
};

static NTSTATUS SetFormatLength(CPortPinWaveRT *Pin, PKSDATAFORMAT Format, ULONG Length)
{
    KSPROPERTY Property = { KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET };
    IRP Irp = {};

    FormatStatus = STATUS_SUCCESS;
    Irp.UserBuffer = Format;
    Stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_KS_PROPERTY;
    Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(Property);
    Stack.Parameters.DeviceIoControl.OutputBufferLength = Length;
    Stack.Parameters.DeviceIoControl.Type3InputBuffer = &Property;
    return Pin->HandleKsProperty(&Irp);
}

/* The caller's buffer ends at an inaccessible page, as a probed buffer of that length may */
static PKSDATAFORMAT CallerBuffer(ULONG Length)
{
    size_t Page = getpagesize();
    char *Pages = (char *)mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    mprotect(Pages + Page, Page, PROT_NONE);
    return (PKSDATAFORMAT)memset(Pages + Page - Length, 0, Length);
}

static int Child(ULONG Length, ULONG Claimed)
{
    PKSDATAFORMAT Current = (PKSDATAFORMAT)calloc(1, sizeof(KSDATAFORMAT));
    SUBDEVICE_DESCRIPTOR Descriptor = {};
    STREAM Stream;
    CPortPinWaveRT Pin = {};
    PKSDATAFORMAT Format = CallerBuffer(Length < sizeof(ULONG) ? sizeof(ULONG) : Length);

    Pin.m_Descriptor = &Descriptor;
    Pin.m_Stream = &Stream;
    Current->FormatSize = sizeof(KSDATAFORMAT);
    Pin.m_Format = Current;
    Format->FormatSize = Claimed;
    return NT_SUCCESS(SetFormatLength(&Pin, Format, Length)) || Pin.m_Format != Current ? 2 : 0;
}

static void Run(ULONG Length, ULONG Claimed, const char *What)
{
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(Child(Length, Claimed));
    waitpid(Pid, &Status, 0);
    Check(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, What);
}

/* A user-mode request whose buffers the I/O manager probed, and which the caller then made inaccessible */
static char *Unmapped(void)
{
    size_t Page = getpagesize();
    char *Block = (char *)mmap(NULL, Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    memset(Block, 0, Page);
    mprotect(Block, Page, PROT_NONE);
    return Block;
}

static int UnmappedChild(int Case)
{
    static KSPROPERTY Property;
    PKSDATAFORMAT Current = (PKSDATAFORMAT)calloc(1, sizeof(KSDATAFORMAT));
    SUBDEVICE_DESCRIPTOR Descriptor = {};
    STREAM Stream;
    CPortPinWaveRT Pin = {};
    IRP Irp = {};
    NTSTATUS Status;

    Pin.m_Descriptor = &Descriptor;
    Pin.m_Stream = &Stream;
    Current->FormatSize = sizeof(KSDATAFORMAT);
    Pin.m_Format = Current;
    Property.Set = KSPROPSETID_Connection;
    Property.Id = Case == 2 ? KSPROPERTY_CONNECTION_STATE : KSPROPERTY_CONNECTION_DATAFORMAT;
    Property.Flags = Case == 3 ? KSPROPERTY_TYPE_GET : KSPROPERTY_TYPE_SET;
    Irp.RequestorMode = UserMode;
    Irp.UserBuffer = Case == 0 ? calloc(1, sizeof(KSDATAFORMAT)) : Unmapped();
    Stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_KS_PROPERTY;
    Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(KSPROPERTY);
    Stack.Parameters.DeviceIoControl.OutputBufferLength = sizeof(KSDATAFORMAT);
    Stack.Parameters.DeviceIoControl.Type3InputBuffer = Case == 0 ? (PVOID)Unmapped() : (PVOID)&Property;
    Status = Pin.HandleKsProperty(&Irp);
    return Status == STATUS_ACCESS_VIOLATION && Completions == 1 && Pin.m_Format == Current ? 0 : 2;
}

static void RunUnmapped(int Case, const char *What)
{
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(UnmappedChild(Case));
    waitpid(Pid, &Status, 0);
    Check(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, What);
}

static NTSTATUS SetFormat(CPortPinWaveRT *Pin, PKSDATAFORMAT Format)
{
    KSPROPERTY Property = { KSPROPSETID_Connection, KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET };
    IRP Irp = {};

    FormatStatus = STATUS_SUCCESS;
    Irp.UserBuffer = Format;
    Stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_KS_PROPERTY;
    Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(Property);
    Stack.Parameters.DeviceIoControl.OutputBufferLength = Format->FormatSize;
    Stack.Parameters.DeviceIoControl.Type3InputBuffer = &Property;
    return Pin->HandleKsProperty(&Irp);
}

int main()
{
    PKSDATAFORMAT Current = (PKSDATAFORMAT)calloc(1, sizeof(KSDATAFORMAT));
    SUBDEVICE_DESCRIPTOR Descriptor = {};
    STREAM Stream;
    CPortPinWaveRT Pin = {};
    WAVE_FORMAT Wave = {};
    PKSDATAFORMAT Before;

    Pin.m_Descriptor = &Descriptor;
    Pin.m_Stream = &Stream;
    Current->FormatSize = sizeof(KSDATAFORMAT);
    Current->SampleSize = 2;
    Pin.m_Format = Current;

    Wave.DataFormat.FormatSize = sizeof(Wave);
    Wave.DataFormat.SampleSize = 4;
    Check(SetFormat(&Pin, &Wave.DataFormat) == STATUS_SUCCESS && Pin.m_Format != Current &&
          Pin.m_Format->FormatSize == sizeof(Wave) && Pin.m_Format->SampleSize == 4,
          "a format of another size was reported as set but not applied");

    Before = (PKSDATAFORMAT)calloc(1, sizeof(Wave));
    memcpy(Before, &Wave, sizeof(Wave));
    Pin.m_Format = Before;
    Allocations = 0;
    Check(SetFormat(&Pin, &Wave.DataFormat) == STATUS_SUCCESS && Pin.m_Format == Before && Allocations == 0,
          "the format the pin already has was set again");

    Run(sizeof(ULONG), sizeof(Wave), "a format was read from a buffer shorter than KSDATAFORMAT");
    Run(sizeof(KSDATAFORMAT), sizeof(Wave), "a format was copied for more bytes than the caller's buffer holds");
    Run(sizeof(Wave), sizeof(ULONG), "a format shorter than KSDATAFORMAT was accepted");

    signal(SIGSEGV, SehSignal);
    signal(SIGBUS, SehSignal);
    Completions = 0;
    RunUnmapped(0, "a property unmapped after the probe was read without exception handling");
    RunUnmapped(1, "a data format unmapped after the probe was read without exception handling");
    RunUnmapped(2, "a state unmapped after the probe was read without exception handling");
    RunUnmapped(3, "a data format buffer unmapped after the probe was written without exception handling");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\n\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_]\w*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cxx', required=True)
options = parser.parse_args()
source = (options.root / 'drivers/wdm/audio/backpln/portcls/pin_wavert.cpp').read_text(errors='replace').replace('\r\n', '\n')
code = PREFIX + function(source, 'CPortPinWaveRT::HandleKsProperty') + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.cpp', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cxx, '-std=gnu++17', '-w', '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
