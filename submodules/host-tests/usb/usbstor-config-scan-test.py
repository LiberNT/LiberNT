# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the USB storage driver reads a configuration descriptor only inside its total length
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
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNIMPLEMENTED ((void)0)
#define ASSERT(x) do { if (!(x)) Fail("assertion " #x); } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define USB_INTERFACE_DESCRIPTOR_TYPE 4
#define USB_ENDPOINT_DESCRIPTOR_TYPE 5
#define USB_ENDPOINT_TYPE_MASK 3
#define USB_ENDPOINT_TYPE_BULK 2
#define USB_ENDPOINT_TYPE_INTERRUPT 3
#define USB_ENDPOINT_DIRECTION_IN(a) ((a) & 0x80)
typedef uint8_t UCHAR, *PUCHAR;
typedef void *PVOID;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef int32_t NTSTATUS;
#pragma pack(push, 1)
typedef struct { UCHAR bLength, bDescriptorType; } USB_COMMON_DESCRIPTOR, *PUSB_COMMON_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType; USHORT wTotalLength; UCHAR bNumInterfaces, bConfigurationValue, iConfiguration, bmAttributes, MaxPower; } USB_CONFIGURATION_DESCRIPTOR, *PUSB_CONFIGURATION_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints, bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface; } USB_INTERFACE_DESCRIPTOR, *PUSB_INTERFACE_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bEndpointAddress, bmAttributes; USHORT wMaxPacketSize; UCHAR bInterval; } USB_ENDPOINT_DESCRIPTOR, *PUSB_ENDPOINT_DESCRIPTOR;
#pragma pack(pop)
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static int Steps;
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
#define INTERFACE(e) 9, 4, 0, 0, e, 8, 6, 0x50, 0
#define ENDPOINT(a, t) 7, 5, a, t, 0, 2, 0

static PUSB_INTERFACE_DESCRIPTOR Interface;
static PUSB_ENDPOINT_DESCRIPTOR In, Out;
static NTSTATUS Scan(PUCHAR Config)
{
    return USBSTOR_ScanConfigurationDescriptor((PUSB_CONFIGURATION_DESCRIPTOR)Config, &Interface, &In, &Out);
}
static void Refused(NTSTATUS Status, const char *Why)
{
    if (Status != STATUS_DEVICE_DATA_ERROR) { printf("  status %08x\n", Status); Fail(Why); }
}

/* A bulk-only interface is still found as before */
static int WellFormed(void)
{
    PUCHAR c = PLACE(CONFIG, INTERFACE(2), ENDPOINT(0x81, 2), 5, 0x24, 1, 2, 3, ENDPOINT(0x02, 2), 9, 4, 1, 0, 0, 3, 0, 0, 0);
    if (Scan(c) != STATUS_SUCCESS) Fail("does not find the interface");
    if (Interface != (PVOID)(c + 9) || In != (PVOID)(c + 18) || Out != (PVOID)(c + 30)) Fail("finds the wrong descriptors");
    return 1;
}

/* A descriptor that claims no length cannot make the scan stand still */
static int ZeroLength(void)
{
    PUCHAR c = PLACE(CONFIG, INTERFACE(2), 0, 0x24, 0, 0, 0, 0, 0, ENDPOINT(0x81, 2), ENDPOINT(0x02, 2));
    Refused(Scan(c), "takes a configuration with a descriptor of length 0");
    return 1;
}

/* An endpoint descriptor that runs past the end is not read */
static int TruncatedEndpoint(void)
{
    PUCHAR c = PLACE(CONFIG, INTERFACE(2), ENDPOINT(0x81, 2), 7, 5, 0x02, 2);
    Refused(Scan(c), "takes an endpoint descriptor that runs past the end");
    return 1;
}

/* An interface descriptor too short for its fields is not an interface */
static int ShortInterface(void)
{
    PUCHAR c = PLACE(CONFIG, 4, 4, 0, 0, ENDPOINT(0x81, 2), ENDPOINT(0x02, 2));
    Refused(Scan(c), "takes an interface descriptor shorter than an interface");
    return 1;
}

/* An endpoint descriptor too short for its fields is not an endpoint */
static int ShortEndpoint(void)
{
    PUCHAR c = PLACE(CONFIG, INTERFACE(2), ENDPOINT(0x81, 2), 4, 5, 0x02, 2, ENDPOINT(0x03, 3));
    Refused(Scan(c), "takes an endpoint descriptor shorter than an endpoint");
    return 1;
}

/* An endpoint before any interface belongs to no interface */
static int EndpointFirst(void)
{
    PUCHAR c = PLACE(CONFIG, ENDPOINT(0x83, 2), INTERFACE(2), ENDPOINT(0x81, 2), ENDPOINT(0x02, 2));
    if (Scan(c) != STATUS_SUCCESS || In != (PVOID)(c + 25)) Fail("takes an endpoint that comes before the interface");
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
    Case("a bulk-only configuration", WellFormed);
    Case("a descriptor of length 0", ZeroLength);
    Case("an endpoint descriptor cut by the total length", TruncatedEndpoint);
    Case("an interface descriptor shorter than an interface", ShortInterface);
    Case("an endpoint descriptor shorter than an endpoint", ShortEndpoint);
    Case("an endpoint before the interface", EndpointFirst);
    printf("%d cases, %d failed\n", Cases, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'\nNTSTATUS\nNTAPI\n' + name + r'\(', source)
    if not match:
        raise SystemExit(f'{name} not found')
    start = match.start() + 1
    end = source.index('\n}\n', start) + 3
    return source[start:end]


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (Path(args.root) / 'drivers/usb/usbstor/descriptor.c').read_text()
scan = function(source, 'USBSTOR_ScanConfigurationDescriptor')
# Each step of the scan reads the type of a descriptor: a scan that does not move ends the case instead of the test
scan = scan.replace('CurrentDescriptor->bDescriptorType == USB_INTERFACE_DESCRIPTOR_TYPE',
                    '(++Steps > 64 ? (Fail("the scan never ends"), 0) : CurrentDescriptor->bDescriptorType) == USB_INTERFACE_DESCRIPTOR_TYPE', 1)

with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    (work / 'test.c').write_text(PREFIX + scan + MAIN)
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-g', '-w', '-o', str(work / 'test'), str(work / 'test.c')], check=True)
    raise SystemExit(subprocess.run([str(work / 'test')]).returncode)
