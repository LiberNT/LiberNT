#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the interval and the error count of periodic xHCI endpoints
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
driver = pathlib.Path(args.root) / 'drivers/usb/usbxhci'
source = (driver / 'usbxhci.c').read_text()
header = (driver / 'hardware.h').read_text()
defines = ''.join(re.findall(r'(?m)^#define XHCI_(?:ENDPOINT_|EPCTX_|ISOCH_|FRAME_)\w*[ \t].*\n', header + source))


def function(text, name):
    return re.search(r'(?ms)^' + name + r'\([^;{]*?\)\n\{.*?^\}\n', text)[0]


fixture = r'''
#include <stdint.h>
#include <stdio.h>
#define _In_
#define _Inout_
#define min(a, b) ((a) < (b) ? (a) : (b))
typedef unsigned int ULONG;
typedef uint64_t ULONGLONG;
typedef enum { UsbLowSpeed, UsbFullSpeed, UsbHighSpeed, UsbSuperSpeed } SPEED;
typedef struct { SPEED DeviceSpeed; ULONG Period, Reserved4; } USBPORT_ENDPOINT_PROPERTIES, *PUSBPORT_ENDPOINT_PROPERTIES;
typedef struct { ULONG EpInfo, EpInfo2; ULONGLONG TrDequeuePointer; ULONG TxInfo; } XHCI_ENDPOINT_CONTEXT;
''' + defines

harness = r'''
int main(void)
{
    static const struct { SPEED Speed; ULONG Type, bInterval, Interval, Errors; } Cases[] = {
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_ISOCH_OUT, 1, 3, 0 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_ISOCH_IN, 2, 4, 0 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_ISOCH_OUT, 4, 6, 0 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_ISOCH_IN, 16, 18, 0 },
        { UsbHighSpeed, XHCI_ENDPOINT_TYPE_ISOCH_OUT, 4, 3, 0 },
        { UsbSuperSpeed, XHCI_ENDPOINT_TYPE_ISOCH_IN, 1, 0, 0 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 1, 3, 3 },
        { UsbFullSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 8, 6, 3 },
        { UsbLowSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_IN, 32, 8, 3 },
        { UsbHighSpeed, XHCI_ENDPOINT_TYPE_INTERRUPT_OUT, 7, 6, 3 },
    };
    int Failures = 0;
    ULONG Index;

    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        USBPORT_ENDPOINT_PROPERTIES Properties = { Cases[Index].Speed, 1, Cases[Index].bInterval };
        XHCI_ENDPOINT_CONTEXT Context = { 0 };
        ULONG Interval = XHCI_CalculateEndpointInterval(&Properties, Cases[Index].Type);
        ULONG Errors;

        XhciEndpointContextInit(&Context, Cases[Index].Type, 192, 0, Interval, 0, 192, 192, 0x1000);
        Errors = (Context.EpInfo2 >> XHCI_EPCTX_ERROR_COUNT_SHIFT) & 3;
        if (((Context.EpInfo >> XHCI_EPCTX_INTERVAL_SHIFT) & 0xFF) != Cases[Index].Interval || Errors != Cases[Index].Errors)
        {
            printf("FAIL speed %d type %u bInterval %u: interval %u, error count %u\n", Cases[Index].Speed, Cases[Index].Type,
                   Cases[Index].bInterval, Interval, Errors);
            Failures++;
        }
    }
    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

code = (fixture + '\nstatic ULONG\n' + function(source, 'XHCI_CalculateEndpointInterval') + '\nstatic void\n' +
        function(header, 'XhciEndpointContextInit') + harness)
with tempfile.TemporaryDirectory() as work:
    unit = pathlib.Path(work) / 'isoch-endpoint.c'
    program = pathlib.Path(work) / 'isoch-endpoint'
    unit.write_text(code)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    str(unit), '-o', str(program)], check=True)
    raise SystemExit(subprocess.run([str(program)]).returncode)
