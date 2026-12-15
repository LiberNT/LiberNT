# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Mouse devices that the class driver cannot add
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r"""
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wchar.h>
#define IN
#define OUT
#define OPTIONAL
#define NTAPI
#define VOID void
#define TRUE 1
#define FALSE 0
#define TRACE_(...) ((void)0)
#define WARN_(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_SHARING_VIOLATION ((NTSTATUS)0xC0000043)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_TOO_MANY_NAMES ((NTSTATUS)0xC00000CD)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xC000000E)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035)
#define STATUS_DEVICE_NOT_CONNECTED ((NTSTATUS)0xC000009D)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define UNICODE_NULL ((WCHAR)0)
#define KeInitializeEvent(e, t, s) ((void)(e))
#define KeInitializeSpinLock(l) (*(l) = 0)
#define KeAcquireSpinLock(l, i) do { if ((*(l))++) Fail("a lock is taken twice"); *(i) = 0; } while (0)
#define KeReleaseSpinLock(l, i) ((void)(i), (*(l))--)
#define IoSetStartIoAttributes(d, a, b) ((void)0)
#define IoRegisterDeviceInterface(p, g, r, n) STATUS_SUCCESS
#define ClassCompletePendingRead(d, f, s) ((void)(d)->DeviceExtension)
#define ClassCallback NULL
#define RTL_REGISTRY_DEVICEMAP 4
#define REG_SZ 1
#define FILE_DEVICE_KEYBOARD 11
#define FILE_DEVICE_MOUSE 15
#define FILE_DEVICE_SECURE_OPEN 0x100
enum { PagedPool, NonPagedPool, NotificationEvent, Suspended, KernelMode };
enum { DO_BUFFERED_IO = 4, DO_DIRECT_IO = 16, DO_DEVICE_INITIALIZING = 128, DO_POWER_PAGABLE = 8192 };
enum { IOCTL_INTERNAL_MOUSE_CONNECT = 1, IOCTL_INTERNAL_MOUSE_DISCONNECT };
typedef void *PVOID, *HANDLE;
typedef uint8_t BOOLEAN, KIRQL;
typedef int8_t CCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef size_t SIZE_T;
typedef wchar_t WCHAR, *PWSTR;
typedef const wchar_t *LPCWSTR, *PCWSTR;
typedef int KEVENT, SYSTEM_POWER_STATE, KSPIN_LOCK, *PKSPIN_LOCK;
typedef struct { int Data[6]; } MOUSE_INPUT_DATA, *PMOUSE_INPUT_DATA;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { NTSTATUS Status; } IO_STATUS_BLOCK;
typedef struct { int Code; } *PIRP;
typedef struct { PVOID Extension; } DRIVER_OBJECT, *PDRIVER_OBJECT;
typedef struct _DEVICE_OBJECT {
    PVOID DeviceExtension; PDRIVER_OBJECT DriverObject; struct _DEVICE_OBJECT *AttachedDevice;
    ULONG Flags, DeviceType, Characteristics; CCHAR StackSize; int References, Deleted;
} DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT ClassDeviceObject; PVOID ClassService; } CONNECT_DATA;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static int Blocks, Allocations, FailAllocation, Creations, FailCreation, NoAttach, NoRequest, Refuse, Connected, Connects, Names;
static DEVICE_OBJECT Device[8], Pdo[2];
static int Devices;
static PVOID ExAllocatePoolWithTag(int Pool, SIZE_T Size, ULONG Tag)
{
    if (++Allocations == FailAllocation) return NULL;
    Blocks++;
    return memset(malloc(Size), 0xAA, Size);
}
static VOID ExFreePoolWithTag(PVOID Block, ULONG Tag) { Blocks--; free(Block); }
static PVOID IoGetDriverObjectExtension(PDRIVER_OBJECT Driver, PVOID Id) { return Driver->Extension; }
static NTSTATUS IoCreateDevice(PDRIVER_OBJECT Driver, ULONG Size, PUNICODE_STRING Name, ULONG Type, ULONG Characteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *Object)
{
    if (++Creations == FailCreation) return STATUS_INSUFFICIENT_RESOURCES;
    *Object = &Device[Devices++];
    **Object = (DEVICE_OBJECT){.DeviceExtension = malloc(Size), .DriverObject = Driver, .StackSize = 1, .References = 1, .Flags = DO_DEVICE_INITIALIZING};
    memset((*Object)->DeviceExtension, 0xAA, Size);
    return STATUS_SUCCESS;
}
static VOID ObReferenceObject(PDEVICE_OBJECT Object) { Object->References++; }
static VOID ObDereferenceObject(PDEVICE_OBJECT Object)
{
    if (!--Object->References && !Object->Deleted) Fail("a reference is given back that was not taken");
}
static VOID IoDeleteDevice(PDEVICE_OBJECT Object)
{
    if (Object->Deleted++) Fail("a device is deleted twice");
    for (int n = 0; n < 2; n++) if (Pdo[n].AttachedDevice == Object) Fail("a device is deleted that is still attached");
    ObDereferenceObject(Object);
}
static NTSTATUS IoAttachDeviceToDeviceStackSafe(PDEVICE_OBJECT Source, PDEVICE_OBJECT Target, PDEVICE_OBJECT *Below)
{
    *Below = NULL;
    if (NoAttach) return STATUS_NO_SUCH_DEVICE;
    Target->AttachedDevice = Source;
    *Below = Target;
    return STATUS_SUCCESS;
}
static VOID IoDetachDevice(PDEVICE_OBJECT Target) { Target->AttachedDevice = NULL; }
static PIRP IoBuildDeviceIoControlRequest(int Code, PDEVICE_OBJECT Target, PVOID In, ULONG InSize, PVOID Out, ULONG OutSize, BOOLEAN Internal, KEVENT *Event, IO_STATUS_BLOCK *Status)
{
    static struct { int Code; } Request;
    if (NoRequest) return NULL;
    Request.Code = Code;
    return (PIRP)&Request;
}
static NTSTATUS IoCallDriver(PDEVICE_OBJECT Object, PIRP Irp)
{
    if (Irp->Code == IOCTL_INTERNAL_MOUSE_CONNECT)
    {
        if (++Connects == Refuse) return STATUS_SHARING_VIOLATION;
        Connected++;
    }
    else if (--Connected < 0 || Connects == Refuse) Fail("a disconnect is sent, but the connection was refused");
    return STATUS_SUCCESS;
}
static VOID KeWaitForSingleObject(PVOID Object, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout) { Fail("a request that is complete is waited for"); }
static VOID InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static VOID RemoveEntryList(PLIST_ENTRY Entry)
{
    if (!Entry->Flink) Fail("an entry is taken off a list that it was never on");
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}
static VOID ExInterlockedInsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry, PKSPIN_LOCK Lock)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}
static NTSTATUS RtlAppendUnicodeToString(PUNICODE_STRING String, PCWSTR Text)
{
    memcpy((char *)String->Buffer + String->Length, Text, wcslen(Text) * sizeof(WCHAR));
    String->Length += wcslen(Text) * sizeof(WCHAR);
    return STATUS_SUCCESS;
}
static NTSTATUS RtlAppendUnicodeStringToString(PUNICODE_STRING String, PUNICODE_STRING Text) { return RtlAppendUnicodeToString(String, Text->Buffer); }
static int _swprintf(PWSTR Buffer, PCWSTR Format, ULONG Value) { Buffer[0] = L'0' + Value; Buffer[1] = 0; return 1; }
/* The value is named after the device */
static NTSTATUS RtlWriteRegistryValue(ULONG Where, PCWSTR Path, PCWSTR Name, ULONG Type, PVOID Data, ULONG Size) { Names++; return STATUS_SUCCESS; }
static NTSTATUS RtlDeleteRegistryValue(ULONG Where, PCWSTR Path, PCWSTR Name)
{
    if (wcsncmp(Name, L"\\Device\\", 8)) Fail("the name in the registry is not read from a class device");
    Names--;
    return STATUS_SUCCESS;
}
"""

MAIN = r"""
static CLASS_DRIVER_EXTENSION Extension;
static DRIVER_OBJECT Driver = {&Extension};
static NTSTATUS Add(int n)
{
    Pdo[n] = (DEVICE_OBJECT){.StackSize = 1, .References = 1};
    return ClassAddDevice(&Driver, &Pdo[n]);
}
/* Works: how many mouse devices work in the end */
static void Check(int Works)
{
    int Left = 0, Attached = 0, Classes = Extension.ConnectMultiplePorts ? 1 : Works;
    for (int n = 0; n < Devices; n++)
    {
        Left += !Device[n].Deleted;
        if (Device[n].Deleted && Device[n].References) Fail("a deleted device is still referenced");
    }
    for (int n = 0; n < 2; n++) Attached += Pdo[n].AttachedDevice != NULL;
    if (Attached != Works) Fail("the number of attached devices is wrong");
    if (Left != Works + Classes) Fail("a device is left behind, or one is missing");
    if (Names != Classes) Fail("the names in the registry are not those of the class devices");
    if (Blocks != 2 * Classes) Fail("memory is left behind, or given back too early");
    if (Extension.ConnectMultiplePorts)
    {
        PCLASS_DEVICE_EXTENSION Class = Extension.MainClassDeviceObject->DeviceExtension;
        PLIST_ENTRY Entry;
        for (Entry = Class->ListHead.Flink; Entry != &Class->ListHead; Entry = Entry->Flink) Works--;
        if (Works || Class->ListSpinLock) Fail("the list of the class device is wrong");
    }
}
static void Start(int Multiple)
{
    int Creation = FailCreation, Allocation = FailAllocation;
    /* The class device that all share is made before anything fails */
    FailCreation = FailAllocation = 0;
    Extension.DataQueueSize = 100;
    Extension.DeviceBaseName = (UNICODE_STRING){sizeof(L"Class") - sizeof(WCHAR), sizeof(L"Class"), L"Class"};
    Extension.ConnectMultiplePorts = Multiple;
    if (Multiple && !NT_SUCCESS(CreateClassDeviceObject(&Driver, &Extension.MainClassDeviceObject))) Fail("no class device");
    Creations = Allocations = 0;
    FailCreation = Creation;
    FailAllocation = Allocation;
}
static void Works(int Multiple)
{
    Start(Multiple);
    if (!NT_SUCCESS(Add(0)) || !NT_SUCCESS(Add(1))) Fail("a device is not added");
    Check(2);
}
static void Removed(int Multiple)
{
    Works(Multiple);
    DestroyPortDriver(Pdo[0].AttachedDevice);
    if (Connected != 2) Fail("the number of connections is wrong");
    Check(1);
}
static void Fails(int Multiple)
{
    Start(Multiple);
    if (NT_SUCCESS(Add(0))) Fail("a failure is not reported");
    Check(0);
}
static void NotAttached(int Multiple) { NoAttach = 1; Fails(Multiple); }
static void NotConnected(int Multiple) { NoRequest = 1; Fails(Multiple); }
static void Refused(int Multiple)
{
    Refuse = 1;
    Start(Multiple);
    if (!NT_SUCCESS(Add(0))) Fail("a device whose port refuses the connection is not added");
    Check(1);
    DestroyPortDriver(Pdo[0].AttachedDevice);
    Check(0);
}
static void SecondRefused(int Multiple)
{
    Refuse = 2;
    Start(Multiple);
    if (!NT_SUCCESS(Add(0)) || !NT_SUCCESS(Add(1))) Fail("a device is not added");
    if (Connected != 1) Fail("the device that works is not connected any more");
    Check(2);
    DestroyPortDriver(Pdo[1].AttachedDevice);
    if (Connected != 1) Fail("the device that works is not connected any more");
    Check(1);
}
static void NoPort(int Multiple) { FailCreation = 1; Fails(Multiple); }
static void NoName(int Multiple) { FailAllocation = 1; Fails(Multiple); }
static void NoClass(int Multiple) { FailCreation = 2; Fails(Multiple); }
static void NoQueue(int Multiple) { FailAllocation = 2; Fails(Multiple); }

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
static void Case(const char *What, void (*Test)(int), int Multiple)
{
    int Result;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        Test(Multiple);
        _exit(0);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s, %s%s\n", Multiple ? "one class device for all" : "a class device each", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
int main(void)
{
    for (int Multiple = 0; Multiple < 2; Multiple++)
    {
        Case("two devices", Works, Multiple);
        Case("a device is removed", Removed, Multiple);
        Case("no port device", NoPort, Multiple);
        Case("cannot be attached", NotAttached, Multiple);
        Case("no memory to connect", NotConnected, Multiple);
        Case("connection refused", Refused, Multiple);
        Case("second connection refused", SecondRefused, Multiple);
    }
    Case("no memory for the name", NoName, 0);
    Case("no class device", NoClass, 0);
    Case("no memory for the queue", NoQueue, 0);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
"""

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'drivers/input/mouclass'
header, source = ((folder / name).read_text(encoding='latin-1').replace('\r\n', '\n') for name in ('mouclass.h', 'mouclass.c'))


def structure(name):
    return re.search(r'(?m)^typedef (?:struct|enum) ?_?' + name + r'\n\{.*?^\}[^;]*;\n', header, re.S).group(0)


def function(name):
    return re.search(r'(?m)^static (?:VOID|NTSTATUS)(?: NTAPI)?\n' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


state = re.search(r'(?ms)^typedef enum\n\{.*?^\} PORT_DEVICE_STATE;\n', header).group(0)
code = [PREFIX, '#define CLASS_TAG 0\n', state]
code += [structure(name) for name in ('CLASS_DRIVER_EXTENSION', 'COMMON_DEVICE_EXTENSION', 'PORT_DEVICE_EXTENSION', 'CLASS_DEVICE_EXTENSION')]
code += [function(name) for name in ('CreateClassDeviceObject', 'ConnectPortDriver')]
# Older sources have the disconnect in a routine of its own
code += [function(name) for name in ('DisconnectPortDriver',) if '\n' + name + '(' in source]
code += [function(name) for name in ('DestroyPortDriver', 'ClassAddDevice')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
