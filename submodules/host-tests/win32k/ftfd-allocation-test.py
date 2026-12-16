#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the bitmap font driver refuses a font file it has no memory to copy
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'subsystems/win/win32k/drivers/font/ftfd/font.c').read_text()

PREFIX = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define APIENTRY
#define HFF_INVALID ((ULONG_PTR)0)
#define FT_Message(...) ((void)0)
#define FT_ENCODING_UNICODE 0
typedef void *PVOID;
typedef char CHAR;
typedef unsigned int ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef int FT_Error;
typedef struct { int Unused; } DESIGNVECTOR;
typedef struct { long num_faces; } FT_FaceRec, *FT_Face;
typedef struct { ULONG_PTR iFile; PVOID pvView; ULONG cjView; ULONG cNumFaces; FT_Face aftface[1]; } FTFD_FILE, *PFTFD_FILE;

static int Allocations, FailAt, NoFace, Unmapped, Freed, Done;
static unsigned char File[64] = "font";
static FT_FaceRec Face = { 1 };
static PVOID gftlibrary;
static PVOID EngAllocMem(ULONG Flags, ULONG Size, ULONG Tag)
{
    if (++Allocations == FailAt)
        return NULL;
    return calloc(1, Size);
}
static int EngMapFontFileFD(ULONG_PTR File_, PULONG *View, ULONG *Size) { *View = (PULONG)File; *Size = sizeof(File); return 1; }
static void EngUnmapFontFileFD(ULONG_PTR File_) { Unmapped++; }
static void EngFreeMem(PVOID Memory) { Freed++; free(Memory); }
static FT_Error FT_New_Memory_Face(PVOID Library, PVOID Data, ULONG Size, long Index, FT_Face *Out) { if (NoFace) return 1; *Out = &Face; return 0; }
static void FT_Done_Face(FT_Face Face_) { Done++; }
static void FT_Select_Charmap(FT_Face Face_, int Encoding) { }
'''

MAIN = r'''
int main(int argc, char **argv)
{
    ULONG_PTR File_ = 1, Result;
    int Checks = 0, Failures = 0;

    FailAt = atoi(argv[1]);
    NoFace = FailAt == 3;
    if (NoFace)
        FailAt = 0;
    Result = FtfdLoadFontFile(1, &File_, NULL, NULL, NULL, 0, 0);
#define CHECK(c, what) do { Checks++; if (!(c)) { Failures++; printf("FAIL %s\n", what); } } while (0)
    if (FailAt || NoFace)
    {
        CHECK(Result == HFF_INVALID, "the font file is refused");
        CHECK(Unmapped == 1, "a refused font file is unmapped");
        CHECK(Freed == Allocations - (FailAt != 0), "what was allocated for a refused font file is freed");
        CHECK(Done == (FailAt == 2), "a face made for a refused font file is done");
    }
    else
    {
        CHECK(Result != HFF_INVALID, "a font file with memory to spare is loaded");
        CHECK(Unmapped == 0, "a loaded font file stays mapped");
    }
    printf("%d %d\n", Checks, Failures);
    return 0;
}
'''


def function(name):
    match = re.search(r'^\w+\s*\n(?:\w+\s*\n)?' + name + r'\(.*?^\}\n', source, re.S | re.M)
    if not match:
        raise SystemExit('FAIL %s not found' % name)
    return match.group(0)


program = PREFIX + function('HackFixup') + function('FtfdLoadFontFile') + MAIN
with tempfile.TemporaryDirectory() as folder:
    c = pathlib.Path(folder) / 'test.c'
    exe = pathlib.Path(folder) / 'test'
    c.write_text(program)
    build = subprocess.run([args.cc, '-std=gnu11', '-g', '-fsanitize=address', '-fno-omit-frame-pointer',
                            '-Wno-incompatible-pointer-types', str(c), '-o', str(exe)], capture_output=True, text=True)
    if build.returncode:
        print(build.stderr[:4000])
        raise SystemExit('FAIL the test does not compile')
    checks = failures = 0
    for case, title in ((0, 'enough memory'), (1, 'no memory for the copy'), (2, 'no memory for the file record'),
                        (3, 'no face in the file')):
        run = subprocess.run([str(exe), str(case)], capture_output=True, text=True,
                             env={'ASAN_OPTIONS': 'detect_leaks=0:halt_on_error=1'})
        for line in run.stdout.splitlines():
            if line.startswith('FAIL'):
                print('%s: %s' % (title, line))
        if run.returncode == 0:
            last = run.stdout.split()[-2:]
            checks += int(last[0])
            failures += int(last[1])
        else:
            checks += 1
            failures += 1
            print('%s: FAIL the load stops at an access through a NULL pointer' % title)
    print('%d checks, %d failures' % (checks, failures))
    raise SystemExit(failures != 0)
