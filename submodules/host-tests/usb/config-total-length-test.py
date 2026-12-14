# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     USB drivers keep a configuration descriptor only when its total length fits what they read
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
root = pathlib.Path(args.root)


def body(path, name):
    source = (root / path).read_text()
    start = source.index('\n' + name + '(')
    start = source.index('{', start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


common = r'''
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define IN
#define OUT
#define NTAPI
#define _In_
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define STATUS_DEVICE_CONFIGURATION_ERROR ((NTSTATUS)0xC0000182)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define USB_DEVICE_DESCRIPTOR_TYPE 1
#define USB_CONFIGURATION_DESCRIPTOR_TYPE 2
#define USB_STRING_DESCRIPTOR_TYPE 3
#define MAXIMUM_USB_STRING_LENGTH 255
#define NonPagedPool 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define ASSERT(x) do { if (!(x)) { printf("%s: assertion %s\n", Scenario, #x); Failures++; } } while (0)
typedef int NTSTATUS, LONG;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT, LANGID;
typedef unsigned int ULONG, *PULONG;
typedef void *PVOID;
#pragma pack(push, 1)
typedef struct { UCHAR bLength, bDescriptorType; USHORT bcdUSB; UCHAR bDeviceClass, bDeviceSubClass, bDeviceProtocol, bMaxPacketSize0; USHORT idVendor, idProduct, bcdDevice; UCHAR iManufacturer, iProduct, iSerialNumber, bNumConfigurations; } USB_DEVICE_DESCRIPTOR, *PUSB_DEVICE_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType; USHORT wTotalLength; UCHAR bNumInterfaces, bConfigurationValue, iConfiguration, bmAttributes, MaxPower; } USB_CONFIGURATION_DESCRIPTOR, *PUSB_CONFIGURATION_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints, bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface; } USB_INTERFACE_DESCRIPTOR, *PUSB_INTERFACE_DESCRIPTOR;
#pragma pack(pop)
static const char *Scenario;
static int Failures;
static USHORT FirstTotal, SecondTotal;
static int Reads;
typedef struct { ULONG Size; UCHAR Data[]; } BLOCK;
static PVOID Allocate(ULONG Size) { BLOCK *Block = calloc(1, sizeof(BLOCK) + Size); Block->Size = Size; return Block->Data; }
static ULONG Allocated(const void *p) { return ((const BLOCK *)((const UCHAR *)p - offsetof(BLOCK, Data)))->Size; }
static void Release(PVOID p) { if (p) free((UCHAR *)p - offsetof(BLOCK, Data)); }
static ULONG Fill(UCHAR Type, PVOID Buffer, ULONG Length)
{
    UCHAR Device[64] = {0};
    ULONG Size;
    memset(Device, 0, sizeof(Device));
    if (Type == USB_DEVICE_DESCRIPTOR_TYPE)
    {
        Device[0] = 18; Device[1] = 1;
        Size = 18;
    }
    else
    {
        PUSB_CONFIGURATION_DESCRIPTOR Config = (PUSB_CONFIGURATION_DESCRIPTOR)Device;
        Config->bLength = 9; Config->bDescriptorType = 2; Config->bNumInterfaces = 1;
        Config->wTotalLength = (Reads++ % 2) ? SecondTotal : FirstTotal;
        Device[9] = 9; Device[10] = 4; Device[14] = 8;
        Size = 18;
    }
    if (Size > Length)
        Size = Length;
    memcpy(Buffer, Device, Size);
    return Size;
}
static int Check(const char *Name, USHORT First, USHORT Second, int Good)
{
    Scenario = Name;
    FirstTotal = First;
    SecondTotal = Second;
    Reads = 0;
    return Good;
}
'''

ccgp = common + r'''
#include <stddef.h>
typedef struct { PVOID NextDeviceObject; PUSB_DEVICE_DESCRIPTOR DeviceDescriptor; PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor; } FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
static void FreeItem(PVOID p) { Release(p); }
static NTSTATUS USBCCGP_GetDescriptor(PDEVICE_OBJECT Object, UCHAR Type, ULONG Length, UCHAR Index, LANGID Language, PVOID *Out)
{
    (void)Object; (void)Index; (void)Language;
    *Out = Allocate(Length);
    Fill(Type, *Out, Length);
    return STATUS_SUCCESS;
}
static NTSTATUS Get(PDEVICE_OBJECT DeviceObject)
@CCGP@
int main(void)
{
    static const struct { const char *Name; USHORT First, Second; int Good; } Cases[] =
    {
        { "same total length", 18, 18, 1 },
        { "second total length larger", 18, 0xFFFF, 0 },
        { "second total length shorter than a header", 18, 4, 0 },
    };
    unsigned i;
    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); i++)
    {
        FDO_DEVICE_EXTENSION Extension = {0};
        DEVICE_OBJECT Object = { &Extension };
        NTSTATUS Status;
        int Good = Check(Cases[i].Name, Cases[i].First, Cases[i].Second, Cases[i].Good);
        Status = Get(&Object);
        if (Good && (!NT_SUCCESS(Status) || !Extension.ConfigurationDescriptor))
            { printf("usbccgp %s: refused\n", Scenario); Failures++; }
        if (!Good && NT_SUCCESS(Status))
            { printf("usbccgp %s: accepted\n", Scenario); Failures++; }
        if (NT_SUCCESS(Status) && Extension.ConfigurationDescriptor &&
            (Extension.ConfigurationDescriptor->wTotalLength > Allocated(Extension.ConfigurationDescriptor) ||
             Extension.ConfigurationDescriptor->wTotalLength < sizeof(USB_CONFIGURATION_DESCRIPTOR)))
            { printf("usbccgp %s: total length %u in %u bytes\n", Scenario, Extension.ConfigurationDescriptor->wTotalLength, Allocated(Extension.ConfigurationDescriptor)); Failures++; }
        FreeItem(Extension.ConfigurationDescriptor);
        FreeItem(Extension.DeviceDescriptor);
    }
    return Failures != 0;
}
'''

stor = common + r'''
#include <stddef.h>
typedef struct { PVOID LowerDeviceObject; PUSB_DEVICE_DESCRIPTOR DeviceDescriptor; PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor; PVOID SerialNumber; } FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
static void FreeItem(PVOID p) { Release(p); }
static NTSTATUS USBSTOR_GetDescriptor(PDEVICE_OBJECT Object, UCHAR Type, ULONG Length, UCHAR Index, LANGID Language, PVOID *Out)
{
    (void)Object; (void)Index; (void)Language;
    *Out = Allocate(Length);
    Fill(Type, *Out, Length);
    return STATUS_SUCCESS;
}
static NTSTATUS Get(PDEVICE_OBJECT DeviceObject)
@STOR@
int main(void)
{
    static const struct { const char *Name; USHORT First, Second; int Good; } Cases[] =
    {
        { "same total length", 18, 18, 1 },
        { "second total length larger", 18, 0xFFFF, 0 },
        { "first total length shorter than a header", 4, 4, 0 },
    };
    unsigned i;
    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); i++)
    {
        FDO_DEVICE_EXTENSION Extension = {0};
        DEVICE_OBJECT Object = { &Extension };
        NTSTATUS Status;
        int Good = Check(Cases[i].Name, Cases[i].First, Cases[i].Second, Cases[i].Good);
        Status = Get(&Object);
        if (Good && (!NT_SUCCESS(Status) || !Extension.ConfigurationDescriptor))
            { printf("usbstor %s: refused\n", Scenario); Failures++; }
        if (!Good && NT_SUCCESS(Status))
            { printf("usbstor %s: accepted\n", Scenario); Failures++; }
        if (NT_SUCCESS(Status) && Extension.ConfigurationDescriptor &&
            (Extension.ConfigurationDescriptor->wTotalLength > Allocated(Extension.ConfigurationDescriptor) ||
             Extension.ConfigurationDescriptor->wTotalLength < sizeof(USB_CONFIGURATION_DESCRIPTOR)))
            { printf("usbstor %s: total length %u in %u bytes\n", Scenario, Extension.ConfigurationDescriptor->wTotalLength, Allocated(Extension.ConfigurationDescriptor)); Failures++; }
        FreeItem(Extension.ConfigurationDescriptor);
        FreeItem(Extension.DeviceDescriptor);
    }
    return Failures != 0;
}
'''

bth = common + r'''
#include <stddef.h>
#define BTHUSB_TAG 0
#define _Out_writes_bytes_(x)
#define _Out_
typedef struct { PUSB_INTERFACE_DESCRIPTOR InterfaceDescriptor; PVOID Interface; } USBD_INTERFACE_LIST_ENTRY, *PUSBD_INTERFACE_LIST_ENTRY;
typedef struct { USHORT VendorId, ProductId; PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor; } BTHUSB_DEVICE, *PBTHUSB_DEVICE;
typedef struct { int Opaque; } URB, *PURB;
static int Parsed;
static PVOID ExAllocatePoolWithTag(int Pool, ULONG Size, ULONG Tag) { (void)Pool; (void)Tag; return Allocate(Size); }
static PVOID ExAllocatePoolZero(int Pool, ULONG Size, ULONG Tag) { (void)Pool; (void)Tag; return Allocate(Size); }
static void ExFreePoolWithTag(PVOID p, ULONG Tag) { (void)Tag; Release(p); }
static NTSTATUS BthUsbGetDescriptor(PBTHUSB_DEVICE Dev, UCHAR Type, PVOID Buffer, ULONG Length, PULONG Returned)
{
    (void)Dev;
    *Returned = Fill(Type, Buffer, Length);
    return STATUS_SUCCESS;
}
static PUSB_INTERFACE_DESCRIPTOR USBD_ParseConfigurationDescriptorEx(PUSB_CONFIGURATION_DESCRIPTOR Config, PVOID Start, LONG a, LONG b, LONG c, LONG d, LONG e)
{
    (void)Start; (void)a; (void)b; (void)c; (void)d; (void)e;
    Parsed++;
    if (Config->wTotalLength > Allocated(Config) || Config->wTotalLength < sizeof(USB_CONFIGURATION_DESCRIPTOR))
        { printf("bthusb %s: parses a total length of %u in %u bytes\n", Scenario, Config->wTotalLength, Allocated(Config)); Failures++; }
    return NULL;
}
static NTSTATUS Configure(PBTHUSB_DEVICE Dev)
@BTH@
int main(void)
{
    static const struct { const char *Name; USHORT First, Second; int Good; } Cases[] =
    {
        { "same total length", 18, 18, 1 },
        { "second total length larger", 18, 0xFFFF, 0 },
        { "second total length shorter than a header", 18, 4, 0 },
    };
    unsigned i;
    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); i++)
    {
        BTHUSB_DEVICE Dev = {0};
        NTSTATUS Status;
        int Good = Check(Cases[i].Name, Cases[i].First, Cases[i].Second, Cases[i].Good);
        Parsed = 0;
        Status = Configure(&Dev);
        if (Good && !Parsed)
            { printf("bthusb %s: refused\n", Scenario); Failures++; }
        if (!Good && Status != STATUS_DEVICE_DATA_ERROR)
            { printf("bthusb %s: status %08x\n", Scenario, (unsigned)Status); Failures++; }
        ExFreePoolWithTag(Dev.ConfigurationDescriptor, BTHUSB_TAG);
    }
    return Failures != 0;
}
'''

ccgp_body = body('drivers/usb/usbccgp/descriptor.c', 'USBCCGP_GetDescriptors')
stor_body = body('drivers/usb/usbstor/descriptor.c', 'USBSTOR_GetDescriptors')
bth_body = body('drivers/bluetooth/bthusb/usb.c', 'BthUsbConfigure')
bth_body = bth_body[:bth_body.index('    Count = Config->bNumInterfaces;')] + '''    Count = Config->bNumInterfaces;
    USBD_ParseConfigurationDescriptorEx(Config, Config, 0, 0, -1, -1, -1);
    (void)Interfaces; (void)Index; (void)Pipe; (void)Count; (void)DeviceDescriptor;
    return STATUS_DEVICE_CONFIGURATION_ERROR;
}'''
programs = {
    'usbccgp': ccgp.replace('@CCGP@', ccgp_body),
    'usbstor': stor.replace('@STOR@', stor_body),
    'bthusb': bth.replace('@BTH@', bth_body.replace('PURB Urb;', 'PURB Urb; (void)Urb;')),
}
failed = False
with tempfile.TemporaryDirectory() as directory:
    for name, program in programs.items():
        path = pathlib.Path(directory) / (name + '.c')
        path.write_text(program)
        binary = pathlib.Path(directory) / name
        subprocess.run([args.cc, '-std=c11', '-g', '-fsanitize=address', '-Wno-unused', '-Wno-unused-value', str(path), '-o', str(binary)], check=True)
        result = subprocess.run([str(binary)], capture_output=True, text=True)
        if result.returncode:
            print(result.stdout, end='')
            print('\n'.join(line for line in result.stderr.splitlines() if 'ERROR' in line))
            failed = True
print('failed' if failed else 'passed')
sys.exit(1 if failed else 0)
