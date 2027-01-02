# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Check battery rate conversion at the overflow boundary
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()

    source = (args.root / "drivers/acpi/cmbatt/cmbatt.c").read_text()
    start = source.index("        if (PresentRate != CM_UNKNOWN_VALUE)")
    end = source.index("    }\n    else\n    {\n        /* We have no rate", start)
    region = source[start:end]
    if "Make sure the rate" not in region or "Compute the rate" not in region:
        raise SystemExit("battery rate conversion region not found")

    code = r'''
#include <stdint.h>
#include <stdio.h>
typedef uint32_t ULONG;
#define CM_UNKNOWN_VALUE 0xFFFFFFFFU
#define BATTERY_UNKNOWN_RATE 0x80000000U
#define CMBATT_ACPI_WARNING 1U
#define DbgPrint(...) do { } while (0)
static unsigned CmBattDebug;
typedef struct { ULONG Rate; } DEVICE_EXTENSION;
static ULONG convert_rate(ULONG PresentRate, ULONG DesignVoltage)
{
    DEVICE_EXTENSION Storage = {0};
    DEVICE_EXTENSION *DeviceExtension = &Storage;
''' + region + r'''
    return Storage.Rate;
}
static ULONG expected_rate(ULONG rate, ULONG voltage)
{
    ULONG threshold = (0xFFFFFFFFU - 499U) / voltage;
    if (rate > threshold)
        return BATTERY_UNKNOWN_RATE;
    return (rate * voltage + 500U) / 1000U;
}
int main(void)
{
    static const ULONG voltages[] = {1000, 10000, 11000};
    int errors = 0;
    for (unsigned vi = 0; vi < sizeof(voltages) / sizeof(voltages[0]); vi++)
    {
        ULONG voltage = voltages[vi];
        ULONG threshold = (0xFFFFFFFFU - 499U) / voltage;
        const ULONG rates[] = {threshold - 1, threshold, threshold + 1, 0xFFFFFFFEU};
        for (unsigned ri = 0; ri < sizeof(rates) / sizeof(rates[0]); ri++)
        {
            ULONG actual = convert_rate(rates[ri], voltage);
            ULONG expected = expected_rate(rates[ri], voltage);
            printf("voltage=%u rate=%u actual=%u expected=%u\n", voltage, rates[ri], actual, expected);
            errors += actual != expected;
        }
    }
    return errors;
}
'''

    with tempfile.TemporaryDirectory() as directory:
        binary = Path(directory) / "test.exe"
        subprocess.run(
            [args.cc, "-x", "c", "-std=c11", "-Wall", "-Werror", "-o", binary, "-"],
            input=code,
            text=True,
            check=True,
        )
        raise SystemExit(subprocess.run([binary], check=False).returncode)


if __name__ == "__main__":
    main()
