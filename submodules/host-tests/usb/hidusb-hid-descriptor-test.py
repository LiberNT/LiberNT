# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     hidusb finds the HID descriptor of its interface and refuses a device without one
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
source = (pathlib.Path(args.root) / 'drivers/hid/hidusb/hidusb.c').read_text()

start = source.index('\nHid_PnpStart(')
start = source.index('{', start)
depth = 1
end = start + 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
body = source[start:end]

fixture = r'''
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define IN
#define NTAPI
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define USB_DEVICE_DESCRIPTOR_TYPE 1
#define USB_CONFIGURATION_DESCRIPTOR_TYPE 2
#define USB_INTERFACE_DESCRIPTOR_TYPE 4
#define USB_DEVICE_CLASS_HUMAN_INTERFACE 3
#define HID_HID_DESCRIPTOR_TYPE 0x21
#define HID_REPORT_DESCRIPTOR_TYPE 0x22
#define URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE 0x0B
#define HIDUSB_TAG 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNIMPLEMENTED ((void)0)
#define ASSERT(x) do { if (!(x)) { printf("%s: assertion %s\n", Scenario, #x); Failures++; } } while (0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define FIELD_OFFSET(t, f) ((LONG)offsetof(t, f))
#define RtlCopyMemory(d, s, n) memcpy(d, s, n)
typedef int NTSTATUS, LONG;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef unsigned long ULONG_PTR;
typedef void *PVOID;
#pragma pack(push, 1)
typedef struct { UCHAR bLength, bDescriptorType; } USB_COMMON_DESCRIPTOR, *PUSB_COMMON_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType; USHORT bcdUSB; UCHAR Rest[14]; } USB_DEVICE_DESCRIPTOR, *PUSB_DEVICE_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType; USHORT wTotalLength; UCHAR bNumInterfaces, bConfigurationValue, iConfiguration, bmAttributes, MaxPower; } USB_CONFIGURATION_DESCRIPTOR, *PUSB_CONFIGURATION_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints, bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface; } USB_INTERFACE_DESCRIPTOR, *PUSB_INTERFACE_DESCRIPTOR;
typedef struct _HID_DESCRIPTOR { UCHAR bLength, bDescriptorType; USHORT bcdHID; UCHAR bCountry, bNumDescriptors; struct _HID_DESCRIPTOR_DESC_LIST { UCHAR bReportType; USHORT wReportLength; } DescriptorList[1]; } HID_DESCRIPTOR, *PHID_DESCRIPTOR;
#pragma pack(pop)
struct _URB_CONTROL_DESCRIPTOR_REQUEST { UCHAR Opaque[64]; };
typedef struct { PUSB_DEVICE_DESCRIPTOR DeviceDescriptor; PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor; PHID_DESCRIPTOR HidDescriptor; } HID_USB_DEVICE_EXTENSION, *PHID_USB_DEVICE_EXTENSION;
typedef struct { PVOID MiniDeviceExtension; } HID_DEVICE_EXTENSION, *PHID_DEVICE_EXTENSION;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
static const char *Scenario;
static int Failures;
static UCHAR Device[256];
static ULONG DeviceLength;
static int Selected;
static void ExFreePoolWithTag(PVOID p, ULONG t) { (void)t; free(p); }
static NTSTATUS Hid_GetDescriptor(PDEVICE_OBJECT DeviceObject, USHORT Function, USHORT UrbLength, PVOID *Buffer, PULONG Length, UCHAR Type, UCHAR Index, USHORT Language)
{
    ULONG Copy;
    (void)DeviceObject; (void)Function; (void)UrbLength; (void)Index; (void)Language;
    if (Type == USB_DEVICE_DESCRIPTOR_TYPE)
    {
        *Buffer = calloc(1, *Length);
        ((PUCHAR)*Buffer)[0] = 18;
        ((PUCHAR)*Buffer)[1] = 1;
        return STATUS_SUCCESS;
    }
    Copy = min(*Length, DeviceLength);
    *Buffer = malloc(*Length);
    memcpy(*Buffer, Device, Copy);
    *Length = Copy;
    return STATUS_SUCCESS;
}
static PUSB_INTERFACE_DESCRIPTOR USBD_ParseConfigurationDescriptorEx(PUSB_CONFIGURATION_DESCRIPTOR Config, PVOID Start, LONG Number, LONG Alternate, LONG Class, LONG SubClass, LONG Protocol)
{
    PUCHAR p = Start, e = (PUCHAR)Config + Config->wTotalLength;
    (void)Number; (void)Alternate; (void)SubClass; (void)Protocol;
    while (p + 2 <= e && p[0] >= 2 && p + p[0] <= e)
    {
        if (p[1] == USB_INTERFACE_DESCRIPTOR_TYPE && p[0] >= 9 && p[5] == Class)
            return (PUSB_INTERFACE_DESCRIPTOR)p;
        p += p[0];
    }
    return NULL;
}
static NTSTATUS Hid_SelectConfiguration(PDEVICE_OBJECT DeviceObject) { (void)DeviceObject; Selected++; return STATUS_SUCCESS; }
static void Hid_SetIdle(PDEVICE_OBJECT DeviceObject) { (void)DeviceObject; }
static void Hid_GetProtocol(PDEVICE_OBJECT DeviceObject) { (void)DeviceObject; }
static void HidUsb_RegisterDebuggerKeyboard(PDEVICE_OBJECT DeviceObject) { (void)DeviceObject; }
static NTSTATUS Start(PDEVICE_OBJECT DeviceObject)
@BODY@
#define CHECK(x) do { if (!(x)) { printf("%s: %s\n", Scenario, #x); Failures++; } } while (0)
static ULONG Put(ULONG Offset, const UCHAR *Data, ULONG Length) { memcpy(Device + Offset, Data, Length); return Offset + Length; }
static void Run(const char *Name, const UCHAR *Tail, ULONG TailLength, ULONG Transferred, int Good, ULONG HidOffset)
{
    static const UCHAR Interface[9] = { 9, USB_INTERFACE_DESCRIPTOR_TYPE, 0, 0, 1, USB_DEVICE_CLASS_HUMAN_INTERFACE, 1, 1, 0 };
    HID_USB_DEVICE_EXTENSION Usb = {0};
    HID_DEVICE_EXTENSION Hid = { &Usb };
    DEVICE_OBJECT Object = { &Hid };
    PUSB_CONFIGURATION_DESCRIPTOR Config = (PUSB_CONFIGURATION_DESCRIPTOR)Device;
    ULONG Offset;
    NTSTATUS Status;

    Scenario = Name;
    memset(Device, 0, sizeof(Device));
    Config->bLength = 9;
    Config->bDescriptorType = USB_CONFIGURATION_DESCRIPTOR_TYPE;
    Config->bNumInterfaces = 1;
    Offset = Put(9, Interface, sizeof(Interface));
    Offset = Put(Offset, Tail, TailLength);
    Config->wTotalLength = (USHORT)Offset;
    DeviceLength = Transferred ? Transferred : Offset;
    Selected = 0;

    Status = Start(&Object);
    if (Good)
    {
        CHECK(NT_SUCCESS(Status));
        CHECK(Selected == 1);
        CHECK(Usb.HidDescriptor == (PHID_DESCRIPTOR)((PUCHAR)Usb.ConfigurationDescriptor + HidOffset));
    }
    else
    {
        CHECK(!NT_SUCCESS(Status));
        CHECK(Selected == 0);
    }
    free(Usb.ConfigurationDescriptor);
    free(Usb.DeviceDescriptor);
}
int main(void)
{
    static const UCHAR One[] = { 9, 0x21, 0x11, 0x01, 0, 1, 0x22, 0x40, 0x00, 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR Two[] = { 12, 0x21, 0x11, 0x01, 0, 2, 0x22, 0x40, 0x00, 0x23, 0x10, 0x00, 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR Vendor[] = { 4, 0x41, 0, 0, 9, 0x21, 0x11, 0x01, 0, 1, 0x22, 0x40, 0x00, 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR None[] = { 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR NoReport[] = { 9, 0x21, 0x11, 0x01, 0, 0, 0x22, 0x40, 0x00, 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR Short[] = { 7, 0x21, 0x11, 0x01, 0, 1, 0x22, 7, 5, 0x81, 3, 8, 0, 10 };
    static const UCHAR Cut[] = { 9, 0x21, 0x11, 0x01, 0 };

    Run("one class descriptor", One, sizeof(One), 0, 1, 18);
    Run("two class descriptors", Two, sizeof(Two), 0, 1, 18);
    Run("vendor descriptor first", Vendor, sizeof(Vendor), 0, 1, 22);
    Run("no HID descriptor", None, sizeof(None), 0, 0, 0);
    Run("no report descriptor", NoReport, sizeof(NoReport), 0, 0, 0);
    Run("HID descriptor too short", Short, sizeof(Short), 0, 0, 0);
    Run("HID descriptor past the end", Cut, sizeof(Cut), 0, 0, 0);
    Run("total length past the transfer", One, sizeof(One), 20, 0, 0);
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
        print('\n'.join(line for line in result.stderr.splitlines() if 'ERROR' in line))
print('failed' if failed else 'passed')
sys.exit(1 if failed else 0)
