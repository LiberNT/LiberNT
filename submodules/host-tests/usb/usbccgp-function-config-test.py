# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The configuration descriptor usbccgp builds for a function stays within its buffer
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
import argparse
import pathlib
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'drivers/usb/usbccgp/pdo.c').read_text()

start = source.index('\nUSBCCGP_BuildConfigurationDescriptor(')
start = source.index('{', start)
depth = 1
end = start + 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
body = source[start:end]

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define NonPagedPool 0
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define USB_INTERFACE_DESCRIPTOR_TYPE 4
#define USB_INTERFACE_ASSOCIATION_DESCRIPTOR_TYPE 11
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define ASSERT(x) do { if (!(x)) abort(); } while (0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define RtlCopyMemory(d, s, n) memcpy(d, s, n)
typedef int NTSTATUS;
typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT;
typedef unsigned int ULONG;
typedef unsigned long ULONG_PTR;
typedef void *PVOID;
#pragma pack(push, 1)
typedef struct { UCHAR bLength, bDescriptorType; USHORT wTotalLength; UCHAR bNumInterfaces, bConfigurationValue, iConfiguration, bmAttributes, MaxPower; } USB_CONFIGURATION_DESCRIPTOR, *PUSB_CONFIGURATION_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints, bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface; } USB_INTERFACE_DESCRIPTOR, *PUSB_INTERFACE_DESCRIPTOR;
#pragma pack(pop)
typedef struct { UCHAR NumberOfInterfaces; PUSB_INTERFACE_DESCRIPTOR *InterfaceDescriptorList; } USBC_FUNCTION_DESCRIPTOR;
typedef struct { PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor; USBC_FUNCTION_DESCRIPTOR *FunctionDescriptor; } PDO_DEVICE_EXTENSION, *PPDO_DEVICE_EXTENSION;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { struct { PVOID TransferBuffer; ULONG TransferBufferLength; } UrbControlDescriptorRequest; } URB, *PURB;
typedef struct { union { struct { PVOID Argument1; } Others; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { IO_STACK_LOCATION Stack; } IRP, *PIRP;
static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Stack; }
static PVOID AllocateItem(int Pool, ULONG Size) { (void)Pool; return calloc(1, Size); }
static void FreeItem(PVOID Item) { free(Item); }
static NTSTATUS Build(PDEVICE_OBJECT DeviceObject, PIRP Irp)
@BODY@
static int Failures;
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s\n", Scenario, __LINE__, #x); Failures++; } } while (0)
static void Run(const char *Scenario, UCHAR HeaderLength)
{
    UCHAR Device[512] = {0}, Out[512];
    ULONG Offset = 0;
    PUSB_INTERFACE_DESCRIPTOR List[1];
    USBC_FUNCTION_DESCRIPTOR Function = { 1, List };
    PDO_DEVICE_EXTENSION Extension;
    DEVICE_OBJECT Object = { &Extension };
    URB Urb;
    IRP Irp;
    PUSB_CONFIGURATION_DESCRIPTOR Config = (PUSB_CONFIGURATION_DESCRIPTOR)Device, Result = (PUSB_CONFIGURATION_DESCRIPTOR)Out;
    NTSTATUS Status;
    int i;

    Config->bLength = HeaderLength;
    Config->bDescriptorType = 2;
    Config->bNumInterfaces = 1;
    Offset = HeaderLength;
    List[0] = (PUSB_INTERFACE_DESCRIPTOR)(Device + Offset);
    for (i = 0; i < 3; i++)
    {
        PUSB_INTERFACE_DESCRIPTOR Interface = (PUSB_INTERFACE_DESCRIPTOR)(Device + Offset);
        Interface->bLength = sizeof(*Interface);
        Interface->bDescriptorType = USB_INTERFACE_DESCRIPTOR_TYPE;
        Interface->bAlternateSetting = (UCHAR)i;
        Interface->iInterface = (UCHAR)(0x40 + i);
        Offset += sizeof(*Interface);
    }
    Config->wTotalLength = (USHORT)Offset;
    Extension.ConfigurationDescriptor = Config;
    Extension.FunctionDescriptor = &Function;
    memset(Out, 0xEE, sizeof(Out));
    Urb.UrbControlDescriptorRequest.TransferBuffer = Out;
    Urb.UrbControlDescriptorRequest.TransferBufferLength = sizeof(Out);
    Irp.Stack.Parameters.Others.Argument1 = &Urb;

    Status = Build(&Object, &Irp);
    CHECK(Status == STATUS_SUCCESS);
    CHECK(Urb.UrbControlDescriptorRequest.TransferBufferLength == 9 + 3 * 9);
    CHECK(Result->bLength == 9);
    CHECK(Result->wTotalLength == 9 + 3 * 9);
    for (i = 0; i < 3; i++)
    {
        PUSB_INTERFACE_DESCRIPTOR Interface = (PUSB_INTERFACE_DESCRIPTOR)(Out + 9 + i * 9);
        CHECK(Interface->bLength == 9 && Interface->bDescriptorType == USB_INTERFACE_DESCRIPTOR_TYPE);
        CHECK(Interface->bAlternateSetting == i && Interface->iInterface == 0x40 + i);
    }
}
int main(void)
{
    Run("standard header", 9);
    Run("long header", 64);
    Run("longest header", 255);
    return Failures != 0;
}
'''

program = fixture.replace('@BODY@', body)
with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory) / 'test.c'
    path.write_text(program)
    binary = pathlib.Path(directory) / 'test'
    subprocess.run([args.cc, '-std=c11', '-g', '-fsanitize=address', '-Wno-unused', str(path), '-o', str(binary)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    failed = result.returncode != 0
    if failed:
        print(result.stdout, end='')
        print('\n'.join(line for line in result.stderr.splitlines() if 'ERROR' in line or ' #0 ' in line))
print('failed' if failed else 'passed')
sys.exit(1 if failed else 0)
