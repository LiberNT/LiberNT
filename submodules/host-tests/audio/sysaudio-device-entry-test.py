# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that sysaudio refuses a virtual device or a pin without an audio device behind it
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#define IN
#define NTAPI
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define IO_NO_INCREMENT 0
typedef int NTSTATUS;
typedef unsigned int ULONG, ACCESS_MASK;
typedef unsigned char KIRQL;
typedef unsigned long ULONG_PTR;
typedef void *PVOID, *PKSPIN_CONNECT;
typedef int KSPIN_LOCK;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct _FILE_OBJECT { struct _FILE_OBJECT *RelatedFileObject; PVOID FsContext; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { PFILE_OBJECT FileObject; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; IO_STACK_LOCATION Stack; } IRP, *PIRP;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { LIST_ENTRY Entry; } KSAUDIO_DEVICE_ENTRY, *PKSAUDIO_DEVICE_ENTRY;
typedef struct { LIST_ENTRY KsAudioDeviceList; KSPIN_LOCK Lock; ULONG NumberOfKsAudioDevices; } SYSAUDIODEVEXT, *PSYSAUDIODEVEXT;
typedef struct { int Unused; } *PDISPATCH_CONTEXT;

static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Stack; }
static void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *o) { }
static void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL o) { }
static int Completions;
static void IoCompleteRequest(PIRP Irp, int Boost) { Completions++; }
static NTSTATUS SetIrpIoStatus(PIRP Irp, NTSTATUS Status, ULONG Length)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Length;
    return Status;
}
'''

MAIN = r'''
static int Checks, Failures;
static void Check(int Ok, const char *What)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s\n", What);
    }
}

int main(void)
{
    SYSAUDIODEVEXT Extension = { 0 };
    KSAUDIO_DEVICE_ENTRY First;
    FILE_OBJECT Filter = { NULL, NULL }, Pin = { &Filter, NULL };
    DEVICE_OBJECT Device = { &Extension };
    IRP Irp;
    NTSTATUS Status;

    Extension.KsAudioDeviceList.Flink = Extension.KsAudioDeviceList.Blink = &First.Entry;
    First.Entry.Flink = First.Entry.Blink = &Extension.KsAudioDeviceList;
    Extension.NumberOfKsAudioDevices = 2;

    memset(&Irp, 0, sizeof(Irp));
    Irp.Stack.FileObject = &Filter;
    Filter.FsContext = (PVOID)1;
    Status = SysAudioOpenVirtualDevice(&Irp, 1, &Extension);
    Check(Status != STATUS_SUCCESS && Filter.FsContext != NULL,
          "a virtual device that went away before it was looked up was opened with no audio device");

    memset(&Irp, 0, sizeof(Irp));
    Irp.Stack.FileObject = &Pin;
    Filter.FsContext = NULL;
    Status = PinCreateSlice(&Device, &Irp);
    Check(Status != STATUS_PENDING && !NT_SUCCESS(Status) && Completions == 1,
          "a pin was created on a sysaudio handle without an audio device");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?ms)^' + re.escape(name) + r'\([^;{]*?\)\n(?:/\*.*?\*/\n)?\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w ]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


def pin_slice(source):
    text = function(source, 'DispatchCreateSysAudioPin')
    text = text.replace('NTSTATUS\nNTAPI\nDispatchCreateSysAudioPin(', 'static NTSTATUS\nPinCreateSlice(', 1)
    start = text.index('    /* check for success */\n    if (!NT_SUCCESS(Status))\n')
    end = text.index('        return Status;\n    }\n', start) + len('        return Status;\n    }\n')
    return text[:end] + '    return DeviceEntry ? Status : STATUS_PENDING;\n}\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
sysaudio = options.root / 'drivers/wdm/audio/sysaudio'
read = lambda name: (sysaudio / name).read_text(errors='replace').replace('\r\n', '\n')
control = read('control.c')
code = PREFIX + function(control, 'GetListEntry') + function(control, 'SysAudioOpenVirtualDevice') + pin_slice(read('pin.c')) + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
