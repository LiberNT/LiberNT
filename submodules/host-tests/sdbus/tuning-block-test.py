# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     eMMC tuning blocks are read out of an SDHCI buffer, so the host can send the next one
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', default='cc')
args = parser.parse_args()
source = (args.root / 'drivers/bus/sd/enum.c').read_text().replace('\r\n', '\n')
header = (args.root / 'sdk/include/libernt/drivers/sd/sdhci.h').read_text().replace('\r\n', '\n')
match = re.search(r'\nstatic NTSTATUS\nSdBusSendTuningBlock\(.*?\n\}\n', source, re.S)
if not match:
    raise SystemExit('FAIL: there is no tuning block helper; tuning goes through the data read helper')
defines = '\n'.join(re.findall(r'^#define SDHCI_(?:INT_|PS_|PRESENT|BLOCK|ARGUMENT|TRANSFER|TRNS|CMD_|MAKE_CMD|BUFFER|RESET)(?:[^\n]*\\\n)*[^\n]*', header, re.M))
fixture = r'''
#include <stdio.h>
#include <stdint.h>
typedef unsigned char UCHAR; typedef unsigned short USHORT; typedef uint32_t ULONG; typedef int32_t NTSTATUS, LONG;
#define _In_
#define STATUS_SUCCESS 0
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185)
#define SD_CMD_TIMEOUT_MS 50
''' + defines + r'''
typedef struct { volatile LONG CommandInterruptStatus; int CommandEvent; } FDO_EXTENSION, *PFDO_EXTENSION;
static ULONG Status, Inhibit, Left, Read, Commands;
/* The controller: a command puts a block of the set size into the buffer, which keeps Data Inhibit set until read out */
static ULONG SdBusReadReg32(PFDO_EXTENSION f, ULONG r)
{
    (void)f;
    if (r == SDHCI_PRESENT_STATE) return Inhibit;
    if (r == SDHCI_INT_STATUS) return Status;
    if (r == SDHCI_BUFFER_DATA_PORT && Left) { Left -= 4; Read += 4; if (!Left) Inhibit &= ~SDHCI_PS_DATA_INHIBIT; }
    return 0;
}
static ULONG BlockLength;
static void SdBusWriteReg32(PFDO_EXTENSION f, ULONG r, ULONG v)
{
    (void)f;
    if (r == SDHCI_INT_STATUS) Status &= ~v;
    if (r == SDHCI_BLOCK_SIZE) BlockLength = v & 0xFFF;
    if (r == SDHCI_TRANSFER_MODE) { Commands++; Status |= SDHCI_INT_BUFFER_READ_READY; Inhibit |= SDHCI_PS_DATA_INHIBIT; Left = BlockLength; }
}
static void KeStallExecutionProcessor(ULONG us) { (void)us; }
static LONG InterlockedExchange(volatile LONG *t, LONG v) { LONG o = *t; *t = v; return o; }
static void KeClearEvent(int *e) { *e = 0; }
static NTSTATUS SdBusResetHost(PFDO_EXTENSION f, UCHAR m) { (void)f; (void)m; Inhibit = 0; Left = 0; return 0; }
'''
test = r'''
int main(void)
{
    FDO_EXTENSION fdo = { 0 };
    int i;
    for (i = 0; i < 40; i++)
    {
        NTSTATUS s = SdBusSendTuningBlock(&fdo, 21, 128);
        if (s) { printf("FAIL: block %d: 0x%08lx, %lu bytes read, inhibit %08lx\n", i + 1, (unsigned long)s, (unsigned long)Read, (unsigned long)Inhibit); return 1; }
    }
    if (Commands != 40 || Read != 40 * 128) { printf("FAIL: %lu commands, %lu bytes read\n", (unsigned long)Commands, (unsigned long)Read); return 1; }
    puts("sdhci tuning blocks: PASS");
    return 0;
}
'''
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'test.c').write_text(fixture + match.group(0) + test)
    built = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-variable', '-o', str(path / 'test'), str(path / 'test.c')],
                           capture_output=True, text=True)
    if built.returncode:
        print(built.stderr[-3000:])
        raise SystemExit('the fixture did not build')
    raise SystemExit(subprocess.run([str(path / 'test')]).returncode)
