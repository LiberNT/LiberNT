# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Clipboard data of any size, and bitmaps made from it
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

HEADER = r'''
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define _In_
#define APIENTRY
#define FASTCALL
#define NTAPI
#define WINAPI
#define STATUS_SUCCESS 0
#define CONST const
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define TRACE(...) ((void)0)
#define ERR(...) ((void)0)
#define NT_SUCCESS(s) ((s) >= 0)
#define MAXULONG 0xFFFFFFFFu
#define max(a, b) ((a) > (b) ? (a) : (b))
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory memcpy
#define _SEH2_TRY do
#define _SEH2_EXCEPT(x) while (0); if (0)
#define _SEH2_END
#define _SEH2_GetExceptionCode() 0
#define ProbeForRead(p, n, a) ((void)0)
#define ProbeForWrite(p, n, a) ((void)0)
#define SetLastNtError(s) ((void)0)
#define RGB(r, g, b) ((uint32_t)((r) | (g) << 8 | (b) << 16))
typedef void VOID, *PVOID, *HANDLE, *HDC, *HWND, *HBITMAP, *PTHREADINFO;
typedef int32_t INT, BOOL, LONG, NTSTATUS;
typedef uint32_t DWORD, ULONG, UINT;
typedef uint16_t WORD;
typedef uint8_t BYTE, BOOLEAN;
typedef uintptr_t WPARAM;
typedef struct { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
typedef struct { BYTE rgbtBlue, rgbtGreen, rgbtRed; } RGBTRIPLE;
typedef struct { DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression, biSizeImage; LONG biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant; } BITMAPINFOHEADER;
typedef struct { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; } BITMAPINFO, *PBITMAPINFO;
typedef struct { DWORD bcSize; WORD bcWidth, bcHeight, bcPlanes, bcBitCount; } BITMAPCOREHEADER;
typedef struct { BITMAPCOREHEADER bmciHeader; RGBTRIPLE bmciColors[1]; } BITMAPCOREINFO;
enum { DIB_RGB_COLORS, DIB_PAL_COLORS, DIB_PAL_INDICES, BI_RGB = 0, BI_BITFIELDS = 3, CBM_INIT = 4, DCX_USESTYLE = 0x10000, GDI_OBJ_HMGR_PUBLIC = 0 };
enum { CF_TEXT = 1, CF_BITMAP, CF_METAFILEPICT, CF_OEMTEXT = 7, CF_DIB, CF_PALETTE, CF_UNICODETEXT = 13, CF_ENHMETAFILE, CF_LOCALE = 16, CF_DIBV5, TAG_DIB = 1, USERTAG_CLIPBOARD, PagedPool = 1, TYPE_CLIPDATA = 6, WM_RENDERFORMAT = 0x305 };
enum { ERROR_ACCESS_DENIED = 5, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_CLIPBOARD_NOT_OPEN = 1418, JOB_OBJECT_UILIMIT_READCLIPBOARD = 2 };
typedef struct { HANDLE h; DWORD cLockObj; } HEAD;
typedef struct { HEAD head; DWORD Pad, cbData; BYTE Data[]; } CLIPBOARDDATA, *PCLIPBOARDDATA;
typedef struct { UINT fmt; HANDLE hData; BOOL fGlobalHandle; } CLIP, *PCLIP;
typedef struct { struct { struct { void *ppi; } *pti; } head; } WND, *PWND;
typedef struct { DWORD cNumClipFormats, iClipSequenceNumber; BOOL fInDelayedRendering; PCLIP pClipBase; PWND spwndClipOwner; } WINSTATION_OBJECT, *PWINSTATION_OBJECT;
typedef struct { UINT uFmtRet; BOOL fGlobalHandle; HANDLE hLocale, hPalette; } GETCLIPBDATA, *PGETCLIPBDATA;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static void Fault(int s) { Fail("uses memory behind the data"); }
/* Each block ends at a page that nobody can touch */
static PVOID Block(size_t n)
{
    size_t Page = getpagesize(), Size = (n + Page - 1) / Page * Page;
    char *p = mmap(NULL, Size + Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) _exit(4);
    mprotect(p + Size, Page, PROT_NONE);
    return p + Size - ((n + 7) & ~(size_t)7);
}
static int Locks, RefuseObjects;
static ULONG Asked;
static PVOID ExAllocatePoolWithTag(int Pool, size_t n, int Tag) { return Block(n); }
static void ExFreePoolWithTag(PVOID p, int Tag) { }
static void EngSetLastError(int e) { }
static void UserEnterExclusive(void) { Locks++; }
static void UserLeave(void) { Locks--; }
static PVOID gHandleTable;
static PVOID UserCreateObject(PVOID t, PVOID d, PVOID p, HANDLE *h, int Type, ULONG Size)
{
    CLIPBOARDDATA *o;
    Asked = Size;
    if (RefuseObjects || Size > 0x10000000) return NULL;
    o = Block(Size);
    *h = o->head.h = o;
    return o;
}
static PVOID UserGetObject(PVOID t, HANDLE h, int Type) { return h; }
static void UserDereferenceObject(PVOID o) { }
static void UserDeleteObject(HANDLE h, int Type) { }
#define ObDereferenceObject(o) ((void)0)
static HDC UserGetDCEx(PWND w, PVOID r, int f) { return (HDC)1; }
static void UserReleaseDC(PWND w, HDC d, BOOL e) { }
static void GreSetObjectOwner(HBITMAP b, int o) { }
#define UserHMGetHandle(w) ((HWND)(w))
static void IntFreeElementData(PCLIP p) { }
static void IntSynthesizeDib(PWINSTATION_OBJECT w, HBITMAP b) { }
static void co_IntSendMessage(HWND w, UINT m, WPARAM f, intptr_t l) { }
static WINSTATION_OBJECT Station;
static PWINSTATION_OBJECT IntGetWinStaForCbAccess(void) { return &Station; }
#define IntIsJobUiLimited(x) FALSE
#define IntIsClipboardOpenByMe(w) TRUE
#define IntIsJobHandleAccessible(h, p) TRUE
static INT DIB_GetDIBImageBytes(INT w, INT h, INT d) { return ((w * d + 31) / 32 * 4) * (h < 0 ? -h : h); }
static int Made;
static const BYTE *Bits;
static volatile unsigned Sum;
static DWORD Left;
/* Reads the header, its colors and all bits that it is told about */
static HBITMAP GreCreateDIBitmapInternal(HDC d, INT w, INT h, DWORD Init, BYTE *p, PBITMAPINFO i, DWORD Usage, DWORD fl, UINT Size, HANDLE x)
{
    DWORD n, Colors = i->bmiHeader.biBitCount <= 8 ? 1 << i->bmiHeader.biBitCount : i->bmiHeader.biCompression == BI_BITFIELDS ? 3 : 0;
    const BYTE *c = (const BYTE *)i + i->bmiHeader.biSize;
    if (i->bmiHeader.biBitCount <= 8 && i->bmiHeader.biClrUsed && i->bmiHeader.biClrUsed < Colors) Colors = i->bmiHeader.biClrUsed;
    for (n = 0; n < Colors * 4; n++) Sum += c[n];
    for (n = 0; n < Size; n++) Sum += p[n];
    Bits = p; Left = Size; Made++;
    return Size && Size >= (DWORD)DIB_GetDIBImageBytes(w, h, i->bmiHeader.biBitCount) ? (HBITMAP)0x1000 : NULL;
}
'''

MAIN = r'''
static void Add(UINT Format, HANDLE Data, BOOL Global) { if (!IntAddFormatedData(&Station, Format, Data, Global, TRUE)) _exit(4); }
static PCLIPBOARDDATA Data(DWORD Size) { HANDLE h; PCLIPBOARDDATA o = UserCreateObject(NULL, NULL, NULL, &h, TYPE_CLIPDATA, offsetof(CLIPBOARDDATA, Data) + Size); o->cbData = Size; return o; }
/* A DIB whose data ends where the caller said */
static PCLIPBOARDDATA Dib(DWORD Size, const void *Header, DWORD HeaderSize) { PCLIPBOARDDATA o = Data(Size); memset(o->Data, 0x55, Size); memcpy(o->Data, Header, Size < HeaderSize ? Size : HeaderSize); return o; }
static HANDLE Get(UINT Format) { static GETCLIPBDATA g; HANDLE h = NtUserGetClipboardData(Format, &g); if (Locks) Fail("leaves the lock held"); return h; }
static HANDLE Bitmap(PCLIPBOARDDATA o) { memset(&Station, 0, sizeof(Station)); Made = 0; Bits = NULL; Add(CF_DIB, o, TRUE); Add(CF_BITMAP, DATA_SYNTH_KRNL, FALSE); return Get(CF_BITMAP); }

static BITMAPINFOHEADER Info(WORD Bpp, DWORD Compression, DWORD Colors) { BITMAPINFOHEADER h = {40, 8, 3, 1, Bpp, Compression, 0, 0, 0, Colors}; return h; }
static void Whole(WORD Bpp, DWORD Compression, DWORD Colors, DWORD Table) { BITMAPINFOHEADER h = Info(Bpp, Compression, Colors); DWORD n = 40 + Table + DIB_GetDIBImageBytes(8, 3, Bpp); PCLIPBOARDDATA o = Dib(n, &h, 40); if (!Bitmap(o)) Fail("makes no bitmap"); if (Bits != o->Data + 40 + Table || Left != n - 40 - Table) Fail("finds the pixels at a wrong place"); }
static void TrueColor(void) { Whole(24, BI_RGB, 0, 0); Whole(32, BI_RGB, 0, 0); }
static void Masks(void) { Whole(16, BI_BITFIELDS, 0, 12); Whole(32, BI_BITFIELDS, 0, 12); }
static void Palette(void) { Whole(8, BI_RGB, 0, 1024); Whole(4, BI_RGB, 0, 64); Whole(1, BI_RGB, 0, 8); Whole(8, BI_RGB, 7, 28); }
static void Core(void) { BITMAPCOREHEADER h = {12, 8, 3, 1, 24}; PCLIPBOARDDATA o = Dib(12 + 72, &h, 12); if (!Bitmap(o) || Bits != o->Data + 12 || Left != 72) Fail("makes no bitmap"); }
/* Data that is cut off somewhere gives no bitmap */
static void Cut(const void *Header, DWORD Size, DWORD From, DWORD To) { DWORD n; for (n = From; n < To; n += 4) if (Bitmap(Dib(n, Header, Size))) Fail("makes a bitmap from a part of the data"); }
static void CutHeader(void) { BITMAPINFOHEADER h = Info(24, BI_RGB, 0); Cut(&h, 40, 0, 40); }
static void CutPixels(void) { BITMAPINFOHEADER h = Info(24, BI_RGB, 0); Cut(&h, 40, 40, 40 + 72); }
static void CutPalette(void) { BITMAPINFOHEADER h = Info(8, BI_RGB, 0); Cut(&h, 40, 40, 40 + 1024 + 24); }
static void CutMasks(void) { BITMAPINFOHEADER h = Info(16, BI_BITFIELDS, 0); Cut(&h, 40, 40, 40 + 12 + 48); }
static void CutCore(void) { BITMAPCOREHEADER h = {12, 8, 3, 1, 24}; Cut(&h, 12, 0, 12 + 72); }
static void CutCorePalette(void) { BITMAPCOREHEADER h = {12, 8, 3, 1, 8}; Cut(&h, 12, 12, 12 + 768 + 24); }
static void WrongHeader(void) { static const DWORD Sizes[] = {0, 1, 4, 11, 13, 16, 39, 200, 0x7fffffff, 0xffffffff}; int i; for (i = 0; i < 10; i++) { BITMAPINFOHEADER h = Info(24, BI_RGB, 0); h.biSize = Sizes[i]; if (Bitmap(Dib(112, &h, 40))) Fail("accepts a header of a wrong size"); } for (i = 16; i < 40; i += 8) { BITMAPINFOHEADER h = Info(24, BI_RGB, 0); h.biSize = i; if (Bitmap(Dib(i, &h, 40))) Fail("accepts a header of a wrong size"); } }

/* Makes an object for the data, or none */
static void Convert(DWORD Size, int Fits)
{
    static char *Source;
    PCLIPBOARDDATA o;
    if (!Source && (Source = mmap(NULL, 0x100000000ull, PROT_READ, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0)) == MAP_FAILED) _exit(4);
    Asked = 0;
    o = NtUserConvertMemHandle(Source, Size);
    if (Locks) Fail("leaves the lock held");
    if (!Fits ? !!o : !o || o->cbData != Size) Fail(Fits ? "refuses the data" : "accepts data that it has no memory for");
    if (Asked && Asked < Size) Fail("asks for too little memory");
}
static void Sizes(void) { Convert(0, 1); Convert(1, 1); Convert(4096, 1); Convert(0x100000, 1); }
static void LargeSizes(void) { Convert(0x7fffffff, 0); Convert(0xfffffff0u - sizeof(CLIPBOARDDATA), 0); Convert(0xffffffffu - sizeof(CLIPBOARDDATA), 0); }
static void LargestSizes(void) { DWORD n; for (n = 0; n < sizeof(CLIPBOARDDATA); n++) Convert(0xffffffffu - n, 0); }
static void NoObject(void) { RefuseObjects = 1; Convert(16, 0); }

static void Text(UINT Have, HANDLE Expected) { static const UINT f[] = {CF_TEXT, CF_OEMTEXT, CF_UNICODETEXT}; int i; memset(&Station, 0, sizeof(Station)); Add(Have, (HANDLE)0x2000, TRUE); for (i = 0; i < 3; i++) if (f[i] != Have) Add(f[i], DATA_SYNTH_USER, FALSE); for (i = 0; i < 3; i++) if (Get(f[i]) != Expected) Fail("does not find the text"); }
static void AnyText(void) { Text(CF_TEXT, (HANDLE)0x2000); Text(CF_OEMTEXT, (HANDLE)0x2000); Text(CF_UNICODETEXT, (HANDLE)0x2000); }
/* There was no memory to add one of the other text formats */
static void MissingText(void) { memset(&Station, 0, sizeof(Station)); Add(CF_OEMTEXT, (HANDLE)0x2000, TRUE); Add(CF_TEXT, DATA_SYNTH_USER, FALSE); if (Get(CF_TEXT) != (HANDLE)0x2000) Fail("does not find the text"); memset(&Station, 0, sizeof(Station)); Add(CF_OEMTEXT, (HANDLE)0x2000, TRUE); Add(CF_UNICODETEXT, DATA_SYNTH_USER, FALSE); if (Get(CF_UNICODETEXT) != (HANDLE)0x2000) Fail("does not find the text"); }

static int Cases, Failures;
static void Case(const char *Name, void (*Test)(void))
{
    int Result = 0;
    pid_t Child, Ended = -1;
    fflush(stdout);
    Child = fork();
    if (!Child) { alarm(60); signal(SIGSEGV, Fault); signal(SIGBUS, Fault); Test(); _exit(0); }
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child || (WIFEXITED(Result) && WEXITSTATUS(Result) == 4)) { printf("a case could not run\n"); exit(2); }
    Cases++; Failures += Result != 0;
    printf("%s %s\n", Result ? "FAIL" : "ok  ", Name);
}
int main(void)
{
    Case("a bitmap without a palette", TrueColor);
    Case("a bitmap with color masks", Masks);
    Case("a bitmap with a palette", Palette);
    Case("a bitmap with an old header", Core);
    Case("a header that is cut off", CutHeader);
    Case("pixels that are cut off", CutPixels);
    Case("a palette that is cut off", CutPalette);
    Case("color masks that are cut off", CutMasks);
    Case("an old header or its pixels that are cut off", CutCore);
    Case("the palette of an old header that is cut off", CutCorePalette);
    Case("a header of a wrong size", WrongHeader);
    Case("data of usual sizes", Sizes);
    Case("data that is too large", LargeSizes);
    Case("data of the largest sizes", LargestSizes);
    Case("no memory for the data", NoObject);
    Case("text in each format", AnyText);
    Case("a text format that is missing", MissingText);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'subsystems/win/win32k'
clipboard, dib = ((folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('user/ntuser/clipboard.c', 'gdi/ntgdi/dibobj.c'))


def function(source, name):
    return re.search(r'(?m)^(?:\w[\w *]*\n){0,2}(?:[\w ]+ )?' + name + r' ?\([^;]*?\)\n\{.*?^\}\n', source, re.S).group(0)


code = [HEADER] + re.findall(r'(?m)^#define (?:IS_)?DATA_.*$', clipboard)
code += [function(dib, n) for n in ('DIB_BitmapInfoSize', 'DIB_ConvertBitmapInfo')] + ['#define DIB_FreeConvertedBitmapInfo(c, o, u) ((void)0)']
code += [function(clipboard, n) for n in ('IntGetFormatElement', 'IntAddFormatedData', 'IntSynthesizeBitmap', 'IntRenderDelayedFormat', 'NtUserGetClipboardData', 'NtUserConvertMemHandle')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
