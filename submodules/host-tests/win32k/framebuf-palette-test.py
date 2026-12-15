# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Set the palette of the framebuffer display driver, also without memory
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

HEADER = r'''
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define APIENTRY
#define TRUE 1
#define FALSE 0
typedef int32_t BOOL;
typedef uint32_t ULONG, FLONG, *PULONG;
typedef uint8_t UCHAR;
typedef void *DHPDEV, *HANDLE;
typedef struct { UCHAR peRed, peGreen, peBlue, peFlags; } PALETTEENTRY, *PPALETTEENTRY;
typedef struct { UCHAR Red, Green, Blue, Unused; } VIDEO_CLUTDATA;
typedef struct { uint16_t NumEntries, FirstEntry; union { VIDEO_CLUTDATA RgbArray; ULONG RgbLong; } LookupTable[1]; } VIDEO_CLUT, *PVIDEO_CLUT;
typedef struct { HANDLE hDriver; ULONG PaletteShift; } PDEV, *PPDEV;
typedef struct { int Unused; } PALOBJ;
enum { ALLOC_TAG = 1, IOCTL_VIDEO_SET_COLOR_REGISTERS = 1 };
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static void Fault(int s) { Fail("uses memory that it did not get"); }
static int Live, Requests, RefuseAt, Sent, DeviceFails, Colors;
static VIDEO_CLUT *Seen;
static void *EngAllocMem(int f, size_t n, int t) { void *p; if (++Requests == RefuseAt) return NULL; p = malloc(n); memset(p, 0xA5, n); Live++; return p; }
static void EngFreeMem(void *p) { Live--; free(p); }
static ULONG EngDeviceIoControl(HANDLE h, int Code, void *In, ULONG n, void *Out, ULONG m, PULONG Back) { Sent++; Seen = malloc(n); memcpy(Seen, In, n); return DeviceFails; }
static ULONG PALOBJ_cGetColors(PALOBJ *p, ULONG Start, ULONG n, PULONG Out) { ULONG i; for (i = 0; i < n; i++) Out[i] = 0xFF804020 + i; return Colors ? Colors : n; }
'''

MAIN = r'''
static PDEV Dev;
static PALOBJ Palette;
static void Set(int First, int Count)
{
    int i;
    if (!DrvSetPalette(&Dev, &Palette, 0, First, Count) || Sent != 1) Fail("does not set the palette");
    if (Seen->FirstEntry != First || Seen->NumEntries != Count) Fail("sets other entries");
    for (i = 0; i < Count; i++)
    {
        VIDEO_CLUTDATA c = Seen->LookupTable[i].RgbArray;
        if (c.Red != (UCHAR)(0x20 + i) >> Dev.PaletteShift || c.Green != 0x40 >> Dev.PaletteShift || c.Blue != 0x80 >> Dev.PaletteShift || c.Unused) Fail("sets other colors");
    }
    if (Live) Fail("loses memory");
}
static void Whole(void) { Set(0, 200); }
static void Part(void) { Set(10, 5); }
static void Shifted(void) { Dev.PaletteShift = 2; Set(0, 16); }
static void Refused(void) { if (DrvSetPalette(&Dev, &Palette, 0, 0, 16)) Fail("reports success"); if (Live) Fail("loses memory"); }
static void NoColors(void) { if (DrvSetPalette(&Dev, &Palette, 0, 0, 0) || Requests) Fail("sets an empty palette"); }
static void Missing(void) { Colors = 3; Refused(); }
static void Device(void) { DeviceFails = 1; Refused(); }
static void NoEntries(void) { RefuseAt = 1; Refused(); }
static void NoTable(void) { RefuseAt = 2; Refused(); if (Sent) Fail("sends a palette that it does not have"); }
static void NoDirect(void) { PALETTEENTRY e[256] = {{0}}; RefuseAt = 1; if (IntSetPalette(&Dev, e, 0, 256) || Sent || Live) Fail("reports success"); }

static int Cases, Failures;
static void Case(const char *Name, void (*Test)(void))
{
    int Result = 0;
    pid_t Child, Ended = -1;
    fflush(stdout);
    Child = fork();
    if (!Child) { alarm(20); signal(SIGSEGV, Fault); signal(SIGBUS, Fault); Test(); _exit(0); }
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child) { printf("a case could not run\n"); exit(2); }
    Cases++; Failures += Result != 0;
    printf("%s %s\n", Result ? "FAIL" : "ok  ", Name);
}
int main(void)
{
    Case("set a palette", Whole);
    Case("set a part of the palette", Part);
    Case("set a palette with fewer bits for each color", Shifted);
    Case("no colors", NoColors);
    Case("fewer colors than asked for", Missing);
    Case("the device refuses the palette", Device);
    Case("no memory for the colors", NoEntries);
    Case("no memory for the table that is sent", NoTable);
    Case("no memory when the surface sets its palette", NoDirect);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
text = (options.root / 'subsystems/win/win32k/drivers/displays/framebuf/palette.c').read_text(errors='replace').replace('\r\n', '\n')
code = [HEADER] + [re.search(r'(?m)^BOOL APIENTRY\n' + n + r'\(.*?^\}\n', text, re.S).group(0) for n in ('IntSetPalette', 'DrvSetPalette')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
