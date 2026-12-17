# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check PCI power-state transition delay selection
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import re
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()

    source = (args.root / "drivers/bus/pcix/power.c").read_text()
    table_start = source.index("ULONG PciPowerDelayTable")
    table = source[table_start : source.index("};", table_start) + 2]
    match = re.search(
        r"^\s*TimeoutEntry\s*=\s*PciPowerDelayTable\[.*?\];",
        source,
        re.MULTILINE | re.DOTALL,
    )
    if not match:
        raise SystemExit("power delay table lookup not found")
    lookup = match.group(0).strip()

    code = r'''
#include <stdint.h>
#include <stdio.h>
typedef uint32_t ULONG;
typedef enum { PowerDeviceUnspecified = 0, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;
''' + table + r'''
typedef struct { struct { DEVICE_POWER_STATE CurrentDeviceState; } PowerState; } PCI_PDO_EXTENSION, *PPCI_PDO_EXTENSION;
static ULONG timeout_for(DEVICE_POWER_STATE PowerState, PPCI_PDO_EXTENSION PdoExtension)
{
    ULONG TimeoutEntry;
    ''' + lookup + r'''
    return TimeoutEntry;
}
int main(void)
{
    static const ULONG expected[4][4] = {
        {0, 0, 200, 10000},
        {0, 0, 200, 10000},
        {200, 200, 0, 10000},
        {10000, 10000, 10000, 0},
    };
    int errors = 0;
    for (int target = PowerDeviceD0; target <= PowerDeviceD3; target++)
    {
        for (int current = PowerDeviceD0; current <= PowerDeviceD3; current++)
        {
            PCI_PDO_EXTENSION extension = {0};
            ULONG actual;
            extension.PowerState.CurrentDeviceState = current;
            actual = timeout_for(target, &extension);
            printf("target=%d current=%d actual=%u expected=%u\n", target, current, actual, expected[target-1][current-1]);
            errors += actual != expected[target-1][current-1];
        }
    }
    return errors;
}
'''

    with tempfile.TemporaryDirectory() as directory:
        binary = Path(directory) / "test.exe"
        sanitizer = []
        probe = subprocess.run(
            [args.cc, "-x", "c", "-fsanitize=bounds", "-o", Path(directory) / "probe.exe", "-"],
            input="int main(void) { return 0; }\n",
            text=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        if probe.returncode == 0:
            sanitizer = ["-fsanitize=bounds"]
        subprocess.run(
            [args.cc, "-x", "c", "-std=c11", "-Wall", "-Werror", *sanitizer, "-o", binary, "-"],
            input=code,
            text=True,
            check=True,
        )
        raise SystemExit(subprocess.run([binary], check=False).returncode)


if __name__ == "__main__":
    main()
