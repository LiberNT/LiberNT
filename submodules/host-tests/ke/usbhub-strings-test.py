# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check what the USB hub driver returns when it cannot read a string of a device
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define NTAPI
#define TRUE 1
#define DPRINT(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define UNICODE_NULL ((WCHAR)0)
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory memcpy
#define USB_HUB_TAG 0
#define MAXIMUM_USB_STRING_LENGTH 255
#define ExAllocatePoolWithTag(t, n, g) Allocate(n)
#define ExFreePoolWithTag(p, g) (Blocks--, free(p))
typedef int NTSTATUS;
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT, *PUSHORT, WCHAR, *PWSTR, *LPWSTR;
typedef unsigned int ULONG, *PULONG;
typedef void *PDEVICE_OBJECT;
typedef struct { UCHAR bLength, bDescriptorType; } USB_COMMON_DESCRIPTOR;
typedef struct { UCHAR bLength, bDescriptorType; WCHAR bString[1]; } USB_STRING_DESCRIPTOR, *PUSB_STRING_DESCRIPTOR;

static int Blocks, Asked, NoMemoryAt, NoLanguage, Broken, Symbols = 4;
static void *Allocate(size_t n) { if (++Asked == NoMemoryAt) return NULL; Blocks++; return memset(malloc(n), 0xEE, n); }
static USHORT USBH_GetDefaultLanguageId(void) { return 0x409; }
static NTSTATUS USBH_SelectLanguageId(PDEVICE_OBJECT d, USHORT Preferred, PUSHORT Out)
{
    if (NoLanguage || Preferred != 0x409) return STATUS_NOT_SUPPORTED;
    *Out = 0x407;
    return STATUS_SUCCESS;
}
static NTSTATUS USBH_SyncGetStringDescriptor(PDEVICE_OBJECT d, UCHAR Index, USHORT Language, PUSB_STRING_DESCRIPTOR Out, ULONG Size, PULONG Length, BOOLEAN Validate)
{
    if (Broken || Index != 3 || Language != 0x407) return STATUS_DEVICE_DATA_ERROR;
    Out->bLength = 2 + 2 * Symbols;
    for (int i = 0; i < Symbols; i++) ((UCHAR *)Out)[2 + 2 * i] = 'A' + i % 26;
    return STATUS_SUCCESS;
}
'''

MAIN = r'''
/* Gets a string in both ways: the status and the length are those of the serial number */
static int Serial(NTSTATUS Expected)
{
    LPWSTR Text = (LPWSTR)&Blocks;
    USHORT Length = 0x7777;
    NTSTATUS Status = USBH_GetSerialNumberString(NULL, &Text, &Length, 0, 3);
    if (Status != Expected) { printf("  status %08x\n", Status); return 0; }
    if (!NT_SUCCESS(Expected)) return !Text && !Length && !Blocks;
    if (!Text || Length != 2 * Symbols + 2 || Blocks != 1 || Text[0] != 'A' || Text[Symbols - 1] != 'A' + (Symbols - 1) % 26 || Text[Symbols]) return 0;
    free(Text);
    return 1;
}
static int Cached(int Expected)
{
    PWSTR Text = USBH_AllocDeviceString(NULL, 3, 0);
    if (!Expected) return !Text && !Blocks;
    if (!Text || Blocks != 1 || Text[0] != 'A' || Text[Symbols - 1] != 'A' + (Symbols - 1) % 26 || Text[Symbols]) return 0;
    free(Text);
    return 1;
}
static int SerialWorks(void) { return Serial(STATUS_SUCCESS); }
static int SerialLongest(void) { Symbols = 126; return Serial(STATUS_SUCCESS); }
static int SerialFirst(void) { NoMemoryAt = 1; return Serial(STATUS_INSUFFICIENT_RESOURCES); }
static int SerialSecond(void) { NoMemoryAt = 2; return Serial(STATUS_INSUFFICIENT_RESOURCES); }
static int SerialLanguage(void) { NoLanguage = 1; return Serial(STATUS_NOT_SUPPORTED); }
static int SerialBroken(void) { Broken = 1; return Serial(STATUS_INSUFFICIENT_RESOURCES); }
static int SerialEmpty(void) { Symbols = 0; return Serial(STATUS_INSUFFICIENT_RESOURCES); }
static int CachedWorks(void) { return Cached(1); }
static int CachedFirst(void) { NoMemoryAt = 1; return Cached(0); }
static int CachedSecond(void) { NoMemoryAt = 2; return Cached(0); }
static int CachedLanguage(void) { NoLanguage = 1; return Cached(0); }
static int CachedBroken(void) { Broken = 1; return Cached(0); }
static int CachedEmpty(void) { Symbols = 0; return Cached(0); }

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
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) { Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
int main(void)
{
    Case("serial number", SerialWorks);
    Case("longest serial number", SerialLongest);
    Case("serial number without memory for the descriptor", SerialFirst);
    Case("serial number without memory for the string", SerialSecond);
    Case("serial number without a language", SerialLanguage);
    Case("serial number that cannot be read", SerialBroken);
    Case("empty serial number", SerialEmpty);
    Case("device string", CachedWorks);
    Case("device string without memory for the descriptor", CachedFirst);
    Case("device string without memory for the string", CachedSecond);
    Case("device string without a language", CachedLanguage);
    Case("device string that cannot be read", CachedBroken);
    Case("empty device string", CachedEmpty);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

source = (options.root / 'drivers/usb/usbhub/usbhub.c').read_text(errors='replace').replace('\r\n', '\n')


def function(name):
    return re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


code = [PREFIX, 'static NTSTATUS ' + function('USBH_GetSerialNumberString'), 'static PWSTR ' + function('USBH_AllocDeviceString'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
