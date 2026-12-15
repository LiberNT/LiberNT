# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the strings the USB hub driver makes of descriptors with any length
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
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
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define UNICODE_NULL ((WCHAR)0)
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory memcpy
#define MAKELANGID(p, s) (((s) << 10) | (p))
#define LANG_ENGLISH 9
#define SUBLANG_ENGLISH_US 1
#define LANGIDFROMLCID(l) (l)
#define USB_HUB_TAG 0
#define MAXIMUM_USB_STRING_LENGTH 255
#define URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE 11
#define USB_STRING_DESCRIPTOR_TYPE 3
#define ExAllocatePoolWithTag(t, n, g) Allocate(n)
#define ExFreePoolWithTag(p, g) (Blocks--, free(p))
#define RtlStringCbPrintfW(...) STATUS_SUCCESS
#define wcslen Wcslen
typedef int NTSTATUS;
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT, *PUSHORT, WCHAR, *PWSTR, *LPWSTR, *PWCHAR;
typedef unsigned int ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef void *PDEVICE_OBJECT;
typedef struct { UCHAR bLength, bDescriptorType; } USB_COMMON_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType; WCHAR bString[1]; } USB_STRING_DESCRIPTOR, *PUSB_STRING_DESCRIPTOR;
typedef struct _URB_CONTROL_DESCRIPTOR_REQUEST { struct { USHORT Function, Length; } Hdr; void *TransferBuffer; ULONG TransferBufferLength; UCHAR Index, DescriptorType; USHORT LanguageId; } URB, *PURB;
typedef enum { DeviceTextDescription, DeviceTextLocationInformation } DEVICE_TEXT_TYPE;
typedef struct { struct { struct { DEVICE_TEXT_TYPE DeviceTextType; USHORT LocaleId; } QueryDeviceText; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; IO_STACK_LOCATION Stack; } IRP, *PIRP;
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
typedef struct { ULONG HubNumber; } USBHUB_FDO_EXTENSION, *PUSBHUB_FDO_EXTENSION;
typedef struct { struct { PDEVICE_OBJECT SelfDevice; } Common; PUSBHUB_FDO_EXTENSION HubExtension, RootHubExtension; USHORT PortNumber; struct { UCHAR iProduct; } DeviceDescriptor; void *DeviceHandle; BOOLEAN IgnoringHwSerial; ULONG PortPdoFlags; PWSTR ProductString; } USBHUB_PORT_PDO_EXTENSION, *PUSBHUB_PORT_PDO_EXTENSION;
#define USBHUB_PDO_FLAG_INIT_PORT_FAILED 1

/* Every block has exactly the size that was asked for */
static int Blocks;
static size_t Size;
static void *Allocate(size_t n) { Blocks++; Size = n; return memset(malloc(n), 0xEE, n); }
static WCHAR Generic[] = {'U', 'S', 'B', 0}, *GenericUSBDeviceString = Generic;
static size_t Wcslen(const WCHAR *s) { size_t n = 0; while (s[n]) n++; return n; }
static USHORT USBH_GetDefaultLanguageId(void) { return 0x409; }
static NTSTATUS USBH_SelectLanguageId(PDEVICE_OBJECT d, USHORT Preferred, PUSHORT Out) { *Out = Preferred; return STATUS_SUCCESS; }
static void USBH_CacheDeviceStrings(PUSBHUB_PORT_PDO_EXTENSION p) { }

/* The device: bLength is Bytes, and the characters are A, B, C... */
static int Bytes;
static NTSTATUS USBH_SyncSubmitUrb(PDEVICE_OBJECT d, PURB Urb)
{
    UCHAR Answer[256];
    for (int i = 0; i < 256; i++) Answer[i] = i & 1 ? 0 : 'A' + (i / 2 - 1) % 26;
    Answer[0] = Bytes; Answer[1] = USB_STRING_DESCRIPTOR_TYPE;
    /* The half character at the end of an odd length */
    if (Bytes & 1) Answer[Bytes - 1] = 'x';
    if (Urb->TransferBufferLength > Bytes) Urb->TransferBufferLength = Bytes;
    memcpy(Urb->TransferBuffer, Answer, Urb->TransferBufferLength);
    return STATUS_SUCCESS;
}
'''

MAIN = r'''
/* All whole characters, a terminator, and nothing else */
static int Right(PWSTR Text)
{
    size_t Count = (Bytes - 2) / 2;
    if (!Text || Blocks != 1) { printf("  length %d: no string\n", Bytes); return 0; }
    if (Size != 2 * Count + 2) { printf("  length %d: %zu bytes for %zu characters and a terminator\n", Bytes, Size, Count); return 0; }
    for (size_t i = 0; i < Count; i++) if (Text[i] != 'A' + i % 26) { printf("  length %d: wrong character %zu\n", Bytes, i); return 0; }
    if (Text[Count]) { printf("  length %d: not terminated\n", Bytes); return 0; }
    free(Text); Blocks--;
    return 1;
}
static int Serial(int b)
{
    LPWSTR Text;
    USHORT Length;
    NTSTATUS Status;
    Bytes = b;
    Status = USBH_GetSerialNumberString(NULL, &Text, &Length, 0, 1);
    if (b < 4) { if (Text) printf("  length %d: a string without a character\n", b); return !NT_SUCCESS(Status) && !Text && !Length && !Blocks; }
    return NT_SUCCESS(Status) && Length == Size && Right(Text);
}
static int Cached(int b)
{
    PWSTR Text;
    Bytes = b;
    Text = USBH_AllocDeviceString(NULL, 1, 0);
    if (b < 4) { if (Text) printf("  length %d: a string without a character\n", b); return !Text && !Blocks; }
    return Right(Text);
}
static int Asked(int b)
{
    USBHUB_PORT_PDO_EXTENSION Port = {{0}};
    IRP Irp = {{STATUS_NOT_SUPPORTED}};
    NTSTATUS Status;
    PWSTR Text;
    Bytes = b; Port.DeviceHandle = &Port; Port.DeviceDescriptor.iProduct = 1;
    Status = USBH_PdoQueryDeviceText(&Port, &Irp);
    Text = (PWSTR)Irp.IoStatus.Information;
    if (!NT_SUCCESS(Status) || !Text) return 0;
    if (b >= 4) return Right(Text);
    if (Blocks != 1 || Size != sizeof(Generic) || memcmp(Text, Generic, Size)) { printf("  length %d: not the general name\n", b); return 0; }
    free(Text); Blocks--;
    return 1;
}
static int Even(int (*Get)(int)) { for (int b = 4; b < 256; b += 2) if (!Get(b)) return 0; return 1; }
static int Odd(int (*Get)(int)) { for (int b = 5; b < 256; b += 2) if (!Get(b)) return 0; return 1; }
static int None(int (*Get)(int)) { return Get(2); }
static int Half(int (*Get)(int)) { return Get(3); }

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
static void Case(const char *What, int (*Test)(int (*)(int)), int (*Get)(int))
{
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) { Result = Test(Get) ? 0 : 1; fflush(stdout); _exit(Result); }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
int main(void)
{
    Case("serial number, every even length", Even, Serial);
    Case("serial number, every odd length", Odd, Serial);
    Case("serial number, no character", None, Serial);
    Case("serial number, half a character", Half, Serial);
    Case("kept string, every even length", Even, Cached);
    Case("kept string, every odd length", Odd, Cached);
    Case("kept string, no character", None, Cached);
    Case("kept string, half a character", Half, Cached);
    Case("device text, every even length", Even, Asked);
    Case("device text, every odd length", Odd, Asked);
    Case("device text, no character", None, Asked);
    Case("device text, half a character", Half, Asked);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'drivers/usb/usbhub'
usbhub, pnp = ((folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('usbhub.c', 'pnp.c'))


def function(source, result, name):
    return 'static ' + result + ' ' + re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


code = [PREFIX]
code += [function(usbhub, *f) for f in (('NTSTATUS', 'USBH_SyncGetStringDescriptor'), ('NTSTATUS', 'USBH_GetSerialNumberString'), ('PWSTR', 'USBH_AllocDeviceString'))]
code += [function(pnp, 'NTSTATUS', 'USBH_PdoQueryDeviceText'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
