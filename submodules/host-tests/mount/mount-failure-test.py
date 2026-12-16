# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the remote database semaphore wait interval and status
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

#define IN
typedef int NTSTATUS;
typedef struct
{
    int RemoteDatabaseLock;
} DEVICE_EXTENSION, *PDEVICE_EXTENSION;
typedef struct
{
    long long QuadPart;
} LARGE_INTEGER;
enum
{
    STATUS_TIMEOUT = 258,
    STATUS_IO_TIMEOUT = -1,
    Executive,
    KernelMode
};
static long long interval;
static int result;
static NTSTATUS KeWaitForSingleObject(int *lock, int reason, int mode, int alert,
                                      LARGE_INTEGER *timeout)
{
    interval = timeout->QuadPart;
    return result;
}
""",
            region(
                "drivers/storage/mountmgr/database.c",
                "NTSTATUS\nWaitForRemoteDatabaseSemaphore(",
                "/*\n * @implemented\n */\nVOID\nReleaseRemoteDatabaseSemaphore",
            ),
            r"""
int main(void)
{
    DEVICE_EXTENSION device = {0};
    int replies[] = {0, STATUS_TIMEOUT, -2};
    int expected[] = {0, STATUS_IO_TIMEOUT, -2};
    int errors = 0;
    for (int i = 0; i < 3; i++)
    {
        interval = 0;
        result = replies[i];
        int status = WaitForRemoteDatabaseSemaphore(&device);
        printf("wait=%d status=%d interval=%lld\n", result, status, interval);
        errors += interval != -4200000000LL || status != expected[i];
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
