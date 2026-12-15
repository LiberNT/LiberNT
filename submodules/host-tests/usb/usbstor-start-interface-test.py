# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the USB storage driver starts a device only from an interface its configuration holds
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
#define OUT
#define NTAPI
#define TRUE 1
#define FALSE 0
#define DBG 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNIMPLEMENTED ((void)0)
#define ASSERT(x) do { if (!(x)) Fail("assertion " #x); } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define USB_INTERFACE_DESCRIPTOR_TYPE 4
#define USB_ENDPOINT_DESCRIPTOR_TYPE 5
#define USB_ENDPOINT_TYPE_MASK 3
#define USB_ENDPOINT_TYPE_BULK 2
#define USB_ENDPOINT_TYPE_INTERRUPT 3
#define USB_ENDPOINT_DIRECTION_IN(a) ((a) & 0x80)
#define USB_PROTOCOL_BULK 0x50
#define USB_SUBCLASS_UFI 0x04
#define USBSTOR_USB2_MAX_TRANSFER_LENGTH 0x10000
#define USBSTOR_USB3_MAX_TRANSFER_LENGTH 0x100000
#define USBD_CLIENT_CONTRACT_VERSION_602 0x602
#define USB_STOR_TAG 0
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef int32_t NTSTATUS;
typedef void *PVOID, *PIO_WORKITEM, *USBD_HANDLE;
#pragma pack(push, 1)
typedef struct { UCHAR bLength, bDescriptorType; } USB_COMMON_DESCRIPTOR, *PUSB_COMMON_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType; USHORT wTotalLength; UCHAR bNumInterfaces, bConfigurationValue, iConfiguration, bmAttributes, MaxPower; } USB_CONFIGURATION_DESCRIPTOR, *PUSB_CONFIGURATION_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints, bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface; } USB_INTERFACE_DESCRIPTOR, *PUSB_INTERFACE_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bEndpointAddress, bmAttributes; USHORT wMaxPacketSize; UCHAR bInterval; } USB_ENDPOINT_DESCRIPTOR, *PUSB_ENDPOINT_DESCRIPTOR;
#pragma pack(pop)
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { struct { NTSTATUS Status; } IoStatus; } IRP, *PIRP;
typedef struct { PDEVICE_OBJECT LowerDeviceObject; PIO_WORKITEM ResetDeviceWorkItem; USBD_HANDLE UsbdHandle; ULONG MaxTransferLength; PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor; PVOID DeviceDescriptor; UCHAR MaxLUN; ULONG InstanceCount; } FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static int Selected;
static PUSB_CONFIGURATION_DESCRIPTOR Config;
static int GUID_USB_CAPABILITY_STATIC_STREAMS;
static BOOLEAN IoForwardIrpSynchronously(PDEVICE_OBJECT d, PIRP i) { return TRUE; }
static PIO_WORKITEM IoAllocateWorkItem(PDEVICE_OBJECT d) { return d; }
static void USBSTOR_QueueInitialize(PFDO_DEVICE_EXTENSION e) { }
static NTSTATUS USBD_CreateHandle(PDEVICE_OBJECT d, PDEVICE_OBJECT l, ULONG v, ULONG t, USBD_HANDLE *h) { *h = d; return STATUS_SUCCESS; }
static NTSTATUS USBD_QueryUsbCapability(USBD_HANDLE h, PVOID g, ULONG l, PUCHAR b, ULONG *r) { return STATUS_NOT_SUPPORTED; }
static NTSTATUS USBSTOR_GetDescriptors(PDEVICE_OBJECT d) { ((PFDO_DEVICE_EXTENSION)d->DeviceExtension)->ConfigurationDescriptor = Config; return STATUS_SUCCESS; }
static NTSTATUS USBSTOR_SelectConfigurationAndInterface(PDEVICE_OBJECT d, PFDO_DEVICE_EXTENSION e) { Selected++; return STATUS_SUCCESS; }
static NTSTATUS USBSTOR_GetPipeHandles(PFDO_DEVICE_EXTENSION e) { return STATUS_SUCCESS; }
static NTSTATUS USBSTOR_GetMaxLUN(PDEVICE_OBJECT d, PFDO_DEVICE_EXTENSION e) { e->MaxLUN = 1; return STATUS_SUCCESS; }
static NTSTATUS USBSTOR_CreatePDO(PDEVICE_OBJECT d, UCHAR i) { return STATUS_SUCCESS; }
'''

MAIN = r'''
/* The descriptor ends where the page ends, and the next page cannot be touched */
static PUCHAR Place(const UCHAR *Bytes, size_t Size)
{
    long Page = sysconf(_SC_PAGESIZE);
    PUCHAR Pages = mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (Pages == MAP_FAILED || mprotect(Pages + Page, Page, PROT_NONE)) { printf("no guard page\n"); exit(2); }
    memcpy(Pages + Page - Size, Bytes, Size);
    ((PUSB_CONFIGURATION_DESCRIPTOR)(Pages + Page - Size))->wTotalLength = (USHORT)Size;
    return Pages + Page - Size;
}
#define PLACE(...) ({ static const UCHAR b[] = {__VA_ARGS__}; Place(b, sizeof(b)); })
#define CONFIG 9, 2, 0, 0, 1, 1, 0, 0x80, 50
#define INTERFACE(p) 9, 4, 0, 0, 2, 8, 6, p, 0
#define ENDPOINTS 7, 5, 0x81, 2, 0, 2, 0, 7, 5, 0x02, 2, 0, 2, 0

static NTSTATUS Start(PUCHAR Descriptor)
{
    static FDO_DEVICE_EXTENSION Extension;
    static DEVICE_OBJECT Fdo = {&Extension};
    static IRP Irp;
    Config = (PUSB_CONFIGURATION_DESCRIPTOR)Descriptor;
    return USBSTOR_FdoHandleStartDevice(&Fdo, &Extension, &Irp);
}

/* A bulk-only device starts as before */
static int BulkOnly(void)
{
    if (Start(PLACE(CONFIG, INTERFACE(0x50), ENDPOINTS)) != STATUS_SUCCESS || Selected != 1) Fail("does not start a bulk-only device");
    return 1;
}

/* Another protocol is still refused as not supported */
static int OtherProtocol(void)
{
    if (Start(PLACE(CONFIG, INTERFACE(0x62), ENDPOINTS)) != STATUS_NOT_SUPPORTED || Selected) Fail("does not refuse a device that is not bulk-only");
    return 1;
}

/* A configuration with no interface is refused without reading past it */
static int NoInterface(void)
{
    NTSTATUS Status = Start(PLACE(CONFIG));
    if (NT_SUCCESS(Status) || Status == STATUS_NOT_SUPPORTED || Selected) { printf("  status %08x\n", Status); Fail("starts a device whose configuration has no interface"); }
    return 1;
}

/* The interface is the one the configuration holds, also behind another descriptor */
static int DescriptorBeforeInterface(void)
{
    if (Start(PLACE(CONFIG, 5, 0x24, 1, 2, 3, INTERFACE(0x50), ENDPOINTS)) != STATUS_SUCCESS || Selected != 1) Fail("does not find the interface behind another descriptor");
    return 1;
}

static int Cases, Failures;
static void Case(const char *What, int (*Test)(void))
{
    int Result = 0;
    pid_t Child, Ended;
    fflush(stdout);
    Child = fork();
    if (!Child) { Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
    while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child) { printf("a case could not run\n"); exit(2); }
    Cases++;
    if (WIFEXITED(Result) && !WEXITSTATUS(Result)) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (reads past the end of the descriptors)" : "");
}

int main(void)
{
    Case("a bulk-only device", BulkOnly);
    Case("a device that is not bulk-only", OtherProtocol);
    Case("a configuration without an interface", NoInterface);
    Case("an interface behind another descriptor", DescriptorBeforeInterface);
    printf("%d cases, %d failed\n", Cases, Failures);
    return Failures != 0;
}
'''


def function(source, name, kind):
    match = re.search(r'\n' + kind + name + r'\(', source)
    if not match:
        raise SystemExit(f'{name} not found')
    start = match.start() + 1
    end = source.index('\n}\n', start) + 3
    return source[start:end]


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = Path(args.root)
scan = function((root / 'drivers/usb/usbstor/descriptor.c').read_text(), 'USBSTOR_ScanConfigurationDescriptor', r'NTSTATUS\nNTAPI\n')
start = function((root / 'drivers/usb/usbstor/fdo.c').read_text(), 'USBSTOR_FdoHandleStartDevice', r'NTSTATUS\n')

with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    (work / 'test.c').write_text(PREFIX + scan + start + MAIN)
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-g', '-w', '-o', str(work / 'test'), str(work / 'test.c')], check=True)
    raise SystemExit(subprocess.run([str(work / 'test')]).returncode)
