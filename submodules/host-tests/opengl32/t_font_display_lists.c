/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The font functions follow a driver that changes its function table with the open display list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* wgl_font.c calls abs. The compiler's own x86 intrinsic headers used to pull stdlib.h in through the
   host intrinsics stub; read them no more, the test itself must declare it before the extraction */
#include <stdlib.h>
#include "../../../dll/opengl/opengl32/wgl_font.c"
#include "../../../dll/opengl/opengl32/apistubs.c"

#include <stdio.h>

#define FONT_DC ((HDC)(ULONG_PTR)0x1234)
#define MEMORY_DC ((HDC)(ULONG_PTR)0x5678)
#define FIRST_LIST 100

static TEB Teb;
static GLDISPATCHTABLE Drawing, Recording;
static BOOL Raster, Outline;
static DWORD Bits[64];
static ULONG Lists, Recorded, Drawn, WrongTable;
static GLuint OpenList;
static GLint Alignment;
static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

PTEB NTAPI NtCurrentTeb(VOID) { return &Teb; }
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
unsigned char __cdecl __wine_dbg_get_channel_flags(struct __wine_debug_channel *Channel) { return 0; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x10; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size + 1); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }
HGLRC WINAPI wglGetCurrentContext(VOID) { return (HGLRC)(ULONG_PTR)1; }
HDC WINAPI CreateCompatibleDC(HDC Dc) { return MEMORY_DC; }
BOOL WINAPI DeleteDC(HDC Dc) { return TRUE; }
BOOL WINAPI DeleteObject(HGDIOBJ Object) { return TRUE; }
HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object) { return (HGDIOBJ)(ULONG_PTR)2; }
HGDIOBJ WINAPI GetCurrentObject(HDC Dc, UINT Type) { return (HGDIOBJ)(ULONG_PTR)3; }
int WINAPI GetObjectW(HANDLE Object, int Size, LPVOID Data) { memset(Data, 0, Size); return Size; }
BOOL WINAPI DPtoLP(HDC Dc, LPPOINT Points, int Count) { return TRUE; }
HFONT WINAPI CreateFontIndirectW(const LOGFONTW *Font) { return (HFONT)(ULONG_PTR)4; }
COLORREF WINAPI SetTextColor(HDC Dc, COLORREF Color) { return 0; }
int WINAPI SetBkMode(HDC Dc, int Mode) { return 0; }
BOOL WINAPI GdiFlush(VOID) { return TRUE; }
BOOL WINAPI TextOutW(HDC Dc, int X, int Y, LPCWSTR Text, int Length) { return TRUE; }
BOOL WINAPI TextOutA(HDC Dc, int X, int Y, LPCSTR Text, int Length) { return TRUE; }

BOOL WINAPI
GetTextMetricsW(HDC Dc, LPTEXTMETRICW Metrics)
{
    memset(Metrics, 0, sizeof(*Metrics));
    Metrics->tmHeight = 8;
    Metrics->tmPitchAndFamily = Raster ? 0 : TMPF_VECTOR | TMPF_TRUETYPE;
    return TRUE;
}

BOOL WINAPI
GetTextExtentPoint32W(HDC Dc, LPCWSTR Text, int Length, LPSIZE Extent)
{
    Extent->cx = Extent->cy = 8;
    return TRUE;
}

BOOL WINAPI
GetTextExtentPoint32A(HDC Dc, LPCSTR Text, int Length, LPSIZE Extent)
{
    return GetTextExtentPoint32W(Dc, NULL, Length, Extent);
}

HBITMAP WINAPI
CreateDIBSection(HDC Dc, const BITMAPINFO *Info, UINT Usage, VOID **Data, HANDLE Section, DWORD Offset)
{
    *Data = Bits;
    return (HBITMAP)(ULONG_PTR)5;
}

DWORD WINAPI
GetGlyphOutlineW(HDC Dc, UINT Glyph, UINT Format, LPGLYPHMETRICS Metrics, DWORD Size, LPVOID Buffer, const MAT2 *Matrix)
{
    struct { TTPOLYGONHEADER Header; TTPOLYCURVE Curve; POINTFX More; } Square = { 0 };

    memset(Metrics, 0, sizeof(*Metrics));
    Metrics->gmBlackBoxX = Metrics->gmBlackBoxY = Metrics->gmCellIncX = 8;
    if (!Outline)
        return 8 * sizeof(DWORD);
    Square.Header.cb = sizeof(Square);
    Square.Header.dwType = TT_POLYGON_TYPE;
    Square.Curve.wType = TT_PRIM_LINE;
    Square.Curve.cpfx = 2;
    Square.Curve.apfx[0].x.value = 512;
    Square.More.x.value = Square.More.y.value = 512;
    if (Buffer)
        memcpy(Buffer, &Square, sizeof(Square));
    return sizeof(Square);
}

DWORD WINAPI
GetGlyphOutlineA(HDC Dc, UINT Glyph, UINT Format, LPGLYPHMETRICS Metrics, DWORD Size, LPVOID Buffer, const MAT2 *Matrix)
{
    return GetGlyphOutlineW(Dc, Glyph, Format, Metrics, Size, Buffer, Matrix);
}

static VOID Record(VOID) { ++Recorded; WrongTable += OpenList == 0; }
static VOID Draw(VOID) { ++Drawn; WrongTable += OpenList != 0; }

static void GLAPIENTRY RecordBitmap(GLsizei W, GLsizei H, GLfloat X, GLfloat Y, GLfloat Dx, GLfloat Dy, const GLubyte *Data) { Record(); }
static void GLAPIENTRY RecordBegin(GLenum Mode) { Record(); }
static void GLAPIENTRY RecordEnd(void) { Record(); }
static void GLAPIENTRY RecordVertex3d(GLdouble X, GLdouble Y, GLdouble Z) { Record(); }
static void GLAPIENTRY RecordFrontFace(GLenum Mode) { Record(); }
static void GLAPIENTRY RecordTranslated(GLdouble X, GLdouble Y, GLdouble Z) { Record(); }
static void GLAPIENTRY RecordPixelStorei(GLenum Name, GLint Value) { Record(); }
static void GLAPIENTRY DrawBitmap(GLsizei W, GLsizei H, GLfloat X, GLfloat Y, GLfloat Dx, GLfloat Dy, const GLubyte *Data) { Draw(); }
static void GLAPIENTRY DrawBegin(GLenum Mode) { Draw(); }
static void GLAPIENTRY DrawEnd(void) { Draw(); }
static void GLAPIENTRY DrawVertex3d(GLdouble X, GLdouble Y, GLdouble Z) { Draw(); }
static void GLAPIENTRY DrawFrontFace(GLenum Mode) { Draw(); }
static void GLAPIENTRY DrawTranslated(GLdouble X, GLdouble Y, GLdouble Z) { Draw(); }
static void GLAPIENTRY DrawGetIntegerv(GLenum Name, GLint *Value) { *Value = Alignment; }

static void GLAPIENTRY
DrawPixelStorei(GLenum Name, GLint Value)
{
    WrongTable += OpenList != 0;
    Alignment = Value;
}

static void GLAPIENTRY
DrawNewList(GLuint List, GLenum Mode)
{
    WrongTable += OpenList != 0;
    OpenList = List;
    IntSetCurrentDispatchTable(&Recording);
}

static void GLAPIENTRY
RecordEndList(void)
{
    WrongTable += OpenList != FIRST_LIST + Lists;
    ++Lists;
    OpenList = 0;
    IntSetCurrentDispatchTable(&Drawing);
}

static void GLAPIENTRY RecordNewList(GLuint List, GLenum Mode) { ++WrongTable; OpenList = List; }
static void GLAPIENTRY DrawEndList(void) { ++WrongTable; ++Lists; OpenList = 0; }

static VOID
Reset(VOID)
{
    Lists = Recorded = Drawn = WrongTable = 0;
    OpenList = 0;
    Alignment = 1;
    IntSetCurrentDispatchTable(&Drawing);
}

static VOID
CheckLists(ULONG ExpectedLists, ULONG ExpectedRecorded)
{
    CHECK(Lists == ExpectedLists);
    CHECK(Recorded == ExpectedRecorded);
    CHECK(Drawn == 0);
    CHECK(WrongTable == 0);
    CHECK(OpenList == 0);
    CHECK(Alignment == 1);
    CHECK(IntGetCurrentDispatchTable() == &Drawing);
}

int
main(void)
{
    Drawing.GetIntegerv = DrawGetIntegerv;
    Drawing.PixelStorei = DrawPixelStorei;
    Drawing.NewList = DrawNewList;
    Drawing.EndList = DrawEndList;
    Drawing.Bitmap = DrawBitmap;
    Drawing.Begin = DrawBegin;
    Drawing.End = DrawEnd;
    Drawing.Vertex3d = DrawVertex3d;
    Drawing.FrontFace = DrawFrontFace;
    Drawing.Translated = DrawTranslated;
    Recording.GetIntegerv = DrawGetIntegerv;
    Recording.PixelStorei = RecordPixelStorei;
    Recording.NewList = RecordNewList;
    Recording.EndList = RecordEndList;
    Recording.Bitmap = RecordBitmap;
    Recording.Begin = RecordBegin;
    Recording.End = RecordEnd;
    Recording.Vertex3d = RecordVertex3d;
    Recording.FrontFace = RecordFrontFace;
    Recording.Translated = RecordTranslated;

    Reset();
    CHECK(wglUseFontBitmapsW(FONT_DC, L'A', 3, FIRST_LIST));
    CheckLists(3, 3);
    Reset();
    CHECK(wglUseFontBitmapsA(FONT_DC, 'A', 3, FIRST_LIST));
    CheckLists(3, 3);

    Raster = TRUE;
    Reset();
    CHECK(wglUseFontBitmapsW(FONT_DC, L'A', 2, FIRST_LIST));
    CheckLists(2, 2);
    Raster = FALSE;

    /* FrontFace, a loop of three corners between Begin and End, Translated */
    Outline = TRUE;
    Reset();
    CHECK(wglUseFontOutlinesW(FONT_DC, L'A', 2, FIRST_LIST, 0.0f, 0.0f, WGL_FONT_LINES, NULL));
    CheckLists(2, 2 * 7);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
