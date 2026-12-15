# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a restarted hub does not reuse port data sized for another number of ports
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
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
#define DPRINT(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185)
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define NonPagedPool 0
#define USB_HUB_TAG 0
#define USB_20_HUB_DESCRIPTOR_TYPE 0x29
#define USB_30_HUB_DESCRIPTOR_TYPE 0x2A
#define BMREQUEST_TO_DEVICE 0
#define BMREQUEST_STANDARD 0
#define BMREQUEST_DEVICE_TO_HOST 1
#define URB_FUNCTION_CLASS_DEVICE 0x1A
#define USB_REQUEST_GET_DESCRIPTOR 6
typedef int NTSTATUS;
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef unsigned int ULONG;
typedef void *PVOID, *PDEVICE_OBJECT;
typedef enum { NoDeviceConnected, DeviceConnected } USB_CONNECTION_STATUS;
typedef union { struct { UCHAR Recipient:2, Reserved:3, Type:2, Dir:1; }; UCHAR B; } BM_REQUEST_TYPE;
typedef struct { UCHAR bDescriptorLength, bDescriptorType, bNumberOfPorts; USHORT wHubCharacteristics; UCHAR bPowerOnToPowerGood, bHubControlCurrent, bRemoveAndPowerMask[64]; } USB_HUB_DESCRIPTOR, *PUSB_HUB_DESCRIPTOR;
typedef struct { UCHAR PhysicalPortNumber, PortLabelNumber; USHORT VidOverride, PidOverride; ULONG PortAttributes; } USB_EXTPORT_INFORMATION_0;
typedef struct { ULONG NumberOfPorts; USB_EXTPORT_INFORMATION_0 Port[255]; } USB_EXTHUB_INFORMATION_0, *PUSB_EXTHUB_INFORMATION_0;
typedef struct { union { ULONG AsUlong32; } PortStatus; PDEVICE_OBJECT DeviceObject; USB_CONNECTION_STATUS ConnectionStatus; ULONG PortAttributes; ULONG LogFlags; BOOLEAN SynthConnectPending; UCHAR Reserved[3]; } USBHUB_PORT_DATA, *PUSBHUB_PORT_DATA;
typedef struct { struct { USHORT bcdUSB; } HubDeviceDescriptor; PUSB_HUB_DESCRIPTOR HubDescriptor; PUSBHUB_PORT_DATA PortData; ULONG PortDataCount; } USBHUB_FDO_EXTENSION, *PUSBHUB_FDO_EXTENSION;

static int Outstanding, Fail, Stale, Ports = 4;
/* Each block ends on a page boundary, with an inaccessible page after it */
static PVOID ExAllocatePoolWithTag(int Type, size_t Size, ULONG Tag)
{
    size_t Page = getpagesize(), Pages = (Size + Page - 1) / Page + 1;
    char *Block = mmap(NULL, Pages * Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    Outstanding++;
    mprotect(Block + (Pages - 1) * Page, Page, PROT_NONE);
    return memset(Block + (Pages - 1) * Page - Size, 0, Size);
}
static void ExFreePoolWithTag(PVOID Block, ULONG Tag) { Outstanding--; }
static NTSTATUS USBHUB_GetExtendedHubInfo(PUSBHUB_FDO_EXTENSION Hub, PUSB_EXTHUB_INFORMATION_0 Info) { return STATUS_IO_DEVICE_ERROR; }
static NTSTATUS USBH_Transact(PUSBHUB_FDO_EXTENSION Hub, PVOID Buffer, ULONG Length, BOOLEAN In, USHORT Function,
                              BM_REQUEST_TYPE Type, UCHAR Request, USHORT Value, USHORT Index)
{
    PUSB_HUB_DESCRIPTOR Descriptor = Buffer;

    if (!Fail || Stale)
    {
        Descriptor->bDescriptorLength = 9;
        Descriptor->bDescriptorType = USB_20_HUB_DESCRIPTOR_TYPE;
        Descriptor->bNumberOfPorts = Ports;
    }
    return Fail ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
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

static USBHUB_FDO_EXTENSION Hub = { { 0x0200 } };

static int Restart(void)
{
    NTSTATUS Status;

    Hub.HubDescriptor = NULL;
    Status = USBH_SyncGetHubDescriptor(&Hub);
    return Ports == 4 ? (Status == STATUS_SUCCESS ? 0 : 2) : (Status == STATUS_SUCCESS ? 3 : 0);
}

int main(void)
{
    pid_t Pid;
    int Status;
    PUSBHUB_PORT_DATA Started;

    Check(USBH_SyncGetHubDescriptor(&Hub) == STATUS_SUCCESS && Hub.PortData && Hub.HubDescriptor->bNumberOfPorts == 4,
          "a hub of four ports did not get its port data");
    Started = Hub.PortData;
    Started[2].DeviceObject = (PDEVICE_OBJECT)1;

    Ports = 4;
    Check(Restart() == 0 && Hub.PortData == Started && Started[2].ConnectionStatus == DeviceConnected,
          "a restarted hub with the same ports did not keep its port data");

    Ports = 8;
    Pid = fork();
    if (!Pid)
        _exit(Restart());
    waitpid(Pid, &Status, 0);
    Check(WIFEXITED(Status) && WEXITSTATUS(Status) == 0,
          "a restarted hub that now reports more ports wrote past its port data");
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


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'drivers/usb/usbhub/usbhub.c').read_text(errors='replace').replace('\r\n', '\n')
code = PREFIX + function(source, 'USBH_SyncGetHubDescriptor') + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
