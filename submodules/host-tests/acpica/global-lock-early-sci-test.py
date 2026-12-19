#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The global lock handler finds its pending lock when the SCI arrives as the lock event is enabled
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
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
source = (pathlib.Path(args.root) / 'drivers/bus/acpi/acpica/events/evglock.c').read_text()
function = re.search(r'(?ms)^ACPI_STATUS\nAcpiEvInitGlobalLockHandler \(\n    void\)\n\{.*?^\}\n', source)
if not function:
    raise RuntimeError('AcpiEvInitGlobalLockHandler not found in evglock.c')

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#define __LIBERNT__ 1
#define TRUE 1
#define FALSE 0
#define AE_OK 0
#define AE_ERROR 1
#define AE_NO_MEMORY 4
#define AE_NO_HARDWARE_RESPONSE 0x18
#define ACPI_EVENT_GLOBAL 1
#define ACPI_INTERRUPT_HANDLED 1
#define ACPI_FAILURE(Status) ((Status) != AE_OK)
#define ACPI_FUNCTION_TRACE(Name)
#define return_ACPI_STATUS(Status) return (Status)
#define ACPI_ERROR(Arguments)
#define CHECK(x) do { if (!(x)) { printf("%s: %d: %s failed\n", Case, __LINE__, #x); exit(1); } } while (0)
typedef unsigned int UINT32;
typedef UINT32 ACPI_STATUS;
typedef unsigned char BOOLEAN;
typedef void *ACPI_SPINLOCK;
typedef UINT32 (*ACPI_EVENT_HANDLER)(void *Context);

static BOOLEAN AcpiGbl_ReducedHardware, AcpiGbl_UseGlobalLock, AcpiGbl_GlobalLockPresent, AcpiGbl_GlobalLockPending;
static ACPI_SPINLOCK AcpiGbl_GlobalLockPendingLock;
static int LockStorage, Created, Deleted, Events, EventsWithoutLock, EventPending, Installs;
static ACPI_STATUS InstallResult, CreateResult;
static const char *Case;

static ACPI_STATUS AcpiOsCreateLock(ACPI_SPINLOCK *Lock)
{
    if (CreateResult != AE_OK)
        return CreateResult;
    *Lock = &LockStorage;
    Created++;
    return AE_OK;
}
__attribute__((unused)) static void AcpiOsDeleteLock(ACPI_SPINLOCK Lock) { if (Lock == &LockStorage) Deleted++; }

static UINT32 AcpiEvGlobalLockHandler(void *Context)
{
    (void)Context;
    Events++;
    if (!AcpiGbl_GlobalLockPendingLock)
        EventsWithoutLock++;
    return ACPI_INTERRUPT_HANDLED;
}

/* Firmware that left GBL_STS set raises the SCI as soon as GBL_EN is set */
static ACPI_STATUS AcpiInstallFixedEventHandler(UINT32 Event, ACPI_EVENT_HANDLER Handler, void *Context)
{
    (void)Event;
    Installs++;
    if (InstallResult == AE_OK && EventPending)
        Handler(Context);
    return InstallResult;
}

@FUNCTION@

static ACPI_STATUS Run(const char *Name, ACPI_STATUS Result, int Pending, ACPI_STATUS Create)
{
    Case = Name;
    AcpiGbl_ReducedHardware = FALSE;
    AcpiGbl_UseGlobalLock = TRUE;
    AcpiGbl_GlobalLockPresent = FALSE;
    AcpiGbl_GlobalLockPending = TRUE;
    AcpiGbl_GlobalLockPendingLock = NULL;
    Created = Deleted = Events = EventsWithoutLock = Installs = 0;
    InstallResult = Result;
    CreateResult = Create;
    EventPending = Pending;
    return AcpiEvInitGlobalLockHandler();
}

int main(void)
{
    ACPI_STATUS Status;

    Status = Run("pending event", AE_OK, 1, AE_OK);
    CHECK(Status == AE_OK);
    CHECK(Events == 1);
    CHECK(EventsWithoutLock == 0);
    CHECK(AcpiGbl_GlobalLockPendingLock == &LockStorage);
    CHECK(AcpiGbl_GlobalLockPresent);
    CHECK(!AcpiGbl_GlobalLockPending);

    Status = Run("no pending event", AE_OK, 0, AE_OK);
    CHECK(Status == AE_OK);
    CHECK(Events == 0);
    CHECK(Created == 1 && Deleted == 0);
    CHECK(AcpiGbl_GlobalLockPendingLock == &LockStorage);
    CHECK(AcpiGbl_GlobalLockPresent);

    Status = Run("no global lock hardware", AE_NO_HARDWARE_RESPONSE, 0, AE_OK);
    CHECK(Status == AE_OK);
    CHECK(!AcpiGbl_GlobalLockPresent);
    CHECK(Created == Deleted);
    CHECK(AcpiGbl_GlobalLockPendingLock == NULL);

    Status = Run("no memory for the pending lock", AE_OK, 1, AE_NO_MEMORY);
    CHECK(Status == AE_NO_MEMORY);
    CHECK(Installs == 0);
    CHECK(Events == 0);
    CHECK(Created == 0);
    CHECK(AcpiGbl_GlobalLockPendingLock == NULL);
    CHECK(!AcpiGbl_GlobalLockPresent);
    CHECK(AcpiGbl_GlobalLockPending);

    Status = Run("handler installation fails", AE_ERROR, 1, AE_OK);
    CHECK(Status == AE_ERROR);
    CHECK(Installs == 1);
    CHECK(Events == 0);
    CHECK(Created == 1 && Deleted == 1);
    CHECK(AcpiGbl_GlobalLockPendingLock == NULL);
    CHECK(!AcpiGbl_GlobalLockPresent);

    puts("global lock early SCI: ok");
    return 0;
}
'''.replace('@FUNCTION@', function.group(0))

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=c99', '-Wall', '-Werror', '-o', str(path / 'test'), str(path / 'test.c')], check=True)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
