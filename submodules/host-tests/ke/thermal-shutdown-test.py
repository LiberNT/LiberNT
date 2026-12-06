#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise invalid thermal trips and failed input shutdown registration
# COPYRIGHT:   Copyright 2026 ZorroDJ <ugo@mydsl.it>
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', default='cc')
parser.add_argument('--input-only', action='store_true')
args = parser.parse_args()
root = pathlib.Path(args.root)
thermal = (root / 'ntos/po/thermzone.c').read_text()
apply = re.search(r'(?ms)^static\nPOP_THERMAL_ACTION\nPopThermalApply\(.*?^\}', thermal).group()
input_source = (root / 'subsystems/win/win32k/user/ntuser/input.c').read_text()
acpi_source = (root / 'drivers/bus/acpi/thermal.c').read_text()
trip_reader = re.search(r'(?ms)^static ACPI_STATUS AcpiThermalGetTripPoint\(.*?^\}', acpi_source).group()
raw = input_source[input_source.index('RawInputThreadMain(VOID)'):]
registration = raw[raw.rfind('\n', 0, raw.index('PoRequestShutdownEvent(&ShutdownEvent)')):raw.index('    for (;;)')]
fixture = r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
typedef uint32_t ULONG;
typedef unsigned char UCHAR, BOOLEAN;
typedef int32_t NTSTATUS;
typedef ULONG *PULONG;
typedef void *ACPI_HANDLE;
typedef char *ACPI_STRING;
typedef int ACPI_STATUS;
#define MAXULONG UINT32_MAX
#define AE_OK 0
#define AE_BAD_DATA 1
#define AE_NOT_FOUND 2
#define ACPI_FAILURE(s) ((s) != AE_OK)
static ULONG FirmwareTrip;
static ACPI_STATUS FirmwareStatus;
static ACPI_STATUS AcpiThermalGetInteger(ACPI_HANDLE h, ACPI_STRING n, PULONG v) {
    if (!FirmwareStatus) *v = FirmwareTrip;
    return FirmwareStatus;
}
typedef struct { ULONG CurrentTemperature, CriticalTripPoint, S4TransitionTripPoint;
                 ULONG ActiveTripPointCount, ActiveTripPoint[10], PollingPeriod; } INFO, *PACPI_THERMAL_INFORMATION_EX;
typedef struct { INFO Info; BOOLEAN Removing, Hibernate, Passive; UCHAR ActivePoint; } ZONE, *PPOP_THERMAL_ZONE;
typedef enum { PopThermalNoAction, PopThermalHibernateAction, PopThermalShutdownAction } POP_THERMAL_ACTION;
#define _Inout_
#define TRUE 1
#define FALSE 0
#define MAX_ACTIVE_COOLING_LEVELS 10
#define POP_THERMAL_NO_TRIP UINT32_MAX
#define ASSERT assert
#define DPRINT1(...) ((void)0)
#define ERR(...) ((void)0)
#define NT_SUCCESS(s) ((s) >= 0)
#define min(a,b) ((a)<(b)?(a):(b))
#define IOCTL_RUN_ACTIVE_COOLING_METHOD 1
static int PopThermalLockHeld(void) { return 1; }
static NTSTATUS PopThermalRequest(PPOP_THERMAL_ZONE z, int c, void *p, unsigned n, void *o, unsigned m) { return 0; }
static void PopThermalPassive(PPOP_THERMAL_ZONE z) { }
static void PopThermalArmTimer(PPOP_THERMAL_ZONE z, ULONG p) { }
'''
harness = r'''
static int FailedRegistration, Waits, Cleanups;
static NTSTATUS PoRequestShutdownEvent(void **event) {
    *event = FailedRegistration ? NULL : &Waits;
    return FailedRegistration ? (int32_t)0xc00002eb : 0;
}
static void RegisterInput(void) {
    void *ShutdownEvent = NULL;
    NTSTATUS Status = 0;
REGISTRATION
    assert(ShutdownEvent != NULL);
    ++Waits;
    goto Cleanup;
Cleanup:
    ++Cleanups;
}
static ZONE Zone(ULONG critical, ULONG hot, ULONG temperature) {
    ZONE z;
    memset(&z, 0, sizeof(z));
    z.Info.CurrentTemperature = temperature;
    z.Info.CriticalTripPoint = critical;
    z.Info.S4TransitionTripPoint = hot;
    return z;
}
int main(void) {
    ULONG trip;
    FirmwareTrip = 0;
    assert(AcpiThermalGetTripPoint(NULL, "_CRT", &trip) == AE_BAD_DATA && trip == UINT32_MAX);
    FirmwareTrip = UINT32_MAX;
    assert(AcpiThermalGetTripPoint(NULL, "_HOT", &trip) == AE_BAD_DATA && trip == UINT32_MAX);
    FirmwareStatus = AE_NOT_FOUND;
    assert(AcpiThermalGetTripPoint(NULL, "_CRT", &trip) == AE_NOT_FOUND && trip == UINT32_MAX);
    FirmwareStatus = AE_OK;
    FirmwareTrip = 3700;
    assert(AcpiThermalGetTripPoint(NULL, "_CRT", &trip) == AE_OK && trip == 3700);
#ifndef TEST_INPUT
    ZONE z = Zone(0, UINT32_MAX, 3010);
    assert(PopThermalApply(&z) == PopThermalNoAction);
    z = Zone(UINT32_MAX, 0, 3010);
    assert(PopThermalApply(&z) == PopThermalNoAction && !z.Hibernate);
    z = Zone(UINT32_MAX, UINT32_MAX, 3010);
    assert(PopThermalApply(&z) == PopThermalNoAction);
    z = Zone(3700, 3600, 3700);
    assert(PopThermalApply(&z) == PopThermalShutdownAction);
    z = Zone(3700, 3600, 3600);
    assert(PopThermalApply(&z) == PopThermalHibernateAction && z.Hibernate);
    assert(PopThermalApply(&z) == PopThermalNoAction);
    z.Info.CurrentTemperature = 3500;
    assert(PopThermalApply(&z) == PopThermalNoAction && !z.Hibernate);
#endif
    FailedRegistration = 1;
    RegisterInput();
    assert(Waits == 0 && Cleanups == 1);
    FailedRegistration = 0;
    RegisterInput();
    assert(Waits == 1 && Cleanups == 2);
    return 0;
}
'''.replace('REGISTRATION', registration)
with tempfile.TemporaryDirectory() as directory:
    source = pathlib.Path(directory) / 'thermal.c'
    binary = pathlib.Path(directory) / 'thermal'
    source.write_text(fixture + trip_reader + apply + harness)
    subprocess.run([args.cc, '-std=c11', '-Werror=implicit-function-declaration',
                    *(['-DTEST_INPUT'] if args.input_only else []),
                    '-fsanitize=address,undefined', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print('PASS: invalid/absent/valid thermal trips and shutdown registration failure')
