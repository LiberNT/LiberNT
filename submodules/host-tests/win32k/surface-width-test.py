# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A surface has memory for each line of its bitmap, whatever its width
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

HEADER = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define _In_
#define _In_opt_
#define NTAPI
#define FASTCALL
#define NT_ASSERT(x) ((void)0)
#define DPRINT1(...) ((void)0)
#define NT_SUCCESS(s) ((s) >= 0)
#define MAXULONG 0xFFFFFFFFu
#define PAGE_SIZE 4096
#define RtlZeroMemory(p, n) ((void)0)
#define InterlockedIncrement(p) (++*(p))
typedef void VOID, *PVOID, *HANDLE, *HSURF;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef uint16_t USHORT;
typedef uint8_t UCHAR;
typedef char *PCHAR;
typedef struct { HANDLE hHmgr; } BASEOBJECT;
typedef struct { LONG cx, cy; } SIZEL;
typedef struct { HSURF hsurf; SIZEL sizlBitmap; ULONG cjBits; PVOID pvBits, pvScan0; LONG lDelta, iUniq; ULONG iBitmapFormat; USHORT iType, fjBitmap; } SURFOBJ;
typedef struct { BASEOBJECT BaseObject; SURFOBJ SurfObj; } SURFACE, *PSURFACE;
enum { BMF_1BPP = 1, BMF_4BPP, BMF_8BPP, BMF_16BPP, BMF_24BPP, BMF_32BPP, BMF_4RLE, BMF_8RLE, BMF_JPEG, BMF_PNG };
enum { STYPE_BITMAP = 0, STYPE_DEVICE = 1, STYPE_DEVBITMAP = 3, GDI_OBJECT_TYPE_BITMAP = 1, TAG_DIB = 1, FL_ZERO_MEMORY = 1, BMF_TOPDOWN = 1, BMF_NOZEROINIT = 2, BMF_USERMEM = 8, BMF_KMSECTION = 16 };
static LONG giUniqueSurface;
static PVOID appalSurfaceDefault[11];
#define SURFACE_vSetPalette(s, p) ((void)(p))
/* Only the sizes matter, so no memory is made for the bits */
static ULONG Got;
static SURFACE Object;
static PVOID GDIOBJ_AllocObjWithHandle(ULONG Type, ULONG Size) { Got = Size - sizeof(SURFACE); memset(&Object, 0, sizeof(Object)); return &Object; }
static void GDIOBJ_vDeleteObject(BASEOBJECT *o) { }
static PVOID EngAllocUserMem(ULONG Size, ULONG Tag) { Got = Size; return &Object; }
static PVOID EngAllocSectionMem(PVOID *Section, ULONG Flags, ULONG Size, ULONG Tag) { Got = Size; return &Object; }
#define EngFreeSectionMem(s, p) ((void)0)
'''

MAIN = r'''
static const ULONG Bpp[] = {0, 1, 4, 8, 16, 24, 32};
static char Buffer[64];
static int Cases, Failures;
/* A surface is refused, or each line has room for its pixels */
static const char *Check(ULONG Format, ULONG Width, ULONG Height, ULONG Flags, PVOID Bits, ULONG Size, int Fits)
{
    ULONGLONG Line = ((ULONGLONG)Width * Bpp[Format] + 31) / 32 * 4, Delta;
    PSURFACE s;
    Got = 0;
    s = SURFACE_AllocSurface(STYPE_BITMAP, Width, Height, Format, Flags, 0, Size, Bits);
    if (!s) return Fits ? "refuses a surface that fits" : NULL;
    if (!Fits) return "makes a surface that cannot fit";
    Delta = s->SurfObj.lDelta < 0 ? -(int64_t)s->SurfObj.lDelta : s->SurfObj.lDelta;
    if (Delta < Line) return "has lines that are too short";
    if ((Bits ? Size : Got) < Delta * Height) return "has too little memory";
    return NULL;
}
static void Case(const char *Name, const char *Why) { Cases++; if (Why) { Failures++; printf("FAIL %s: %s\n", Name, Why); } }
int main(void)
{
    static const char *const Names[] = {"", "1 bit", "4 bits", "8 bits", "16 bits", "24 bits", "32 bits"};
    char Name[80];
    ULONG f;
    for (f = BMF_1BPP; f <= BMF_32BPP; f++)
    {
        ULONG Most = (MAXULONG - 31) / Bpp[f];
        const char *Why = NULL;
        ULONG w;
        for (w = 1; w < 3000 && !Why; w++) Why = Check(f, w, 7, w & 1 ? BMF_TOPDOWN : 0, NULL, 0, 1);
        sprintf(Name, "%s for each pixel, small", Names[f]); Case(Name, Why);
        sprintf(Name, "%s for each pixel, the widest line", Names[f]); Case(Name, Check(f, Most, 1, 0, NULL, 0, 1));
        if (f == BMF_1BPP) continue;
        sprintf(Name, "%s for each pixel, one pixel more", Names[f]); Case(Name, Check(f, Most + 32, 1, 0, NULL, 0, 0));
        sprintf(Name, "%s for each pixel, twice as wide", Names[f]); Case(Name, Check(f, Most + Most / 2 + 1, 1, BMF_TOPDOWN, NULL, 0, 0));
        sprintf(Name, "%s for each pixel, a buffer of the caller", Names[f]); Case(Name, Check(f, (ULONG)(0x100000000ull / Bpp[f]) + 1, 1, 0, Buffer, sizeof(Buffer), 0));
    }
    Case("many lines", Check(BMF_32BPP, 0x10000, 0x10000, 0, NULL, 0, 0));
    Case("a buffer of the caller that is too small", Check(BMF_32BPP, 4, 5, 0, Buffer, sizeof(Buffer), 0));
    Case("a buffer of the caller that fits", Check(BMF_32BPP, 4, 4, 0, Buffer, sizeof(Buffer), 1));
    Case("a device surface", SURFACE_AllocSurface(STYPE_DEVICE, 1920, 1080, BMF_32BPP, 0, 0, 0, NULL) ? NULL : "is refused");
    Case("compressed bits", SURFACE_AllocSurface(STYPE_BITMAP, 100, 100, BMF_PNG, 0, 0, 500, NULL) && Got >= 500 ? NULL : "are refused");
    Case("an unknown format", SURFACE_AllocSurface(STYPE_BITMAP, 1, 1, 11, 0, 0, 0, NULL) ? "is accepted" : NULL);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'subsystems/win/win32k/gdi/eng'
surface, header = ((folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('surface.c', 'surface.h'))
intsafe = '''static int RtlULongMult(ULONG a, ULONG b, ULONG *r) { ULONGLONG n = (ULONGLONG)a * b; *r = n > MAXULONG ? MAXULONG : (ULONG)n; return n > MAXULONG ? -1 : 0; }\n'''
code = [HEADER, intsafe, re.search(r'(?m)^#define WIDTH_BYTES_ALIGN32.*$', header).group(0), re.search(r'(?ms)^UCHAR\ngajBitsPerFormat.*?^\};', surface).group(0),
        re.search(r'(?ms)^PSURFACE\nNTAPI\nSURFACE_AllocSurface\(.*?^\}\n', surface).group(0), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
