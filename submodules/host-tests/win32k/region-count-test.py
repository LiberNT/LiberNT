# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that region rect counts too large for a 32-bit size are refused
# COPYRIGHT:   Copyright 2026 LiberNT
#
# The region code is built with a 32-bit size_t, as on i386, by giving sizeof a 32-bit unsigned type: there a
# rect count times sizeof(RECT) wraps at 4 GB.
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define FASTCALL
#define APIENTRY
#define OPTIONAL
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define MAXULONG 0xffffffffU
#define RDH_RECTANGLES 1
#define SIMPLEREGION 2
#define PagedPool 1
#define TAG_REGION 0
#define GDIObjType_RGN_TYPE 4
#define BASEFLAG_LOOKASIDE 0x80
#define GDI_OBJ_HMGR_POWNED 0
#define EXCEPTION_EXECUTE_HANDLER 1
#define ERROR_NOT_ENOUGH_MEMORY 8
#define _SEH2_TRY if (1) {
#define _SEH2_EXCEPT(x) } else {
#define _SEH2_END }
#define _SEH2_GetExceptionCode() 0
typedef int INT, BOOL, NTSTATUS, LONG;
typedef unsigned int UINT, ULONG, DWORD;
typedef void *PVOID, *HRGN, *HANDLE;
typedef struct { LONG left, top, right, bottom; } RECT, RECTL, *PRECTL;
typedef struct { DWORD dwSize, iType, nCount, nRgnSize; RECTL rcBound; } RGNDATAHEADER;
typedef struct { RGNDATAHEADER rdh; char Buffer[1]; } RGNDATA, *LPRGNDATA;
typedef struct { ULONG AttrFlags, iComplexity; RECTL Rect; } RGN_ATTR;
typedef struct { struct { HANDLE hHmgr; } BaseObject; RGNDATAHEADER rdh; PRECTL Buffer; RGN_ATTR *prgnattr; RGN_ATTR rgnattr; } REGION, *PREGION;
typedef struct { int Unused; } MATRIX, XFORMOBJ, XFORM, *LPXFORM;

static size_t Requested;
static int Allocations, Allocated;
static INT AllocatedFor;
static PVOID GDIOBJ_AllocateObject(int Type, size_t Size, int Flags) { return calloc(1, Size); }
static PVOID ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag) { Allocations++; Requested = Size; return calloc(1, Size ? Size : 1); }
static void GDIOBJ_vDeleteObject(PVOID Object) { }
static void GDIOBJ_vFreeObject(PVOID Object) { }
static BOOL GDIOBJ_hInsertObject(PVOID Object, int Owner) { return 1; }
static void ProbeForRead(PVOID p, size_t n, ULONG a) { }
static void SetLastNtError(NTSTATUS s) { }
static void EngSetLastError(DWORD e) { }
static PREGION REGION_AllocUserRgnWithHandle(INT nRgn) { Allocated++; AllocatedFor = nRgn; return NULL; }
'''

SIZEOF = '#define sizeof(x) ((unsigned int)__extension__ sizeof(x))\n'

MAIN = r'''
static int Checks, Failures;
static void Check(int Ok, const char *What)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s\n", What);
    }
}

int main(void)
{
    struct { RGNDATAHEADER rdh; RECT Rects[1]; } Data = { { sizeof(RGNDATAHEADER), RDH_RECTANGLES, 0x10000000 } };
    PREGION Region;

    Region = REGION_AllocRgnWithHandle(3);
    Check(Region && Region->rdh.nCount == 3 && Requested == 3 * 16, "a region of three rects did not get room for them");

    Requested = 0;
    Region = REGION_AllocRgnWithHandle(0x10000001);
    Check(!Region || (unsigned long long)Requested >= 0x10000001ULL * 16,
          "a region was created with a rect buffer smaller than its rect count");

    Allocated = 0;
    ExtCreateRegionSlice(NULL, sizeof(Data), (LPRGNDATA)&Data);
    Check(Allocated == 0, "a region header with more rects than its byte count holds was accepted");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?ms)^' + re.escape(name) + r'\([^;{]*?\)\n(?:/\*.*?\*/\n)?\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w ]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


def create_slice(source):
    text = function(source, 'NtGdiExtCreateRegion')
    text = text.replace('HRGN\nAPIENTRY\nNtGdiExtCreateRegion(', 'static HRGN\nExtCreateRegionSlice(', 1)
    end = text.index('    Region = REGION_AllocUserRgnWithHandle(nCount);\n')
    end = text.index('\n', end) + 1
    return text[:end] + '    return (HRGN)Region;\n}\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'subsystems/win/win32k/gdi/ntgdi/region.c').read_text(errors='replace').replace('\r\n', '\n')
empty = re.search(r'(?ms)^#define EMPTY_REGION\(pReg\) \{.*?\}\n', source).group(0)
code = PREFIX + empty + SIZEOF + function(source, 'REGION_AllocRgnWithHandle') + create_slice(source) + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
