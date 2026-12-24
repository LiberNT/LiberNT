#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A smaller desktop fills the monitor and keeps its proportions
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
header = (pathlib.Path(args.root).resolve() / 'base/system/dwm/gpustretch.h')

source = r'''
#include <stdio.h>
typedef int LONG;
typedef long long LONGLONG;
typedef struct { LONG left, top, right, bottom; } RECT;
#define __inline inline
#include "HEADER"
static int Failures;
static void Check(LONG ow, LONG oh, LONG w, LONG h, LONG l, LONG t, LONG r, LONG b)
{
    RECT Got = DwmGpuStretchRect(ow, oh, w, h);
    if (Got.left != l || Got.top != t || Got.right != r || Got.bottom != b)
    {
        printf("FAIL %dx%d on %dx%d: %d,%d,%d,%d\n", w, h, ow, oh, Got.left, Got.top, Got.right, Got.bottom);
        Failures++;
    }
}
int main(void)
{
    Check(2560, 1440, 1280, 720, 0, 0, 2560, 1440);
    Check(2560, 1440, 800, 600, 320, 0, 2240, 1440);
    Check(2560, 1440, 640, 480, 320, 0, 2240, 1440);
    Check(1920, 1200, 1280, 720, 0, 60, 1920, 1140);
    Check(1440, 2560, 800, 600, 0, 740, 1440, 1820);
    Check(2560, 1440, 2560, 1440, 0, 0, 2560, 1440);
    Check(2560, 1440, 1366, 768, 0, 0, 2560, 1439);
    Check(65535, 65535, 65535, 1, 0, 32767, 65535, 32768);
    Check(2560, 1440, 0, 0, 0, 0, 2560, 1440);
    for (LONG w = 320; w <= 2560; w += 37)
        for (LONG h = 200; h <= 1440; h += 23)
        {
            RECT R = DwmGpuStretchRect(2560, 1440, w, h);
            if (R.left < 0 || R.top < 0 || R.right > 2560 || R.bottom > 1440 || R.left >= R.right || R.top >= R.bottom ||
                (R.right - R.left != 2560 && R.bottom - R.top != 1440))
            {
                printf("FAIL %dx%d does not fit\n", w, h);
                Failures++;
            }
        }
    if (Failures)
        return 1;
    puts("dwm stretch: PASS");
    return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src, exe = pathlib.Path(tmp) / 'stretch.c', pathlib.Path(tmp) / 'stretch'
    src.write_text(source.replace('HEADER', str(header)))
    subprocess.run([args.cc, '-std=gnu99', '-Wall', '-Werror', '-fsanitize=address,undefined', '-o', str(exe), str(src)], check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
