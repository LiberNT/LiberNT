#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     After a refused ExitBootServices the loader only reads the memory map again before retrying
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'bootloader/uefi/memory.c').read_text()

match = re.search(r'^VOID\nUefiLeaveBootServices\(VOID\)\n\{.*?^\}\n', source, re.M | re.S)
if not match:
    raise RuntimeError('UefiLeaveBootServices not found in bootloader/uefi/memory.c')
leave = match.group(0)

fixture = r'''
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG;
typedef size_t UINTN;
typedef intptr_t INTN;
typedef UINTN EFI_STATUS;
typedef void *EFI_HANDLE, *PVOID;
typedef const char *PCSTR;
#define VOID void
#define TRUE 1
#define FALSE 0
#define EFI_SUCCESS 0
#define EFI_INVALID_PARAMETER (((UINTN)1 << (sizeof(UINTN) * 8 - 1)) | 2)
#define EFI_ERROR(Status) ((INTN)(Status) < 0)
#define UEFI_MAP_RETRIES 8
#define ASSERT(Condition) do { if (!(Condition)) { Note("assert"); } } while (0)

static char Trace[512];
static unsigned Refusals, Halts, ForeignCalls;
static UINTN CurrentKey = 100, ReadKey;
static BOOLEAN BootServicesExitedFlag;
static UINTN UefiExitMapSize, UefiExitDescriptorSize;
static EFI_HANDLE GlobalImageHandle;

static void Note(const char *What)
{
    strncat(Trace, What, sizeof(Trace) - strlen(Trace) - 2);
    strncat(Trace, " ", sizeof(Trace) - strlen(Trace) - 1);
}

static EFI_STATUS ExitBootServices(EFI_HANDLE Image, UINTN MapKey)
{
    (void)Image;
    Note("exit");
    if (Refusals)
    {
        Refusals--;
        CurrentKey++;
        return EFI_INVALID_PARAMETER;
    }
    return MapKey == CurrentKey ? EFI_SUCCESS : EFI_INVALID_PARAMETER;
}

typedef struct { EFI_STATUS (*ExitBootServices)(EFI_HANDLE, UINTN); } BOOT_SERVICES_STUB;
typedef struct { BOOT_SERVICES_STUB *BootServices; } SYSTEM_TABLE_STUB;
static BOOT_SERVICES_STUB Services = { ExitBootServices };
static SYSTEM_TABLE_STUB SystemTableStub = { &Services };
static SYSTEM_TABLE_STUB *GlobalSystemTable = &SystemTableStub;

static BOOLEAN UefiReadMemoryMap(BOOLEAN MayAllocate, UINTN *MapKey, UINTN *MapSize, UINTN *DescriptorSize)
{
    Note(MayAllocate ? "map+alloc" : "map");
    *MapKey = ReadKey = CurrentKey;
    *MapSize = 48 * 40;
    *DescriptorSize = 48;
    return TRUE;
}

static void OslTrace(PCSTR Format, ...)
{
    (void)Format;
    Note(BootServicesExitedFlag ? "trace-after-exit" : "trace-firmware");
    if (!BootServicesExitedFlag)
        ForeignCalls++;
}

static void FwPrint(const void *Format, ...) { (void)Format; Note("print"); }
static void FwHalt(void) { Halts++; Note("halt"); }
static void UdpLogClose(void) { Note("udp-close"); }
static void BootLogClose(void) { Note("log-close"); }

%(leave)s

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s [%%s]\n", __FILE__, __LINE__, #e, Trace); } } while (0)

static const char *LastExit(void)
{
    const char *Last = NULL, *Next = Trace;

    while ((Next = strstr(Next, "exit ")) != NULL)
    {
        if (Next == Trace || Next[-1] == ' ')
            Last = Next;
        Next++;
    }
    return Last;
}

static void Run(unsigned RefuseCount)
{
    Trace[0] = 0;
    Refusals = RefuseCount;
    Halts = ForeignCalls = 0;
    BootServicesExitedFlag = FALSE;
    UefiLeaveBootServices();
}

int main(void)
{
    Run(0);
    CHECK(BootServicesExitedFlag && Halts == 0);
    CHECK(!strcmp(Trace, "udp-close log-close map+alloc exit "));

    Run(1);
    CHECK(BootServicesExitedFlag && Halts == 0);
    CHECK(ForeignCalls == 0);
    CHECK(!strncmp(Trace, "udp-close log-close map+alloc exit map exit ", strlen("udp-close log-close map+alloc exit map exit ")));
    CHECK(strstr(Trace, "trace-after-exit") != NULL);

    Run(3);
    CHECK(BootServicesExitedFlag && Halts == 0);
    CHECK(ForeignCalls == 0);
    CHECK(!strncmp(Trace, "udp-close log-close map+alloc exit map exit map exit map exit ",
                   strlen("udp-close log-close map+alloc exit map exit map exit map exit ")));

    Run(UEFI_MAP_RETRIES);
    CHECK(!BootServicesExitedFlag && Halts == 1);
    CHECK(strstr(Trace, "trace-firmware") != NULL);
    CHECK(strstr(Trace, "trace-firmware") > LastExit());
    CHECK(strstr(Trace, "assert") == NULL);

    printf("exit-boot-services: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory(prefix='exit-boot-services-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture % {'leave': leave})
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                    str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    result = subprocess.run([str(path / 'test')], capture_output=True, text=True, timeout=60)
    print(result.stdout, end='')
    sys.exit(result.returncode)
