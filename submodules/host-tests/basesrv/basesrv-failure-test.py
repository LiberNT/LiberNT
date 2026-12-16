# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check descriptor setup after restricted ACL allocation failure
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

static int allocation, freed, used;
#define RtlFreeHeap(h, f, p) (freed += ((p) == &allocation))
#define RtlAllocateHeap(h, f, n) NULL
#define STATUS_NO_MEMORY -1
#define NT_SUCCESS(s) ((s) >= 0)
#define ASSERT(s) ((void)0)
#define RtlCreateAcl(...) 0
#define RtlSetDaclSecurityDescriptor(sd, p, dacl, f) (++used)
static int CreateBaseAcls(void **Dacl, void **RestrictedDacl)
{
    int Status = 0;
    *Dacl = &allocation;
""",
            region(
                "subsystems/win/basesrv/init.c",
                "    *RestrictedDacl = RtlAllocateHeap",
                "    /* Setup access for restricted sid",
            ),
            r"""
FreeAndReturn:
    return Status;
}
static int initialize(void)
{
    void *BnoSd = NULL;
    int Status;
    void *BnoDacl = NULL, *BnoRestrictedDacl = NULL;
""",
            region(
                "subsystems/win/basesrv/init.c",
                "    Status = CreateBaseAcls(",
                "\n    {",
            ),
            r"""
    return Status;
}
int main(void)
{
    int status = initialize();
    printf("released=%d descriptor_calls=%d\n", freed, used);
    return used || freed != 1 || status != STATUS_NO_MEMORY;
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
