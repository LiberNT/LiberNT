#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The Plasma system tray moves and fades its pages like the Plasma stack view
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cxx', required=True)
args = parser.parse_args()
explorer = pathlib.Path(args.root) / 'base/shell/explorer'
precomp = (explorer / 'precomp.h').read_text()
style = (explorer / 'plasmastyle.cpp').read_text()

pieces = [
    re.search(r'(?m)^#define SHELL_PLASMA_PAGE_MS .*\n', precomp),
    re.search(r'(?m)^#define SHELL_PLASMA_HEADING_MS .*\n', precomp),
    re.search(r'(?ms)^typedef struct _SHELL_PLASMA_PAGE_FRAME\n\{\n.*?^\} SHELL_PLASMA_PAGE_FRAME;\n', precomp),
    re.search(r'(?ms)^static LONG\nShellPlasmaRound\(double Value\)\n\{\n.*?^\}\n', style),
    re.search(r'(?ms)^VOID\nShellPlasmaPageFrame\(.*?\)\n\{\n.*?^\}\n', style),
]
if any(piece is None for piece in pieces):
    print('FAIL the page frame sources were found')
    print('plasma page frame: FAIL')
    sys.exit(1)

fixture = r'''
#include <stdio.h>
typedef void VOID;
typedef int BOOL;
typedef long LONG;
typedef unsigned char BYTE;
typedef unsigned long long ULONGLONG;
#define TRUE 1
#define FALSE 0
''' + ''.join(piece.group(0) for piece in pieces) + r'''
static int Failures;

static void Check(const char *What, ULONGLONG Elapsed, BOOL bPush, LONG HeadingFrom, LONG HeadingTo,
                  LONG OldX, int OldAlpha, LONG NewX, int NewAlpha, LONG Heading)
{
    SHELL_PLASMA_PAGE_FRAME Frame;

    ShellPlasmaPageFrame(Elapsed, bPush, 432, HeadingFrom, HeadingTo, &Frame);
    if (Frame.OldX != OldX || Frame.OldAlpha != OldAlpha || Frame.NewX != NewX || Frame.NewAlpha != NewAlpha ||
        Frame.Heading != Heading)
    {
        printf("FAIL %s at %llu ms: old %ld/%d new %ld/%d heading %ld, expected old %ld/%d new %ld/%d heading %ld\n",
               What, Elapsed, Frame.OldX, Frame.OldAlpha, Frame.NewX, Frame.NewAlpha, Frame.Heading, OldX, OldAlpha,
               NewX, NewAlpha, Heading);
        Failures++;
    }
}

int main(void)
{
    Check("push", 0, TRUE, 100, 130, 0, 255, -108, 0, 100);
    Check("push", 10, TRUE, 100, 130, 1, 254, -97, 25, 102);
    Check("push", 25, TRUE, 100, 130, 5, 251, -83, 60, 115);
    Check("push", 40, TRUE, 100, 130, 13, 245, -69, 92, 128);
    Check("push", 100, TRUE, 100, 130, 81, 191, -27, 191, 130);
    Check("push", 200, TRUE, 100, 130, 324, 0, 0, 255, 130);
    Check("push", 400, TRUE, 100, 130, 324, 0, 0, 255, 130);
    Check("pop", 0, FALSE, 100, 130, 0, 255, 324, 0, 100);
    Check("pop", 25, FALSE, 100, 130, -2, 251, 248, 60, 115);
    Check("pop", 100, FALSE, 100, 130, -27, 191, 81, 191, 130);
    Check("pop", 200, FALSE, 100, 130, -108, 0, 0, 255, 130);
    Check("shorter heading", 40, TRUE, 130, 100, 13, 245, -69, 92, 102);
    Check("same heading", 25, TRUE, 120, 120, 5, 251, -83, 60, 120);
    printf("plasma page frame: %s\n", Failures ? "FAIL" : "PASS");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    source = pathlib.Path(tmp) / 'pageframe.cpp'
    binary = pathlib.Path(tmp) / 'pageframe'
    source.write_text(fixture)
    build = subprocess.run([args.cxx, '-std=c++11', '-Wall', '-Werror', '-o', str(binary), str(source)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('plasma page frame: FAIL')
        sys.exit(1)
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    print(run.stdout, end='')
    sys.exit(run.returncode)
