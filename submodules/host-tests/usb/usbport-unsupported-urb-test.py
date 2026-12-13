# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the USB port driver ends every request, also for URB functions it does not support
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
#define IN
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT1(...) ((void)0)
#define DPRINT_URB(...) ((void)0)
#define DPRINT_CORE(...) ((void)0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NOT_IMPLEMENTED ((NTSTATUS)0xC0000002)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_NOT_CONNECTED ((NTSTATUS)0xC000009D)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define USB_PORT_TAG 0
#define IO_NO_INCREMENT 0
typedef void *PVOID;
typedef uint8_t BOOLEAN;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef int32_t NTSTATUS, LONG, USBD_STATUS;
typedef struct { LONG DeviceHandleLock; } USBPORT_DEVICE_HANDLE, *PUSBPORT_DEVICE_HANDLE;
typedef struct { struct { USHORT Function; USBD_STATUS Status; PVOID UsbdDeviceHandle; ULONG UsbdFlags; } UrbHeader; struct { struct { PVOID Reserved8[8]; } hca; } UrbControlTransfer; } URB, *PURB;
typedef struct { struct { NTSTATUS Status; } IoStatus; int Marked; } IRP, *PIRP;
typedef struct { ULONG TimerFlags; int BadRequestIoCsq; } USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT FdoDevice; USBPORT_DEVICE_HANDLE DeviceHandle; } USBPORT_RHDEVICE_EXTENSION, *PUSBPORT_RHDEVICE_EXTENSION;
typedef PVOID PUSBPORT_TRANSFER;
'''

STUBS = r'''
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static USBPORT_DEVICE_EXTENSION Fdo;
static DEVICE_OBJECT FdoDevice = {&Fdo};
static USBPORT_RHDEVICE_EXTENSION RootHub = {&FdoDevice, {-1}};
static DEVICE_OBJECT RootHubDevice = {&RootHub};
static USBPORT_DEVICE_HANDLE Device = {-1};
static PUSBPORT_DEVICE_HANDLE Known = &Device;
static PURB Urb;
static PIRP Irp;
static int Completed, Rejected, Handled, Transfers;
static USBD_STATUS UrbStatus;
static NTSTATUS IrpStatus;

static LONG InterlockedIncrement(LONG *p) { return ++*p; }
static LONG InterlockedDecrement(LONG *p) { return --*p; }
static BOOLEAN USBPORT_ValidateDeviceHandle(PDEVICE_OBJECT f, PUSBPORT_DEVICE_HANDLE h) { return h == Known || h == &RootHub.DeviceHandle; }
static BOOLEAN USBPORT_HoldDeviceHandle(PDEVICE_OBJECT f, PUSBPORT_DEVICE_HANDLE h) { return USBPORT_ValidateDeviceHandle(f, h) && (++h->DeviceHandleLock, TRUE); }
#define IoMarkIrpPending(i) ((i)->Marked = 1)
/* The caller frees the IRP and the URB as soon as it gets them back */
static void GiveBack(void) { UrbStatus = Urb->UrbHeader.Status; IrpStatus = Irp->IoStatus.Status; mprotect(Urb, getpagesize(), PROT_NONE); mprotect(Irp, getpagesize(), PROT_NONE); }
static void IoCompleteRequest(PIRP i, int b) { if (i != Irp || Completed++) Fail("completes a request twice"); if (Device.DeviceHandleLock != -1 || RootHub.DeviceHandle.DeviceHandleLock != -1) Fail("completes a request and still holds the device"); GiveBack(); }
static void IoCsqInsertIrp(int *q, PIRP i, PVOID c) { if (!i->Marked || i->IoStatus.Status != STATUS_PENDING) Fail("the request was not marked pending"); Rejected++; GiveBack(); }
static void ExFreePoolWithTag(PVOID p, int t) { if (p != &Transfers) Fail("frees something that is no transfer"); Transfers--; }

/* What the routine for a function that is supported does */
enum { Succeeds, Fails, Pends };
static int Outcome, Refuses;
static NTSTATUS USBPORT_USBDStatusToNtStatus(PURB, USBD_STATUS);
static NTSTATUS Handle(void)
{
    if (Handled++) Fail("handles a request twice");
    if (Device.DeviceHandleLock + RootHub.DeviceHandle.DeviceHandleLock != -1) Fail("handles a request without holding the device");
    if (Outcome == Pends) { GiveBack(); return STATUS_PENDING; }
    return USBPORT_USBDStatusToNtStatus(Urb, Outcome == Fails ? USBD_STATUS_INVALID_PIPE_HANDLE : USBD_STATUS_SUCCESS);
}
static NTSTATUS USBPORT_ValidateURB(PDEVICE_OBJECT f, PIRP i, PURB u, BOOLEAN c, BOOLEAN n)
{
    u->UrbControlTransfer.hca.Reserved8[0] = &Transfers; u->UrbHeader.UsbdFlags |= USBD_FLAG_ALLOCATED_TRANSFER; Transfers++;
    return USBPORT_USBDStatusToNtStatus(u, Refuses ? USBD_STATUS_INVALID_PARAMETER : USBD_STATUS_SUCCESS);
}
#define USBPORT_HandleDataTransfers(u) Handle()
#define USBPORT_HandleVendorOrClass(i, u) Handle()
#define USBPORT_HandleGetSetDescriptor(i, u) Handle()
#define USBPORT_HandleGetStatus(i, u) Handle()
#define USBPORT_HandleSelectConfiguration(f, i, u) Handle()
#define USBPORT_HandleSelectInterface(f, i, u) Handle()
#define USBPORT_HandleGetConfiguration(u) Handle()
#define USBPORT_HandleGetInterface(u) Handle()
#define USBPORT_HandleOpenStaticStreams(f, u) Handle()
#define USBPORT_HandleCloseStaticStreams(f, u) Handle()
#define USBPORT_SyncResetPipeAndClearStall(f, i, u) Handle()
#define USBPORT_ResetPipe(f, i, u) Handle()
#define USBPORT_ClearStall(f, i, u) Handle()
#define USBPORT_AbortPipe(f, i, u) Handle()
#define USBPORT_HandleSetOrClearFeature(u) Handle()
#define USBPORT_HandleGetCurrentFrame(f, i, u) Handle()
#define USBPORT_HandleGetIsochPipeDelays(u) Handle()
'''

MAIN = r'''
static PVOID NewPage(void) { return mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); }
static NTSTATUS Returned;
static void Submit(int Function)
{
    Urb = NewPage(); Irp = NewPage();
    Completed = Rejected = Handled = 0;
    Urb->UrbHeader.Function = Function;
    Urb->UrbHeader.UsbdDeviceHandle = Known ? Known : (PVOID)&Device;
    Returned = USBPORT_HandleSubmitURB(&RootHubDevice, Irp, Urb);
}
static int Held(void) { return Device.DeviceHandleLock + 1 + RootHub.DeviceHandle.DeviceHandleLock + 1; }
/* The request was completed with this status in the URB, and the same error in the IRP and for the caller */
static int EndsWith(USBD_STATUS u, NTSTATUS s)
{
    if (!Completed) { printf("  the request is never completed\n"); if (Held()) printf("  the device stays held, so it can never be removed\n"); return 0; }
    if (UrbStatus != u || IrpStatus != s || Returned != s) { printf("  URB status %08x, IRP status %08x, returned %08x\n", UrbStatus, IrpStatus, Returned); return 0; }
    return !Rejected && !Held() && !Transfers;
}
static int NotSupported(int f) { Submit(f); return !Handled && EndsWith(USBD_STATUS_NOT_SUPPORTED, STATUS_NOT_SUPPORTED); }
static int Invalid(int f) { Submit(f); return !Handled && EndsWith(USBD_STATUS_INVALID_URB_FUNCTION, STATUS_INVALID_PARAMETER); }
static int TakeFrame(void) { return NotSupported(URB_FUNCTION_TAKE_FRAME_LENGTH_CONTROL); }
static int ReleaseFrame(void) { return NotSupported(URB_FUNCTION_RELEASE_FRAME_LENGTH_CONTROL); }
static int GetFrame(void) { return NotSupported(URB_FUNCTION_GET_FRAME_LENGTH); }
static int SetFrame(void) { return NotSupported(URB_FUNCTION_SET_FRAME_LENGTH); }
static int BulkChained(void) { return NotSupported(URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER_USING_CHAINED_MDL); }
static int IsoChained(void) { return NotSupported(URB_FUNCTION_ISOCH_TRANSFER_USING_CHAINED_MDL); }
static int OsDescriptor(void) { return Invalid(URB_FUNCTION_GET_MS_FEATURE_DESCRIPTOR); }
static int Reserved(void) { return Invalid(URB_FUNCTION_RESERVED_0X0016) && Invalid(URB_FUNCTION_RESERVE_0X001D) && Invalid(URB_FUNCTION_RESERVE_0X002B) && Invalid(URB_FUNCTION_RESERVE_0X002F) && Invalid(URB_FUNCTION_RESERVE_0X0033) && Invalid(URB_FUNCTION_RESERVE_0X0034); }
static int Unknown(void) { return Invalid(0x39) && Invalid(0x7fff) && Invalid(0xffff); }
static int UnknownSuspended(void) { Fdo.TimerFlags = USBPORT_TMFLAG_RH_SUSPENDED; return Invalid(0xffff); }
static int UnknownWithoutDevice(void) { Known = NULL; return Invalid(0xffff); }
static const int Supported[] = {URB_FUNCTION_SELECT_CONFIGURATION, URB_FUNCTION_SELECT_INTERFACE, URB_FUNCTION_ABORT_PIPE, URB_FUNCTION_GET_CURRENT_FRAME_NUMBER, URB_FUNCTION_CONTROL_TRANSFER, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, URB_FUNCTION_ISOCH_TRANSFER,
    URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE, URB_FUNCTION_SET_FEATURE_TO_DEVICE, URB_FUNCTION_GET_STATUS_FROM_DEVICE, URB_FUNCTION_VENDOR_DEVICE, URB_FUNCTION_CLASS_INTERFACE, URB_FUNCTION_SYNC_RESET_PIPE_AND_CLEAR_STALL, URB_FUNCTION_GET_CONFIGURATION,
    URB_FUNCTION_GET_INTERFACE, URB_FUNCTION_SYNC_RESET_PIPE, URB_FUNCTION_SYNC_CLEAR_STALL, URB_FUNCTION_OPEN_STATIC_STREAMS, URB_FUNCTION_CLOSE_STATIC_STREAMS};
#define EACH for (n = 0; n < sizeof(Supported) / sizeof(*Supported); n++)
static int Good(void) { unsigned n; EACH { Submit(Supported[n]); if (Handled != 1 || !EndsWith(USBD_STATUS_SUCCESS, STATUS_SUCCESS)) return 0; } return 1; }
static int Bad(void) { unsigned n; Outcome = Fails; EACH { Submit(Supported[n]); if (Handled != 1 || !EndsWith(USBD_STATUS_INVALID_PIPE_HANDLE, STATUS_INVALID_PARAMETER)) return 0; } return 1; }
/* Whoever completes the request later also releases the device */
static int Pending(void) { unsigned n; Outcome = Pends; EACH { Transfers = 0; Submit(Supported[n]); if (Handled != 1 || Completed || Rejected || Returned != STATUS_PENDING || Held() != 1) return 0; Device.DeviceHandleLock = -1; } return 1; }
static int NotValid(void) { Refuses = 1; Submit(URB_FUNCTION_CONTROL_TRANSFER); return !Handled && EndsWith(USBD_STATUS_INVALID_PARAMETER, STATUS_INVALID_PARAMETER); }
static int WaitsForFlush(void) { return Rejected == 1 && !Completed && !Handled && Returned == STATUS_PENDING && !Held(); }
static int Suspended(void) { Fdo.TimerFlags = USBPORT_TMFLAG_RH_SUSPENDED; Submit(URB_FUNCTION_CONTROL_TRANSFER); return WaitsForFlush(); }
static int WithoutDevice(void) { Known = NULL; Submit(URB_FUNCTION_CONTROL_TRANSFER); return WaitsForFlush(); }
/* Whatever the function is, the request ends, and the URB and the IRP agree whether it failed */
static int EachFunction(void)
{
    int f, Good = 1;
    for (f = 0; f <= 0xffff; f++)
    {
        Submit(f);
        if (Completed == 1 && !Held() && !Transfers && Returned == IrpStatus && !NT_SUCCESS(IrpStatus) == USBD_ERROR(UrbStatus) && NT_SUCCESS(IrpStatus) == Handled) { munmap(Urb, getpagesize()); munmap(Irp, getpagesize()); continue; }
        if (Good) printf("  function 0x%02x\n", f);
        Good = 0; Device.DeviceHandleLock = -1; Transfers = 0;
        if (f > 0x100) break;
    }
    return Good;
}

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
    int Result;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) { alarm(20); Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) || WEXITSTATUS(Result) > 1 ? " (uses memory that is not its own)" : "");
}
int main(void)
{
    Case("take control of the frame length", TakeFrame);
    Case("release control of the frame length", ReleaseFrame);
    Case("get the frame length", GetFrame);
    Case("set the frame length", SetFrame);
    Case("bulk transfer with chained MDLs", BulkChained);
    Case("isochronous transfer with chained MDLs", IsoChained);
    Case("Microsoft OS feature descriptor", OsDescriptor);
    Case("reserved functions", Reserved);
    Case("functions that do not exist", Unknown);
    Case("a function that does not exist while the root hub is suspended", UnknownSuspended);
    Case("a function that does not exist for a device that is gone", UnknownWithoutDevice);
    Case("each function ends", EachFunction);
    Case("supported functions that succeed", Good);
    Case("supported functions that fail", Bad);
    Case("supported functions that end later", Pending);
    Case("a request that is not valid", NotValid);
    Case("the root hub is suspended", Suspended);
    Case("the device is gone", WithoutDevice);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
port, usb = options.root / 'drivers/usb/usbport', options.root / 'sdk/include/psdk/usb.h'
header, urb, main, usb = (f.read_text(errors='replace').replace('\r\n', '\n') for f in (port / 'usbport.h', port / 'urb.c', port / 'usbport.c', usb))


def function(source, name):
    return 'static ' + re.search(r'^NTSTATUS\nNTAPI\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source, re.S | re.M).group(0)


code = [PREFIX] + re.findall(r'(?m)^#define (?:URB_FUNCTION_|USBD_STATUS_|USBD_ERROR).*$', usb)
code += re.findall(r'(?m)^#define (?:URB_FUNCTION_MAX|USBD_FLAG_ALLOCATED_TRANSFER|USBPORT_TMFLAG_RH_SUSPENDED)\b.*$', header)
code += [STUBS, function(main, 'USBPORT_USBDStatusToNtStatus'), function(urb, 'USBPORT_HandleSubmitURB'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
