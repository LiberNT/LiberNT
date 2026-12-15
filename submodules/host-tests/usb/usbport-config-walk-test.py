# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the USB port driver walks a configuration descriptor only inside its total length
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stddef.h>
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
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define ASSERT(x) do { if (!(x)) Fail("assertion " #x); } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define NonPagedPool 0
#define USB_PORT_TAG 0
#define USB_ENDPOINT_DESCRIPTOR_TYPE 5
#define USB_INTERFACE_DESCRIPTOR_TYPE 4
#define USB_SUPERSPEED_ENDPOINT_COMPANION_DESCRIPTOR_TYPE 0x30
#define USB_ENDPOINT_TYPE_MASK 3
#define USB_REQUEST_SET_INTERFACE 11
#define BMREQUEST_HOST_TO_DEVICE 0
#define BMREQUEST_STANDARD 0
#define BMREQUEST_TO_INTERFACE 1
#define URB_FUNCTION_SYNC_RESET_PIPE_AND_CLEAR_STALL 0x1E
#define USBD_PF_CHANGE_MAX_PACKET 1
#define PIPE_HANDLE_FLAG_CLOSED 1
#define PIPE_HANDLE_FLAG_NULL_PACKET_SIZE 2
#define USBD_STATUS(s) ((ULONG)(s) & 0x0FFFFFFFL)
#define USBD_SUCCESS(s) ((USBD_STATUS)(s) >= 0)
#define USBD_STATUS_SUCCESS ((USBD_STATUS)0)
#define USBD_STATUS_STALL_PID ((USBD_STATUS)0xC0000004L)
#define USBD_STATUS_INVALID_PIPE_HANDLE ((USBD_STATUS)0x80000600L)
#define USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR ((USBD_STATUS)0xC0000F00L)
#define USBD_STATUS_INSUFFICIENT_RESOURCES ((USBD_STATUS)0xC0001000L)
#define USBD_STATUS_INTERFACE_NOT_FOUND ((USBD_STATUS)0xC0004000L)
typedef void VOID, *PVOID, *USBD_PIPE_HANDLE;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef int32_t NTSTATUS, LONG, USBD_STATUS;
#pragma pack(push, 1)
typedef struct { UCHAR bLength, bDescriptorType; } USB_COMMON_DESCRIPTOR, *PUSB_COMMON_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType; USHORT wTotalLength; UCHAR bNumInterfaces, bConfigurationValue, iConfiguration, bmAttributes, MaxPower; } USB_CONFIGURATION_DESCRIPTOR, *PUSB_CONFIGURATION_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints, bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface; } USB_INTERFACE_DESCRIPTOR, *PUSB_INTERFACE_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bEndpointAddress, bmAttributes; USHORT wMaxPacketSize; UCHAR bInterval; } USB_ENDPOINT_DESCRIPTOR, *PUSB_ENDPOINT_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bMaxBurst; union { UCHAR AsUchar; } bmAttributes; USHORT wBytesPerInterval; } USB_SUPERSPEED_ENDPOINT_COMPANION_DESCRIPTOR, *PUSB_SUPERSPEED_ENDPOINT_COMPANION_DESCRIPTOR;
#pragma pack(pop)
typedef struct { union { struct { UCHAR Recipient:2, Reserved:3, Type:2, Dir:1; }; UCHAR B; } bmRequestType; UCHAR bRequest; union { USHORT W; } wValue, wIndex; USHORT wLength; } USB_DEFAULT_PIPE_SETUP_PACKET;
typedef struct { USHORT MaximumPacketSize; UCHAR EndpointAddress, Interval; int PipeType; PVOID PipeHandle; ULONG MaximumTransferSize, PipeFlags; } USBD_PIPE_INFORMATION, *PUSBD_PIPE_INFORMATION;
typedef struct { USHORT Length; UCHAR InterfaceNumber, AlternateSetting, Class, SubClass, Protocol, Reserved; PVOID InterfaceHandle; ULONG NumberOfPipes; USBD_PIPE_INFORMATION Pipes[1]; } USBD_INTERFACE_INFORMATION, *PUSBD_INTERFACE_INFORMATION;
typedef struct { ULONG Flags, PipeFlags; USB_ENDPOINT_DESCRIPTOR EndpointDescriptor; BOOLEAN SsCompanionValid; UCHAR SsCompanionMaxBurst, SsCompanionAttributes; USHORT SsCompanionBytesPerInterval; PVOID Endpoint; } USBPORT_PIPE_HANDLE, *PUSBPORT_PIPE_HANDLE;
typedef struct { PVOID InterfaceLink[2]; UCHAR AlternateSetting; USB_INTERFACE_DESCRIPTOR InterfaceDescriptor; USBPORT_PIPE_HANDLE PipeHandle[1]; } USBPORT_INTERFACE_HANDLE, *PUSBPORT_INTERFACE_HANDLE;
typedef struct { PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor; } USBPORT_CONFIGURATION_HANDLE, *PUSBPORT_CONFIGURATION_HANDLE;
enum { UsbFullSpeed, UsbHighSpeed, UsbSuperSpeed };
typedef struct { int DeviceSpeed; } USBPORT_DEVICE_HANDLE, *PUSBPORT_DEVICE_HANDLE;
typedef struct { int Unused; } DEVICE_OBJECT, *PDEVICE_OBJECT;
#define _URB_PIPE_REQUEST _URB_PIPE_REQUEST_T
struct _URB_PIPE_REQUEST_T { struct { USHORT Length, Function; USBD_STATUS Status; PVOID UsbdDeviceHandle; } Hdr; PVOID PipeHandle; };
typedef struct { USBD_STATUS Status; } URB, *PURB;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static int Allocations, Opened, Calls;
static PVOID ExAllocatePoolWithTag(int Pool, SIZE_T Size, int Tag) { Allocations++; return calloc(1, Size); }
static void ExFreePoolWithTag(PVOID p, int Tag) { Allocations--; free(p); }
static BOOLEAN USBPORT_QueryCurrentInterface(PUSBPORT_DEVICE_HANDLE h, PDEVICE_OBJECT f, UCHAR n, PUCHAR a, USBD_STATUS *s) { Fail("queries the device"); return FALSE; }
static void USBPORT_SendSetupPacket(PUSBPORT_DEVICE_HANDLE h, PDEVICE_OBJECT f, USB_DEFAULT_PIPE_SETUP_PACKET *p, PVOID b, ULONG l, PVOID t, USBD_STATUS *s) { Fail("sends a request to the device"); }
static NTSTATUS USBPORT_OpenPipe(PDEVICE_OBJECT f, PUSBPORT_DEVICE_HANDLE h, PUSBPORT_PIPE_HANDLE p, USBD_STATUS *s) { Opened++; return STATUS_SUCCESS; }
static void USBPORT_ClosePipe(PUSBPORT_DEVICE_HANDLE h, PDEVICE_OBJECT f, PUSBPORT_PIPE_HANDLE p) { Opened--; }
static NTSTATUS USBPORT_SyncResetPipeAndClearStall(PDEVICE_OBJECT f, PVOID i, PURB u) { Fail("resets a pipe"); return 0; }
static NTSTATUS USBPORT_USBDStatusToNtStatus(PURB u, USBD_STATUS s) { u->Status = s; return USBD_SUCCESS(s) ? 0 : -1; }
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
#define CONFIG(n) 9, 2, 0, 0, n, 1, 0, 0x80, 50
#define INTERFACE(n, a, e) 9, 4, n, a, e, 0xFF, 0, 0, 0
#define ENDPOINT(a, t, m) 7, 5, a, t, (m) & 0xFF, (m) >> 8, 1

static PUSB_INTERFACE_DESCRIPTOR Find(PUCHAR Config, UCHAR Number, UCHAR Alternate, BOOLEAN *Alternates)
{
    return USBPORT_ParseConfigurationDescriptor((PUSB_CONFIGURATION_DESCRIPTOR)Config, Number, Alternate, Alternates);
}

static USBD_STATUS Open(PUCHAR Config, int Speed, PUSBD_INTERFACE_INFORMATION Info, PUSBPORT_INTERFACE_HANDLE *Handle)
{
    static URB Urb;
    static DEVICE_OBJECT Fdo;
    USBPORT_DEVICE_HANDLE Device = {Speed};
    USBPORT_CONFIGURATION_HANDLE ConfigHandle = {(PUSB_CONFIGURATION_DESCRIPTOR)Config};
    *Handle = NULL;
    return USBPORT_OpenInterface(&Urb, &Device, &Fdo, &ConfigHandle, Info, Handle, FALSE, FALSE);
}

static USBD_INTERFACE_INFORMATION *NewInfo(UCHAR Number, UCHAR Alternate)
{
    USBD_INTERFACE_INFORMATION *Info = calloc(1, sizeof(*Info) + 8 * sizeof(USBD_PIPE_INFORMATION));
    Info->Length = sizeof(*Info) + 8 * sizeof(USBD_PIPE_INFORMATION);
    Info->InterfaceNumber = Number;
    Info->AlternateSetting = Alternate;
    return Info;
}

/* A well formed configuration still opens as before */
static int WellFormed(void)
{
    PUCHAR c = PLACE(CONFIG(2),
                     INTERFACE(0, 0, 2), 5, 0x24, 1, 2, 3, ENDPOINT(0x81, 2, 1024), 6, 0x30, 3, 0, 0, 0, ENDPOINT(0x02, 2, 1024), 6, 0x30, 0, 0, 0, 0,
                     INTERFACE(0, 1, 1), ENDPOINT(0x83, 3, 8),
                     INTERFACE(1, 0, 0));
    BOOLEAN Alternates = FALSE;
    PUSBPORT_INTERFACE_HANDLE Handle;
    USBD_INTERFACE_INFORMATION *Info = NewInfo(0, 0);
    USBD_STATUS s;
    if (Find(c, 0, 0, &Alternates) != (PVOID)(c + 9) || !Alternates) Fail("does not find interface 0 with its alternate");
    if (Find(c, 0, 1, &Alternates) != (PVOID)(c + 9 + 9 + 5 + 7 + 6 + 7 + 6) || !Alternates) Fail("does not find the alternate of interface 0");
    if (Find(c, 1, 0, &Alternates) != (PVOID)(c + 9 + 9 + 5 + 7 + 6 + 7 + 6 + 9 + 7) || Alternates) Fail("does not find interface 1");
    if (Find(c, 2, 0, &Alternates)) Fail("finds an interface that is not there");
    s = Open(c, UsbSuperSpeed, Info, &Handle);
    if (s != USBD_STATUS_SUCCESS || Opened != 2 || !Handle) Fail("does not open interface 0");
    if (Info->Pipes[0].EndpointAddress != 0x81 || Info->Pipes[1].EndpointAddress != 0x02 || Info->Pipes[0].MaximumPacketSize != 1024) Fail("opens the wrong endpoints");
    if (!Handle->PipeHandle[0].SsCompanionValid || Handle->PipeHandle[0].SsCompanionMaxBurst != 3) Fail("loses the SuperSpeed companion");
    return 1;
}

/* A descriptor that claims no length cannot make the search stand still */
static int ZeroLengthBetweenInterfaces(void)
{
    PUCHAR c = PLACE(CONFIG(2), INTERFACE(0, 0, 0), 0, 0x24, 5, 0, 0, 0, 0, 0, 0);
    if (Find(c, 1, 0, NULL)) Fail("finds an interface that is not there");
    return 1;
}

/* The search for an interface stops at the end of the descriptors */
static int NoInterface(void)
{
    PUCHAR c = PLACE(CONFIG(1), 3, 0x24, 0);
    if (Find(c, 0, 0, NULL)) Fail("finds an interface that is not there");
    return 1;
}

/* An interface descriptor that runs past the end is not an interface */
static int TruncatedInterface(void)
{
    PUCHAR c = PLACE(CONFIG(1), 9, 4, 0, 0, 0);
    if (Find(c, 0, 0, NULL)) Fail("returns an interface descriptor that runs past the end");
    return 1;
}

/* An interface with fewer endpoints than it declares does not open */
static int MissingEndpoint(void)
{
    PUCHAR c = PLACE(CONFIG(1), INTERFACE(0, 0, 2), ENDPOINT(0x81, 2, 512));
    PUSBPORT_INTERFACE_HANDLE Handle;
    USBD_STATUS s = Open(c, UsbHighSpeed, NewInfo(0, 0), &Handle);
    if (s != USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR) { printf("  status %08x\n", s); Fail("opens an interface whose endpoint is missing"); }
    if (Opened || Allocations || Handle) Fail("keeps a pipe or a handle of an interface that did not open");
    return 1;
}

/* The endpoints of the next interface are not this interface's */
static int EndpointOfNextInterface(void)
{
    PUCHAR c = PLACE(CONFIG(2), INTERFACE(0, 0, 2), ENDPOINT(0x81, 2, 512), INTERFACE(1, 0, 1), ENDPOINT(0x02, 2, 512));
    PUSBPORT_INTERFACE_HANDLE Handle;
    USBD_STATUS s = Open(c, UsbHighSpeed, NewInfo(0, 0), &Handle);
    if (s != USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR) { printf("  status %08x\n", s); Fail("takes an endpoint of the next interface"); }
    if (Opened || Allocations || Handle) Fail("keeps a pipe or a handle of an interface that did not open");
    return 1;
}

/* A descriptor that claims no length is not taken for an endpoint */
static int ZeroLengthBeforeEndpoint(void)
{
    PUCHAR c = PLACE(CONFIG(1), INTERFACE(0, 0, 1), 0, 0x24, 0x77, 0, 0, 0, 0, ENDPOINT(0x81, 2, 512));
    PUSBPORT_INTERFACE_HANDLE Handle;
    USBD_STATUS s = Open(c, UsbHighSpeed, NewInfo(0, 0), &Handle);
    if (s != USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR) { printf("  status %08x\n", s); Fail("opens a pipe from a descriptor of length 0"); }
    if (Opened || Allocations || Handle) Fail("keeps a pipe or a handle of an interface that did not open");
    return 1;
}

/* An endpoint descriptor too short for its fields is not an endpoint */
static int ShortEndpoint(void)
{
    PUCHAR c = PLACE(CONFIG(1), INTERFACE(0, 0, 1), 4, 5, 0x81, 2);
    PUSBPORT_INTERFACE_HANDLE Handle;
    USBD_STATUS s = Open(c, UsbHighSpeed, NewInfo(0, 0), &Handle);
    if (s != USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR) { printf("  status %08x\n", s); Fail("opens a pipe from an endpoint descriptor that runs past the end"); }
    if (Opened || Allocations || Handle) Fail("keeps a pipe or a handle of an interface that did not open");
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
    Case("a well formed configuration", WellFormed);
    Case("a descriptor of length 0 between interfaces", ZeroLengthBetweenInterfaces);
    Case("a configuration without an interface", NoInterface);
    Case("an interface descriptor cut by the total length", TruncatedInterface);
    Case("an interface with a missing endpoint", MissingEndpoint);
    Case("an interface that would take the next interface's endpoint", EndpointOfNextInterface);
    Case("a descriptor of length 0 before an endpoint", ZeroLengthBeforeEndpoint);
    Case("an endpoint descriptor cut by the total length", ShortEndpoint);
    printf("%d cases, %d failed\n", Cases, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'\n((?:static\n)?[A-Z_]+\nNTAPI\n|static\n[A-Z_]+\n)' + name + r'\(', source)
    if not match:
        return None
    start = match.start() + 1
    end = source.index('\n}\n', start) + 3
    return source[start:end]


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (Path(args.root) / 'drivers/usb/usbport/device.c').read_text()

parts = []
for name in ('USBPORT_IsDescriptorInRange', 'USBPORT_GetInterfaceLength', 'USBPORT_ParseConfigurationDescriptor', 'USBPORT_OpenInterface'):
    text = function(source, name)
    if text is None:
        if name == 'USBPORT_IsDescriptorInRange':
            continue
        raise SystemExit(f'{name} not found')
    if name == 'USBPORT_ParseConfigurationDescriptor':
        # Each step of the walk is a call: a walk that does not move ends the case instead of the test
        text = text.replace('USBPORT_GetInterfaceLength(', 'Counted(')
    parts.append(text)
step = 'static void Step(void) { if (++Calls > 64) Fail("the walk never ends"); }\n#define Counted(i, e) (Step(), USBPORT_GetInterfaceLength(i, e))\n'

with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    (work / 'test.c').write_text(PREFIX + step + '\n'.join(parts) + MAIN)
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-g', '-w', '-o', str(work / 'test'), str(work / 'test.c')], check=True)
    raise SystemExit(subprocess.run([str(work / 'test')]).returncode)
