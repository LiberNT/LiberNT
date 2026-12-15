# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The cursor of the VGA display driver and the screen memory behind it
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

HEADER = r'''
#pragma once
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define VOID void
#define APIENTRY
#define FASTCALL
#define TRUE 1
#define FALSE 0
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
typedef void *PVOID, *HANDLE, *HSURF, *DHPDEV, *DHSURF, *HDEV;
typedef int32_t BOOL, LONG;
typedef uint32_t ULONG, DWORD, *PULONG;
typedef uint16_t USHORT;
typedef uint8_t UCHAR, *PUCHAR;
typedef struct { LONG left, top, right, bottom; } RECTL, *PRECTL;
typedef struct { LONG cx, cy; } SIZEL;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { DHPDEV dhpdev; ULONG cjBits; PVOID pvScan0; LONG lDelta; } SURFOBJ;
typedef struct { int Unused; } XLATEOBJ;
typedef struct { ULONG Flags, Width, Height, WidthInBytes, Enable; short Column, Row; UCHAR Pixels[1]; } VIDEO_POINTER_ATTRIBUTES, *PVIDEO_POINTER_ATTRIBUTES;
typedef struct { BOOL Free; DWORD Offset; ULONG Size; LIST_ENTRY ListEntry; } SAVED_SCREEN_BITS, *PSAVED_SCREEN_BITS;
typedef struct { USHORT x, y; } XYPAIR;
typedef struct { HANDLE KMDriver; HDEV GDIDevHandle; HSURF SurfHandle; PVOID AssociatedSurf; XYPAIR xyHotSpot; PVIDEO_POINTER_ATTRIBUTES pPointerAttributes; PSAVED_SCREEN_BITS ImageBehindCursor; SIZEL sizeSurf; PVOID fbScreen; } PDEV, *PPDEV;
typedef struct { ULONG ident, flSurf, Format, jReserved1, jReserved2; PPDEV ppdev; SIZEL sizeSurf; PVOID NextPlane, Scan0, BitmapStart, StartBmp, BankInfo, BankInfo2RW, BankBufferPlane0, ssbList; } DEVSURF, *PDEVSURF;
enum { SPS_ERROR, SPS_DECLINE, SPS_ACCEPT_NOEXCLUDE, ALLOC_TAG = 1, FL_ZERO_MEMORY = 1, GRA_I = 1, GRA_D, VGA_NORMAL = 0, VGA_AND = 8, VGA_OR = 16, VGA_XOR = 24, DEVSURF_IDENT = 1, BMF_PHYSDEVICE, BMF_4BPP };
enum { HOOK_BITBLT = 1, HOOK_PAINT = 2, HOOK_LINETO = 4, HOOK_COPYBITS = 8, HOOK_TRANSPARENTBLT = 16, IOCTL_VIDEO_RESET_DEVICE = 1 };

static const char *Why = "";
static void Fail(const char *Text) { printf("  %s%s\n", Text, Why); fflush(stdout); _exit(1); }
static void Fault(int s) { Fail("uses memory that is not its own"); }

static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static void InsertHeadList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h->Flink; e->Blink = h; h->Flink->Blink = e; h->Flink = e; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }

static int Live, Requests, RefuseAt;
static PVOID EngAllocMem(int Flags, size_t n, int Tag) { PVOID p; if (++Requests == RefuseAt) return NULL; p = malloc(n); memset(p, Flags & FL_ZERO_MEMORY ? 0 : 0xA5, n); Live++; return p; }
static void EngFreeMem(PVOID p) { if (!p) Fail("frees a NULL pointer"); memset(p, 0x5A, 1); Live--; free(p); }

/* 64 KB of one plane. In write mode 1 the card stores the byte that was read last. */
#define SCREEN_X 640
#define SCREEN_Y 480
#define VISIBLE ((SCREEN_X * SCREEN_Y) >> 3)
static UCHAR Memory[65536];
static UCHAR *vidmem = Memory;
static int Index, Register[256], Latch;
static void WRITE_PORT_UCHAR(PUCHAR Port, int v) { if ((uintptr_t)Port == GRA_I) Index = v; else Register[Index] = v; }
static void InMemory(PUCHAR p) { if (p < Memory || p >= Memory + sizeof(Memory)) Fail("leaves the memory of the card"); }
static UCHAR READ_REGISTER_UCHAR(PUCHAR p) { InMemory(p); return Latch = *p; }
static void WRITE_REGISTER_UCHAR(PUCHAR p, int v)
{
    InMemory(p);
    if (Register[5] == 1) { *p = Latch; return; }
    if (Register[3] == VGA_AND) v &= Latch; else if (Register[3] == VGA_XOR) v ^= Latch;
    *p = (*p & ~Register[8]) | (v & Register[8]);
}

VOID VGADDI_BltFromSavedScreenBits(ULONG, ULONG, PSAVED_SCREEN_BITS, ULONG, ULONG);
VOID VGADDI_BltToSavedScreenBits(PSAVED_SCREEN_BITS, ULONG, ULONG, ULONG, ULONG);
VOID VGADDI_FreeSavedScreenBits(PSAVED_SCREEN_BITS);
PSAVED_SCREEN_BITS VGADDI_AllocSavedScreenBits(ULONG);
VOID VGADDI_InitializeOffScreenMem(ULONG, ULONG);
BOOL InitPointer(PPDEV);
VOID FreePointer(PPDEV);

static BOOL VGAInitialized, SurfaceFails;
static BOOL InitVGA(PPDEV p, BOOL First) { return TRUE; }
static BOOL DeinitVGA(PPDEV p) { return TRUE; }
static void InitSavedBits(PPDEV p) { }
#define EngDeviceIoControl(...) 0
#define EngCreateDeviceSurface(...) (SurfaceFails ? NULL : (HSURF)1)
#define EngAssociateSurface(...) TRUE
#define EngDeleteSurface(h) ((void)0)
'''

MAIN = r'''
#define TOTAL (65536 - VISIBLE)
static PDEV Dev;
static SURFOBJ Screen = {&Dev};
static UCHAR Shape[1 << 17];
static UCHAR Picture[VISIBLE];

static void Start(void) { memset(&Dev, 0, sizeof(Dev)); Dev.sizeSurf.cx = SCREEN_X; Dev.sizeSurf.cy = SCREEN_Y; Register[8] = 0xFF; VGADDI_InitializeOffScreenMem(VISIBLE, TOTAL); }
static void Surface(void) { Start(); if (!DrvEnableSurface(&Dev)) Fail("cannot enable the surface"); }
static int Shade;
static void Paint(void) { int i; for (i = 0; i < VISIBLE; i++) Memory[i] = Picture[i] = i * 7 + (i >> 8) + Shade; }
static void SamePicture(void) { if (memcmp(Memory, Picture, VISIBLE)) Fail("does not restore the screen behind the cursor"); }

/* Each byte behind the screen belongs to exactly one block */
static void CheckBlocks(int Used, int Entries)
{
    static UCHAR Seen[TOTAL];
    PLIST_ENTRY e;
    ULONG i, Taken = 0, Count = 0;
    memset(Seen, 0, sizeof(Seen));
    for (e = SavedBitsList.Flink; e != &SavedBitsList; e = e->Flink)
    {
        PSAVED_SCREEN_BITS b = CONTAINING_RECORD(e, SAVED_SCREEN_BITS, ListEntry);
        if (++Count > 1000) Fail("breaks the list of blocks");
        if (b->Offset < VISIBLE || b->Offset + b->Size > 65536) Fail("has a block outside of the memory behind the screen");
        for (i = 0; i < b->Size; i++) if (Seen[b->Offset - VISIBLE + i]++) Fail("has two blocks for the same memory");
        if (!b->Free) Taken += b->Size;
    }
    for (i = 0; i < TOTAL; i++) if (!Seen[i]) Fail("loses screen memory");
    if (Taken != Used) Fail("has the wrong amount of memory in use");
    if (Entries && Count != Entries) Fail("does not join free blocks");
}
static ULONG SetShape(int Width, int Height, int x, int y)
{
    SURFOBJ Mask = {0};
    RECTL r;
    int i;
    for (i = 0; i < (int)sizeof(Shape); i++) Shape[i] = i * 5 + 1;
    Mask.lDelta = Width / 8; Mask.cjBits = Width / 8 * Height * 2; Mask.pvScan0 = Shape;
    return DrvSetPointerShape(&Screen, &Mask, NULL, NULL, 0, 0, x, y, &r, 0);
}
#define BEHIND(w, h) (((w) + 16) * (h) / 8)

static void Shown(void) { Surface(); Paint(); if (SetShape(32, 32, 100, 50) != SPS_ACCEPT_NOEXCLUDE) Fail("refuses a normal cursor"); if (!memcmp(Memory, Picture, VISIBLE)) Fail("does not draw the cursor"); DrvMovePointer(&Screen, 300, 200, NULL); DrvMovePointer(&Screen, -1, -1, NULL); SamePicture(); }
static void Larger(void) { Surface(); Paint(); if (SetShape(64, 64, 8, 8) != SPS_ACCEPT_NOEXCLUDE) Fail("refuses a large cursor"); DrvMovePointer(&Screen, -1, -1, NULL); SamePicture(); CheckBlocks(BEHIND(64, 64), 0); }
static void One(void) { PSAVED_SCREEN_BITS a; Start(); a = VGADDI_AllocSavedScreenBits(192); if (!a) Fail("has no block"); CheckBlocks(192, 2); VGADDI_FreeSavedScreenBits(a); CheckBlocks(0, 1); }
static void Whole(void) { PSAVED_SCREEN_BITS a; Start(); a = VGADDI_AllocSavedScreenBits(TOTAL); if (!a || VGADDI_AllocSavedScreenBits(1)) Fail("gives out memory that it does not have"); CheckBlocks(TOTAL, 1); VGADDI_FreeSavedScreenBits(a); CheckBlocks(0, 1); }
static void Several(void) { Start(); if (!VGADDI_AllocSavedScreenBits(192) || !VGADDI_AllocSavedScreenBits(640) || !VGADDI_AllocSavedScreenBits(192)) Fail("has no block"); CheckBlocks(1024, 4); }
static void AnyOrder(void)
{
    static const int Order[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    int i, j;
    for (i = 0; i < 6; i++)
    {
        PSAVED_SCREEN_BITS b[3];
        int Left = 900;
        Start();
        for (j = 0; j < 3; j++) b[j] = VGADDI_AllocSavedScreenBits(300);
        for (j = 0; j < 3; j++) { VGADDI_FreeSavedScreenBits(b[Order[i][j]]); CheckBlocks(Left -= 300, 0); }
        CheckBlocks(0, 1);
    }
}
static void NoEntry(void) { Start(); RefuseAt = Requests + 1; if (VGADDI_AllocSavedScreenBits(192)) Fail("gives out a block without an entry"); CheckBlocks(0, 1); }
static void NoList(void) { RefuseAt = 1; Start(); if (DrvEnableSurface(&Dev)) Fail("enables a surface without memory for the cursor"); }
static void NoSurface(void)
{
    int i, Before;
    for (i = 1; i <= 3; i++)
    {
        Start(); Before = Live; RefuseAt = Requests + i;
        if (DrvEnableSurface(&Dev)) Fail("enables a surface without memory for the cursor");
        if (Live != Before) Fail("loses memory");
        CheckBlocks(0, 1);
        RefuseAt = 0;
    }
}
static void LateFailure(void) { int Before; Start(); Before = Live; SurfaceFails = TRUE; if (DrvEnableSurface(&Dev)) Fail("enables a surface that does not exist"); if (Live != Before) Fail("loses memory"); CheckBlocks(0, 1); }
static void KeepsOld(void) { if (Dev.pPointerAttributes->Width != 32 || Dev.pPointerAttributes->Height != 32) Fail("loses the old cursor"); CheckBlocks(BEHIND(32, 32), 0); DrvMovePointer(&Screen, 40, 40, NULL); DrvMovePointer(&Screen, -1, -1, NULL); SamePicture(); }
static void TooLarge(void) { int Before; Surface(); Paint(); Before = Live; if (SetShape(512, 512, 8, 8) != SPS_DECLINE) Fail("accepts a cursor that it has no memory for"); if (Live != Before) Fail("loses memory"); KeepsOld(); }
static void NoShape(void)
{
    int i, Before;
    Surface(); Paint();
    for (i = 1; i <= 2; i++)
    {
        Before = Live; RefuseAt = Requests + i;
        if (SetShape(64, 64, 8, 8) != SPS_DECLINE) Fail("accepts a cursor that it has no memory for");
        RefuseAt = 0;
        if (Live != Before) Fail("loses memory");
        KeepsOld();
    }
}
static void ManyShapes(void) { int i, w; Surface(); Paint(); for (i = 0; i < 400; i++) { w = 16 << (i * 7 % 4); if (SetShape(w, w, 8, 8) != SPS_ACCEPT_NOEXCLUDE) Fail("refuses a cursor after others"); CheckBlocks(BEHIND(w, w), 0); DrvMovePointer(&Screen, -1, -1, NULL); SamePicture(); } }
static void ManyModes(void) { int i, Before; Surface(); Before = Live; for (i = 0; i < 300; i++) { DrvAssertMode(&Dev, FALSE); if (!DrvAssertMode(&Dev, TRUE)) Fail("cannot return to graphics mode"); DrvMovePointer(&Screen, 9, 9, NULL); DrvMovePointer(&Screen, -1, -1, NULL); } if (Live != Before) Fail("loses memory"); CheckBlocks(BEHIND(32, 32), 0); }
static void LargeModes(void) { Surface(); Paint(); if (SetShape(64, 64, 8, 8) != SPS_ACCEPT_NOEXCLUDE) Fail("refuses a large cursor"); DrvAssertMode(&Dev, FALSE); Shade = 99; Paint(); RefuseAt = Requests + 1; if (!DrvAssertMode(&Dev, TRUE)) Fail("cannot return to graphics mode"); DrvMovePointer(&Screen, 200, 100, NULL); DrvMovePointer(&Screen, -1, -1, NULL); SamePicture(); CheckBlocks(BEHIND(64, 64), 0); }
static void Disabled(void) { Surface(); DrvDisableSurface(&Dev); if (Live != 2) Fail("loses memory"); CheckBlocks(0, 1); }

static int Cases, Failures;
static void Case(const char *Name, void (*Test)(void))
{
    int Result = 0;
    pid_t Child, Ended = -1;
    fflush(stdout);
    Child = fork();
    if (!Child) { alarm(20); signal(SIGSEGV, Fault); signal(SIGBUS, Fault); Test(); fflush(stdout); _exit(0); }
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child) { printf("a case could not run\n"); exit(2); }
    Cases++; Failures += Result != 0;
    printf("%s %s\n", Result ? "FAIL" : "ok  ", Name);
}
int main(void)
{
    Case("show, move and hide a cursor", Shown);
    Case("change to a larger cursor", Larger);
    Case("take one block and give it back", One);
    Case("take all memory behind the screen", Whole);
    Case("take several blocks", Several);
    Case("give blocks back in any order", AnyOrder);
    Case("no memory for the entry of a block", NoEntry);
    Case("no memory for the list of blocks", NoList);
    Case("no memory to enable the surface", NoSurface);
    Case("the surface fails after the cursor is set up", LateFailure);
    Case("a cursor that does not fit behind the screen", TooLarge);
    Case("no memory for another cursor", NoShape);
    Case("many cursors of different sizes", ManyShapes);
    Case("return to graphics mode many times", ManyModes);
    Case("return to graphics mode with a larger cursor, without memory", LargeModes);
    Case("disable the surface", Disabled);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = (options.root / 'subsystems/win/win32k/drivers/displays/vga').resolve()
enable = (folder / 'main/enable.c').read_text(errors='replace').replace('\r\n', '\n')


def function(name):
    return re.search(r'(?m)^\w+ APIENTRY\n' + name + r'\(.*?^\}\n', enable, re.S).group(0)


pointer = (folder / 'objects/pointer.c').read_text(errors='replace').replace('\r\n', '\n')
code = ['#include <vgaddi.h>', '#include "%s"' % (folder / 'objects/offscreen.c'), pointer]
code += [function(n) for n in ('DrvEnableSurface', 'DrvDisableSurface', 'DrvAssertMode')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    (Path(temp) / 'vgaddi.h').write_text(HEADER)
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-I', temp, '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
