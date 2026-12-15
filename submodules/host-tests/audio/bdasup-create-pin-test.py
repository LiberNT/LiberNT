# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that BdaCreatePin gives back its pin descriptor copy
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IN
#define OUT
#define NTAPI
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define NonPagedPool 0
#define RtlMoveMemory(d, s, n) memmove((d), (s), (n))
typedef int NTSTATUS;
typedef unsigned int ULONG;
typedef void *PVOID;
typedef struct { int Unused; } KSAUTOMATION_TABLE, *PKSAUTOMATION_TABLE;
typedef struct { const KSAUTOMATION_TABLE *AutomationTable; ULONG Flags, InstancesPossible; char PinDescriptor[64]; } KSPIN_DESCRIPTOR_EX, *PKSPIN_DESCRIPTOR_EX;
typedef struct { ULONG PinDescriptorsCount, PinDescriptorSize; const KSPIN_DESCRIPTOR_EX *PinDescriptors; } KSFILTER_DESCRIPTOR, *PKSFILTER_DESCRIPTOR;
typedef struct { const KSFILTER_DESCRIPTOR *Descriptor; PVOID Bag; } KSFILTER, *PKSFILTER;
typedef struct { int Unused; } KSFILTERFACTORY, *PKSFILTERFACTORY;
typedef struct { const KSFILTER_DESCRIPTOR *pFilterDescriptor; } BDA_FILTER_TEMPLATE;
typedef struct { const BDA_FILTER_TEMPLATE *FilterTemplate; } BDA_FILTER_INSTANCE_ENTRY, *PBDA_FILTER_INSTANCE_ENTRY;

static KSAUTOMATION_TABLE PinAutomationTable, Merged;
static KSFILTERFACTORY Factory;
static BDA_FILTER_INSTANCE_ENTRY Instance;
static KSPIN_DESCRIPTOR_EX Created;
static NTSTATUS CreateStatus;
static int Outstanding;

static PVOID AllocateItem(int Type, size_t Size) { Outstanding++; return calloc(1, Size); }
static void FreeItem(PVOID Item) { Outstanding--; free(Item); }
static PKSFILTERFACTORY KsFilterGetParentFilterFactory(PKSFILTER Filter) { return &Factory; }
static PBDA_FILTER_INSTANCE_ENTRY GetFilterInstanceEntry(PKSFILTERFACTORY Factory) { return &Instance; }
static NTSTATUS KsMergeAutomationTables(PKSAUTOMATION_TABLE *Target, PKSAUTOMATION_TABLE A, PKSAUTOMATION_TABLE B, PVOID Bag)
{
    *Target = &Merged;
    return STATUS_SUCCESS;
}
static NTSTATUS KsFilterCreatePinFactory(PKSFILTER Filter, const KSPIN_DESCRIPTOR_EX *Descriptor, ULONG *PinId)
{
    if (!NT_SUCCESS(CreateStatus))
        return CreateStatus;
    Created = *Descriptor;
    *PinId = 7;
    return STATUS_SUCCESS;
}
'''

MAIN = r'''
static int Checks, Failures;
static void Check(int Ok, const char *What)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s\n", What);
    }
}

int main(void)
{
    static KSPIN_DESCRIPTOR_EX Pins[2] = { { NULL, 1, 1 }, { NULL, 2, 4 } };
    static KSFILTER_DESCRIPTOR Descriptor = { 2, sizeof(KSPIN_DESCRIPTOR_EX), Pins };
    static BDA_FILTER_TEMPLATE Template = { &Descriptor };
    KSFILTER Filter = { &Descriptor };
    ULONG PinId = 0;
    NTSTATUS Status;

    Instance.FilterTemplate = &Template;
    Status = BdaCreatePin(&Filter, 1, &PinId);
    Check(Status == STATUS_SUCCESS && PinId == 7 && Created.Flags == 2 && Created.InstancesPossible == 4 &&
          Created.AutomationTable == &Merged, "the pin factory was not created from the template pin with the merged automation table");
    Check(Outstanding == 0, "the pin descriptor copy was kept after the filter copied it");

    CreateStatus = STATUS_INSUFFICIENT_RESOURCES;
    Status = BdaCreatePin(&Filter, 0, &PinId);
    Check(Status == STATUS_INSUFFICIENT_RESOURCES && Outstanding == 0, "the pin descriptor copy was kept when the pin factory could not be created");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?ms)^' + re.escape(name) + r'\([^;{]*?\)\n(?:/\*.*?\*/\n)?\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w ]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'drivers/multimedia/bdasup/bdasup.c').read_text(errors='replace').replace('\r\n', '\n')
code = PREFIX + function(source, 'BdaCreatePin') + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
