# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check storage underrun classification and command preservation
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

    def region(path, start, end, after=""):
        source = (args.root / path).read_text()
        begin = source.index(start, source.index(after))
        return source[begin : source.index(end, begin)] + "\n"

    code = "".join(
        [
            r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define TRUE 1
#define FALSE 0

typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef struct
{
    uint8_t Byte0, Byte1;
} *PTWO_BYTE;
typedef struct
{
    uint8_t Byte0, Byte1, Byte2, Byte3;
} *PFOUR_BYTE;
typedef struct
{
    struct
    {
        uint8_t AllocationLength;
    } MODE_SENSE, CDB6INQUIRY;
    struct
    {
        uint8_t AllocationLength[2];
    } MODE_SENSE10;
    struct
    {
        uint8_t AllocationLength[4];
    } RECEIVE_TOKEN_INFORMATION;
} Command;
enum
{
    SCSIOP_MODE_SENSE,
    SCSIOP_INQUIRY,
    SCSIOP_MODE_SENSE10,
    Token,
    SRB_STATUS_DATA_OVERRUN
};
enum
{
    STATUS_SUCCESS,
    STATUS_DATA_OVERRUN
};
#define ClasspIsReceiveTokenInformation(cmd) (cdbOpcode == Token)
#define SrbGetDataTransferLength(srb) (bytes)
""",
            region(
                "sdk/include/ddk/scsi.h",
                "#define REVERSE_BYTES(Destination, Source)",
                "#define REVERSE_SHORT(Short)",
            ),
            r"""
static int check(int cdbOpcode, ULONG bytes, ULONG length)
{
    Command original = {0};
    for (int i = 0; i < 4; i++)
        original.RECEIVE_TOKEN_INFORMATION.AllocationLength[3 - i] = (uint8_t)(length >> (8 * i));
    original.MODE_SENSE10.AllocationLength[0] = (uint8_t)(length >> 8);
    original.MODE_SENSE10.AllocationLength[1] = (uint8_t)length;
    Command copy = original, *cdb = &copy;
    int status = -1, *Status = &status, retry = TRUE, logError = TRUE, logErrorInternal = TRUE;
    switch (SRB_STATUS_DATA_OVERRUN)
    {
""",
            region(
                "drivers/storage/class/classpnp/class.c",
                "case SRB_STATUS_DATA_OVERRUN: {",
                "case SRB_STATUS_PHASE_SEQUENCE_FAILURE:",
            ),
            r"""
    }
    int changed = memcmp(&original, &copy, sizeof(copy)) != 0;
    int over = bytes > length;
    printf("command=%d length=%u bytes=%u status=%d changed=%d\n", cdbOpcode, length, bytes, status,
           changed);
    return changed || retry || logError != over || logErrorInternal != over ||
           status != (over ? STATUS_DATA_OVERRUN : STATUS_SUCCESS);
}
int main(void)
{
    int errors = 0;
    for (int cmd = SCSIOP_MODE_SENSE10; cmd <= Token; cmd++)
    {
        ULONG length = cmd == Token ? 0x10203 : 0x102;
        errors += check(cmd, 0, 0);
        errors += check(cmd, length - 1, length);
        errors += check(cmd, length, length);
        errors += check(cmd, length + 1, length);
    }
    return errors;
}
""",
        ]
    )
    with tempfile.TemporaryDirectory() as directory:
        binary = Path(directory) / "test.exe"
        subprocess.run(
            [args.cc, "-x", "c", "-std=c11", "-Werror", "-o", binary, "-"],
            input=code,
            text=True,
            check=True,
        )
        raise SystemExit(subprocess.run([binary], check=False).returncode)


if __name__ == "__main__":
    main()
