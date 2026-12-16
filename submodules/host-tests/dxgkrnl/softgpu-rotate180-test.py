#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A 180 degree path rotation maps every scanout rectangle and pixel to its point reflection
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'sdk/lib/drivers/softgpu/softgpu_2d_core.h').read_text()


def fail(what):
    print('FAIL ' + what)
    print('softgpu rotate180: FAIL')
    sys.exit(1)


def function(name):
    m = re.search(r'(?ms)^FORCEINLINE (?:NTSTATUS|BOOLEAN)\n' + name + r'\(.*?^\}\n', source)
    if m is None:
        fail(name + ' found')
    return m.group(0)


code = function('SoftGpu2dRectRange') + function('SoftGpu2dRotateRect180') + function('SoftGpu2dCopyRectRotate180')

fixture = r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef void VOID;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef int32_t LONG;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T, *PSIZE_T;
typedef int NTSTATUS;
typedef struct { LONG left, top, right, bottom; } RECT;
#define TRUE 1
#define FALSE 0
#define FORCEINLINE static inline
#define _In_
#define _Out_
#define _In_reads_bytes_(n)
#define _Out_writes_bytes_(n)
#define MAXLONG 0x7FFFFFFF
#define MAXULONG 0xFFFFFFFFu
#define MAXULONG_PTR UINTPTR_MAX
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095)
#define STATUS_INVALID_BUFFER_SIZE ((NTSTATUS)0xC0000206)
#define SOFTGPU_DISPLAY_BYTES_PER_PIXEL 4UL
'''

main = r'''
#define W 7
#define H 5
#define PITCH (W * 4 + 8)
static int Failures;
#define CHECK(e, ...) do { if (!(e)) { printf("FAIL " __VA_ARGS__); printf("\n"); Failures++; } } while (0)

static ULONG Pixel(const UCHAR *Surface, LONG X, LONG Y)
{
    ULONG Value;
    memcpy(&Value, Surface + (SIZE_T)Y * PITCH + (SIZE_T)X * 4, sizeof(Value));
    return Value;
}

int main(void)
{
    static UCHAR Source[PITCH * H], Scanout[PITCH * H];
    RECT Rect, Rotated, Back;
    LONG X, Y;
    NTSTATUS Status;

    for (Y = 0; Y < H; ++Y)
        for (X = 0; X < W; ++X)
        {
            ULONG Value = 0xFF000000u | ((ULONG)Y << 8) | (ULONG)X;
            memcpy(Source + (SIZE_T)Y * PITCH + (SIZE_T)X * 4, &Value, sizeof(Value));
        }

    Rect = (RECT){ 1, 0, 4, 2 };
    CHECK(SoftGpu2dRotateRect180(W, H, &Rect, &Rotated), "a rectangle inside the mode rotates");
    CHECK(Rotated.left == 3 && Rotated.top == 3 && Rotated.right == 6 && Rotated.bottom == 5,
          "rotated rectangle (%d,%d)-(%d,%d)", Rotated.left, Rotated.top, Rotated.right, Rotated.bottom);
    CHECK(SoftGpu2dRotateRect180(W, H, &Rotated, &Back) && memcmp(&Back, &Rect, sizeof(Rect)) == 0,
          "rotating twice gives the rectangle back");
    Rect = (RECT){ 0, 0, W, H };
    CHECK(SoftGpu2dRotateRect180(W, H, &Rect, &Rotated) && memcmp(&Rotated, &Rect, sizeof(Rect)) == 0,
          "the whole mode maps onto itself");
    Rect = (RECT){ 0, 0, W + 1, H };
    CHECK(!SoftGpu2dRotateRect180(W, H, &Rect, &Rotated), "a rectangle past the mode is refused");
    Rect = (RECT){ 2, 2, 2, 3 };
    CHECK(!SoftGpu2dRotateRect180(W, H, &Rect, &Rotated), "an empty rectangle is refused");
    Rect = (RECT){ -1, 0, 2, 3 };
    CHECK(!SoftGpu2dRotateRect180(W, H, &Rect, &Rotated), "a negative origin is refused");

    memset(Scanout, 0xEE, sizeof(Scanout));
    Rect = (RECT){ 0, 0, W, H };
    Status = SoftGpu2dCopyRectRotate180(Source, sizeof(Source), PITCH, &Rect, Scanout, sizeof(Scanout), PITCH, &Rect);
    CHECK(Status == STATUS_SUCCESS, "full rotated copy returned 0x%x", (unsigned)Status);
    for (Y = 0; Y < H; ++Y)
        for (X = 0; X < W; ++X)
            CHECK(Pixel(Scanout, X, Y) == Pixel(Source, W - 1 - X, H - 1 - Y),
                  "scanout (%d,%d) holds 0x%08x", X, Y, Pixel(Scanout, X, Y));
    for (Y = 0; Y < H; ++Y)
        CHECK(Scanout[(SIZE_T)Y * PITCH + W * 4] == 0xEE, "row %d padding untouched", Y);

    memset(Scanout, 0xEE, sizeof(Scanout));
    Rect = (RECT){ 1, 0, 4, 2 };
    CHECK(SoftGpu2dRotateRect180(W, H, &Rect, &Rotated), "dirty rectangle rotates");
    Status = SoftGpu2dCopyRectRotate180(Source, sizeof(Source), PITCH, &Rect, Scanout, sizeof(Scanout), PITCH, &Rotated);
    CHECK(Status == STATUS_SUCCESS, "partial rotated copy returned 0x%x", (unsigned)Status);
    for (Y = 0; Y < H; ++Y)
        for (X = 0; X < W; ++X)
        {
            BOOLEAN Inside = X >= Rotated.left && X < Rotated.right && Y >= Rotated.top && Y < Rotated.bottom;
            ULONG Expected = Inside ? Pixel(Source, W - 1 - X, H - 1 - Y) : 0xEEEEEEEEu;
            CHECK(Pixel(Scanout, X, Y) == Expected, "partial scanout (%d,%d) holds 0x%08x, expected 0x%08x",
                  X, Y, Pixel(Scanout, X, Y), Expected);
        }

    Rect = (RECT){ 0, 0, 3, 2 };
    Rotated = (RECT){ 0, 0, 2, 3 };
    CHECK(SoftGpu2dCopyRectRotate180(Source, sizeof(Source), PITCH, &Rect, Scanout, sizeof(Scanout), PITCH, &Rotated) ==
              STATUS_NOT_SUPPORTED, "mismatched sizes are refused");
    Rect = (RECT){ 0, 0, 3, 2 };
    Rotated = (RECT){ 1, 0, 4, 2 };
    CHECK(SoftGpu2dCopyRectRotate180(Source, sizeof(Source), PITCH, &Rect, Source, sizeof(Source), PITCH, &Rotated) ==
              STATUS_NOT_SUPPORTED, "an overlapping in-place copy is refused");
    Rect = (RECT){ 0, 3, 3, H + 1 };
    CHECK(SoftGpu2dCopyRectRotate180(Source, sizeof(Source), PITCH, &Rect, Scanout, sizeof(Scanout), PITCH, &Rect) ==
              STATUS_INVALID_BUFFER_SIZE, "a rectangle past the surface is refused");

    printf("softgpu rotate180: %s\n", Failures ? "FAIL" : "PASS");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    c = pathlib.Path(tmp) / 'test.c'
    exe = pathlib.Path(tmp) / 'test'
    c.write_text(fixture + code + main)
    r = subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', '-fsanitize=address,undefined', '-o', str(exe), str(c)],
                       capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout + r.stderr)
        fail('fixture compiled')
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    sys.exit(r.returncode)
