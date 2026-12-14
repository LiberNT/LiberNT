#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A WDDM adapter's identity is read from the graphics kernel once per adapter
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
source = (pathlib.Path(args.root) / 'dll/directx/wine/wined3d/directx.c').read_text()
failures = 0


def check(condition, what):
    global failures
    if not condition:
        print('FAIL ' + what)
        failures += 1


def extract(name):
    match = re.search(r'(?ms)^[A-Za-z_ ]*\b' + name + r'\(.*?^\}\n', source)
    return match.group(0) + '\n' if match else None


query = 'wined3d_get_wddm_adapter_identifier('
getter = extract('wined3d_adapter_get_identifier')
helper = extract('wined3d_adapter_apply_wddm_identifier')
copy = extract('wined3d_copy_name')
check(getter is not None and query not in getter, 'reading an adapter identifier does not query the graphics kernel itself')
check(helper is not None and helper.count(query) == 1, 'one place queries the graphics kernel for the identity')
check(source.count(query) == 1, 'nothing else in the adapter code queries the identity')

fixture = r'''
#include <stdio.h>
#include <string.h>
typedef int BOOL;
typedef unsigned int DWORD;
typedef unsigned int D3DKMT_HANDLE;
typedef union { long long QuadPart; } LARGE_INTEGER;
#define TRUE 1
#define FALSE 0
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define min(a, b) ((a) < (b) ? (a) : (b))
struct wined3d_adapter_identifier
{
    char *driver;
    unsigned int driver_size;
    char *description;
    unsigned int description_size;
    LARGE_INTEGER driver_version;
    DWORD vendor_id;
    DWORD device_id;
    DWORD subsystem_id;
    DWORD revision;
};
struct wined3d_driver_info
{
    const char *name;
    char description[512];
};
struct wined3d_adapter
{
    struct wined3d_driver_info driver_info;
    D3DKMT_HANDLE kmt_adapter;
    struct wined3d_adapter_identifier wddm_identifier;
    char wddm_driver[512];
    char wddm_description[512];
    BOOL wddm_identifier_queried;
    BOOL software_rasterizer;
};

static int Queries;
static int KernelAnswers = 1;

static void wined3d_get_wddm_adapter_identifier(D3DKMT_HANDLE kmt_adapter, struct wined3d_adapter_identifier *identifier)
{
    Queries++;
    if (!KernelAnswers)
        return;
    identifier->vendor_id = 0x10de;
    identifier->device_id = 0x27ba + kmt_adapter;
    identifier->subsystem_id = 0x230617aa;
    identifier->revision = 0xa1;
    snprintf(identifier->description, identifier->description_size, "Kernel adapter %u", kmt_adapter);
    snprintf(identifier->driver, identifier->driver_size, "kerneldriver.dll");
    identifier->driver_version.QuadPart = 0x0020000f00002620ll;
}
'''

harness = r'''
static int Failures;

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s\n", What);
        Failures++;
    }
}

static void Base(struct wined3d_adapter_identifier *Identifier, char *Driver, unsigned int DriverSize, char *Description, unsigned int DescriptionSize)
{
    memset(Identifier, 0, sizeof(*Identifier));
    memset(Driver, 'x', DriverSize);
    memset(Description, 'x', DescriptionSize);
    Identifier->driver = Driver;
    Identifier->driver_size = DriverSize;
    Identifier->description = Description;
    Identifier->description_size = DescriptionSize;
    Identifier->driver_version.QuadPart = 7;
    Identifier->vendor_id = 0x1234;
    Identifier->device_id = 0x1111;
}

int main(void)
{
    static struct wined3d_adapter First, Second, Silent, Software;
    struct wined3d_adapter_identifier Identifier;
    char Driver[64], Description[64], Small[8];

    First.driver_info.name = "base.dll";
    strcpy(First.driver_info.description, "Base adapter");
    First.kmt_adapter = 1;
    Second = First;
    Second.kmt_adapter = 2;
    Silent = First;
    Silent.kmt_adapter = 3;
    Software = First;
    Software.kmt_adapter = 4;
    Software.software_rasterizer = TRUE;

    Base(&Identifier, Driver, sizeof(Driver), Description, sizeof(Description));
    wined3d_adapter_apply_wddm_identifier(&First, &Identifier);
    Check(Queries == 1, "the first read asks the graphics kernel");
    Check(Identifier.vendor_id == 0x10de && Identifier.device_id == 0x27bb, "the kernel's device identifiers are reported");
    Check(Identifier.subsystem_id == 0x230617aa && Identifier.revision == 0xa1, "the kernel's subsystem and revision are reported");
    Check(!strcmp(Description, "Kernel adapter 1") && !strcmp(Driver, "kerneldriver.dll"), "the kernel's names are reported");
    Check(Identifier.driver_version.QuadPart == 0x0020000f00002620ll, "the kernel's driver version is reported");

    Base(&Identifier, Driver, sizeof(Driver), Description, sizeof(Description));
    wined3d_adapter_apply_wddm_identifier(&First, &Identifier);
    Check(Queries == 1, "a second read of the same adapter does not ask again");
    Check(Identifier.vendor_id == 0x10de && Identifier.device_id == 0x27bb && Identifier.revision == 0xa1, "the second read reports the same identifiers");
    Check(!strcmp(Description, "Kernel adapter 1") && !strcmp(Driver, "kerneldriver.dll"), "the second read reports the same names");
    Check(Identifier.driver_version.QuadPart == 0x0020000f00002620ll, "the second read reports the same driver version");

    Base(&Identifier, Small, sizeof(Small), Description, 0);
    memset(Description, 'x', sizeof(Description));
    wined3d_adapter_apply_wddm_identifier(&First, &Identifier);
    Check(Queries == 1, "a read into small buffers does not ask again");
    Check(!strcmp(Small, "kerneld"), "a short buffer gets a terminated prefix");
    Check(Description[0] == 'x', "a buffer of no size is left alone");

    Base(&Identifier, Driver, sizeof(Driver), Description, sizeof(Description));
    wined3d_adapter_apply_wddm_identifier(&Second, &Identifier);
    Check(Queries == 2, "another adapter asks for its own identity");
    Check(Identifier.device_id == 0x27bc && !strcmp(Description, "Kernel adapter 2"), "another adapter reports its own identity");

    Base(&Identifier, Driver, sizeof(Driver), Description, sizeof(Description));
    wined3d_adapter_apply_wddm_identifier(&Software, &Identifier);
    Check(Identifier.vendor_id == 0x1234 && Identifier.device_id == 0x1111, "a software rasterizer doesn't take the identity of the display hardware");
    Software.wddm_identifier.vendor_id = 0x1414;
    Software.wddm_identifier.device_id = 0x008c;
    wined3d_adapter_apply_wddm_identifier(&Software, &Identifier);
    Check(Identifier.vendor_id == 0x1414 && Identifier.device_id == 0x008c, "a software rasterizer on the software adapter takes its identity");

    Queries = 2;
    KernelAnswers = 0;
    Base(&Identifier, Driver, sizeof(Driver), Description, sizeof(Description));
    wined3d_adapter_apply_wddm_identifier(&Silent, &Identifier);
    wined3d_adapter_apply_wddm_identifier(&Silent, &Identifier);
    Check(Queries == 3, "an adapter the kernel says nothing about is asked once too");
    Check(Identifier.vendor_id == 0x1234 && Identifier.device_id == 0x1111, "without a kernel answer the adapter's own identifiers stay");
    Check(!strcmp(Description, "Base adapter") && !strcmp(Driver, "base.dll"), "without a kernel answer the adapter's own names stay");
    Check(Identifier.driver_version.QuadPart == 7, "without a kernel answer the adapter's own driver version stays");
    return Failures != 0;
}
'''

if helper is not None and copy is not None:
    program = fixture + copy + helper + harness
    with tempfile.TemporaryDirectory() as temp:
        path = pathlib.Path(temp) / 'test.c'
        binary = pathlib.Path(temp) / 'test'
        path.write_text(program)
        subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(binary), str(path)], check=True)
        failures += subprocess.run([str(binary)]).returncode
print('%s: %d failure(s)' % ('FAIL' if failures else 'PASS', failures))
sys.exit(failures != 0)
