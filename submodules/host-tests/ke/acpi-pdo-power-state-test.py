# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the power state with which the ACPI driver starts a device
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#define TRUE 1
#define FALSE 0
#define PAGED_CODE() ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define ACPI_SUCCESS(s) (!(s))
#define ACPI_FAILURE(s) (s)
#define AE_OK 0
#define AE_NOT_FOUND 5
#define AE_BAD_PARAMETER 0x1001
#define return_VALUE(x) return x
#define DO_DEVICE_INITIALIZING 0x80
#define INITIALIZE_PNP_STATE(x) ((void)0)
#define ExAcquireFastMutex(m) ((void)0)
#define ExReleaseFastMutex(m) ((void)0)
typedef void VOID, *PVOID;
typedef unsigned char UINT8, BOOLEAN;
typedef unsigned int ULONG, ACPI_STATUS;
typedef struct acpi_device *ACPI_HANDLE;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;
typedef struct { PVOID DeviceExtension; ULONG Flags; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { BOOLEAN IsFDO; PDEVICE_OBJECT Self; DEVICE_POWER_STATE DevicePowerState; int SystemPowerState; } COMMON;
typedef struct { COMMON Common; PDEVICE_OBJECT ParentFdo; ACPI_HANDLE AcpiHandle; BOOLEAN DockDevice; LIST_ENTRY Link; } PDO_DEVICE_DATA, *PPDO_DEVICE_DATA;
typedef struct { COMMON Common; int Mutex; LIST_ENTRY ListOfPDOs; ULONG NumPDOs; } FDO_DEVICE_DATA, *PFDO_DEVICE_DATA;
struct acpi_device
{
    ACPI_HANDLE handle;
    struct acpi_device *parent;
    struct { int power_manageable; } flags;
    struct { char *bus_id; } pnp;
    struct { int state; struct { int explicit_get, power_resources; } flags; } power;
    int power_lock;
    /* What the firmware has for it */
    int Known, Dock, Psc, PscFails, Inferred, InferredFails;
};
static void InsertTailList(LIST_ENTRY *h, LIST_ENTRY *e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void acpi_bus_data_handler(void) { }
static ACPI_STATUS AcpiGetData(ACPI_HANDLE h, void (*Handler)(void), void **Out) { if (!h->Known) return AE_NOT_FOUND; *Out = h; return AE_OK; }
static ACPI_STATUS AcpiGetHandle(ACPI_HANDLE h, const char *Name, ACPI_HANDLE *Out) { return h->Dock ? AE_OK : AE_NOT_FOUND; }
static ACPI_STATUS acpi_evaluate_integer(ACPI_HANDLE h, const char *Name, void *Arguments, unsigned long long *Out) { if (h->PscFails) return AE_NOT_FOUND; *Out = h->Psc; return AE_OK; }
static int acpi_power_get_inferred_state(struct acpi_device *d) { if (d->InferredFails) return AE_NOT_FOUND; d->power.state = d->Inferred; return 0; }
'''

MAIN = r'''
static struct acpi_device Parent, Acpi;
static int Starts(BOOLEAN Handle, DEVICE_POWER_STATE Expected)
{
    static FDO_DEVICE_DATA Fdo;
    static PDO_DEVICE_DATA Data;
    static DEVICE_OBJECT Bus, Pdo;
    Fdo.ListOfPDOs.Flink = Fdo.ListOfPDOs.Blink = &Fdo.ListOfPDOs;
    Fdo.Common.Self = &Bus;
    Pdo.DeviceExtension = &Data;
    Pdo.Flags = DO_DEVICE_INITIALIZING;
    Acpi.handle = &Acpi;
    Data.AcpiHandle = Handle ? &Acpi : NULL;
    Bus_InitializePdo(&Pdo, &Fdo);
    if (Data.Common.DevicePowerState != Expected) printf("  state %d\n", Data.Common.DevicePowerState);
    return Data.Common.DevicePowerState == Expected && Data.ParentFdo == &Bus && Fdo.NumPDOs == 1 && Fdo.ListOfPDOs.Flink == &Data.Link && !Pdo.Flags && Data.DockDevice == Acpi.Dock;
}
/* With a method that reports the state */
static int Reported(int State, DEVICE_POWER_STATE Expected)
{
    Acpi.Known = Acpi.flags.power_manageable = Acpi.power.flags.explicit_get = 1;
    Acpi.Psc = State;
    return Starts(TRUE, Expected);
}
static int NoHandle(void) { return Starts(FALSE, PowerDeviceD0); }
static int Unknown(void) { return Starts(TRUE, PowerDeviceD0); }
static int UnknownDock(void) { Acpi.Dock = 1; return Starts(TRUE, PowerDeviceD0); }
static int D0(void) { return Reported(ACPI_STATE_D0, PowerDeviceD0); }
static int D1(void) { return Reported(ACPI_STATE_D1, PowerDeviceD1); }
static int D2(void) { return Reported(ACPI_STATE_D2, PowerDeviceD2); }
static int D3(void) { return Reported(ACPI_STATE_D3_HOT, PowerDeviceD3); }
static int PscFails(void) { Acpi.PscFails = 1; return Reported(ACPI_STATE_D3_HOT, PowerDeviceD0); }
static int Resources(int Fails, DEVICE_POWER_STATE Expected)
{
    Acpi.Known = Acpi.flags.power_manageable = Acpi.power.flags.power_resources = 1;
    Acpi.Inferred = ACPI_STATE_D2;
    Acpi.InferredFails = Fails;
    return Starts(TRUE, Expected);
}
static int Inferred(void) { return Resources(0, PowerDeviceD2); }
static int InferredFails(void) { return Resources(1, PowerDeviceD0); }
static int OfParent(void) { Acpi.Known = 1; Acpi.parent = &Parent; Parent.power.state = ACPI_STATE_D1; return Starts(TRUE, PowerDeviceD1); }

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
    Case("device without a firmware object", NoHandle);
    Case("firmware object without a device", Unknown);
    Case("dock without a device", UnknownDock);
    Case("state D0", D0);
    Case("state D1", D1);
    Case("state D2", D2);
    Case("state D3", D3);
    Case("state that cannot be read", PscFails);
    Case("state of the power resources", Inferred);
    Case("power resources that cannot be read", InferredFails);
    Case("state of the parent", OfParent);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()


def read(path):
    return (options.root / 'drivers/bus/acpi' / path).read_text(errors='replace').replace('\r\n', '\n')


def function(source, name):
    return 'static int ' + re.search(r'(?m)^' + name + r' ?\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


states = ''.join(re.findall(r'(?m)^#define ACPI_STATE_(?:UNKNOWN|D\d\w*) .*\n', read('acpica/include/actypes.h')))
bus = read('busmgr/bus.c')
code = [PREFIX, states, *(function(bus, name) for name in ('acpi_bus_get_device', 'acpi_bus_get_power_locked', 'acpi_bus_get_power')),
        function(read('pnp.c'), 'Bus_InitializePdo').replace('static int', 'static void', 1), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    command = [options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-o', str(binary), str(path)]
    # A state that nothing set must not happen to be zero
    pattern = '-ftrivial-auto-var-init=pattern'
    path.write_text('int main(void) { return 0; }\n')
    if not subprocess.run([*command, pattern, '-Werror'], capture_output=True).returncode:
        command.append(pattern)
    path.write_text('\n'.join(code))
    subprocess.run(command, check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
