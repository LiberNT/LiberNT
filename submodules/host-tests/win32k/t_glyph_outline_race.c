/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GetGlyphOutline describes and draws the glyph it loaded while other programs use the same font
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

typedef uint8_t BYTE;
typedef uint16_t WCHAR, WORD;
typedef int16_t SHORT;
typedef int32_t LONG, INT, BOOL;
typedef uint32_t ULONG, UINT, DWORD;
typedef void VOID, *PVOID, *HFONT;
typedef float FLOATOBJ;
typedef struct { LONG x, y; } POINT;
typedef struct { UINT gmBlackBoxX, gmBlackBoxY; POINT gmptGlyphOrigin; SHORT gmCellIncX, gmCellIncY; } GLYPHMETRICS, *LPGLYPHMETRICS;
typedef struct { WORD fract; SHORT value; } FIXED;
typedef struct { FIXED eM11, eM12, eM21, eM22; } MAT2;
typedef struct { LONG lfWidth, lfWeight, lfEscapement, lfOrientation; } LOGFONTW;
typedef struct { struct { LONG tmHeight, tmAveCharWidth; } otmTextMetrics; LONG otmDescent; } OUTLINETEXTMETRICW;
typedef struct { int unused; } MATRIX, *PMATRIX, XFORMOBJ;
typedef struct { float eM11; } XFORML;
typedef struct { FT_Face Face; } SHARED_FACE;
typedef struct { SHARED_FACE *SharedFace; LONG OriginalWeight, tmAscent, tmDescent; BOOL IsVertical; } FONTGDI, *PFONTGDI;
typedef struct { struct { struct { LOGFONTW elfLogFont; } elfEnumLogfontEx; } logfont; FONTGDI *Font; } TEXTOBJ, *PTEXTOBJ;
typedef struct { HFONT hlfntNew; MATRIX mxWorldToDevice; } DC_ATTR, *PDC_ATTR;
typedef struct { DC_ATTR *pdcattr; } DC, *PDC;

#define TRUE 1
#define FALSE 0
#define __LIBERNT__ 1
#define _In_
#define FASTCALL
#define APIENTRY
#define GDI_ERROR 0xFFFFFFFFU
#define FW_DONTCARE 0
#define ERROR_INVALID_HANDLE 6
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_GEN_FAILURE 31
#define GGO_METRICS 0
#define GGO_BITMAP 1
#define GGO_NATIVE 2
#define GGO_BEZIER 3
#define GGO_GRAY2_BITMAP 4
#define GGO_GRAY4_BITMAP 5
#define GGO_GRAY8_BITMAP 6
#define GGO_GLYPH_INDEX 0x80
#define GGO_UNHINTED 0x100
#define GDITAG_TEXT 0
#define PagedPool 0
#define EMUBOLD_NEEDED(original, request) FALSE
#define INT_TO_FIXED(x) ((x) << 16)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s: ", __LINE__, #e); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define ASSERT(e) CHECK(e, "assertion")

#define FLOATOBJ_SetFloat(o, v) (*(o) = (v))
#define FLOATOBJ_Set1(o) (*(o) = 1)
#define FLOATOBJ_SetLong(o, v) (*(o) = (float)(v))
#define FLOATOBJ_Mul(o, v) (*(o) *= *(v))
#define FLOATOBJ_MulLong(o, v) (*(o) *= (v))
#define FLOATOBJ_DivLong(o, v) (*(o) /= (v))
#define FLOATOBJ_AddLong(o, v) (*(o) += (v))
#define FLOATOBJ_GetLong(o) ((LONG)*(o))
#define FLOATOBJ_Equal1(o) (*(o) == 1)

#define XFORMOBJ_vInit(o, m) ((void)(o))
#define XFORMOBJ_iGetXform(o, f) ((f)->eM11 = 1)
#define ObjToGDI(o, t) (o)
#define DC_pmxWorldToDevice(dc) (&(dc)->pdcattr->mxWorldToDevice)

static unsigned Checks, Failures;
static BOOL LockHeld;
static struct FT_FaceRec_ Face;
static struct FT_GlyphSlotRec_ Slot;
static SHARED_FACE Shared = {&Face};
static FONTGDI Font = {&Shared, 400, 20, 5, FALSE};
static TEXTOBJ Text = {.Font = &Font};
static DC_ATTR Attributes;
static DC Dc = {&Attributes};
static FT_Library g_FreeTypeLibrary;
static BOOL OthersDraw;
static BOOL Allocated;

enum { MINE = 2, OTHER = 3 };
static const struct { INT Left, Top, Width, Height, Advance; } Glyphs[] = {[MINE] = {1, 9, 6, 8, 8}, [OTHER] = {-7, 17, 14, 19, 11}};
static FT_UInt Loaded;

static void Fill(FT_UInt Index)
{
    Loaded = Index;
    Slot.format = FT_GLYPH_FORMAT_OUTLINE;
    Slot.metrics.horiBearingX = Glyphs[Index].Left * 64;
    Slot.metrics.horiBearingY = Glyphs[Index].Top * 64;
    Slot.metrics.width = Glyphs[Index].Width * 64;
    Slot.metrics.height = Glyphs[Index].Height * 64;
    Slot.metrics.horiAdvance = Glyphs[Index].Advance * 64;
    Slot.linearHoriAdvance = Glyphs[Index].Advance << 16;
    Slot.outline.n_points = (short)Index;
}

static void IntLockFreeType(void)
{
    CHECK(!LockHeld, "the FreeType lock is taken twice");
    LockHeld = TRUE;
}

static void IntUnLockFreeType(void)
{
    CHECK(LockHeld, "the FreeType lock is released twice");
    LockHeld = FALSE;
    if (OthersDraw)
        Fill(OTHER);
}

#define ASSERT_FREETYPE_LOCK_NOT_HELD() ASSERT(!LockHeld)
#define ASSERT_FREETYPE_LOCK_HELD() ASSERT(LockHeld)

static VOID *ExAllocatePoolWithTag(int Type, size_t Size, int Tag) { Allocated = TRUE; return calloc(1, Size); }
static VOID ExFreePoolWithTag(VOID *Block, int Tag) { Allocated = FALSE; free(Block); }
static VOID EngSetLastError(ULONG Error) { }
static PTEXTOBJ RealizeFontInit(HFONT Handle) { return &Text; }
static VOID TEXTOBJ_UnlockText(PTEXTOBJ Object) { }
static INT IntGetFontOrientation(const LOGFONTW *Logfont) { return Logfont->lfOrientation; }
static VOID TextIntUpdateSize(PTEXTOBJ Object, PFONTGDI FontGDI, BOOL DoLock) { CHECK(LockHeld, "the size is set unlocked"); }
static VOID IntMatrixFromMx(FT_Matrix *Matrix, const MATRIX *Mx) { Matrix->xx = Matrix->yy = 0x10000; Matrix->xy = Matrix->yx = 0; }
static VOID IntEscapeMatrix(FT_Matrix *Matrix, LONG Orientation) { Matrix->xx = Matrix->yy = 0x10000; Matrix->xy = Matrix->yx = 0; }
static FT_UInt IntGetVerticalGlyph(SHARED_FACE *SharedFace, FT_UInt Index) { return Index; }
static BOOL IntIsUprightInVertical(WCHAR Char) { return FALSE; }
static FT_UInt get_glyph_index_flagged(FT_Face face, WCHAR Char, BOOL ByIndex) { return Char; }

static ULONG IntGetOutlineTextMetrics(PFONTGDI FontGDI, ULONG Size, OUTLINETEXTMETRICW *Metrics, BOOL Locked)
{
    CHECK(LockHeld == Locked, "the text metrics are read with the lock %s", LockHeld ? "held" : "free");
    if (Metrics)
    {
        Metrics->otmTextMetrics.tmHeight = 25;
        Metrics->otmTextMetrics.tmAveCharWidth = 8;
        Metrics->otmDescent = -5;
    }
    return sizeof(*Metrics);
}

static VOID IntGetMonoInkBox(FT_GlyphSlot Glyph, const FT_Matrix *Transform, INT *Left, INT *Right, INT *Top, INT *Bottom)
{
    CHECK(LockHeld && Loaded == MINE, "the ink of glyph %u is measured with the lock %s", Loaded, LockHeld ? "held" : "free");
}

static ULONG Outline(FT_Outline *Glyph, ULONG Size, BYTE *Buffer)
{
    CHECK(LockHeld && Loaded == MINE, "the outline of glyph %u is read with the lock %s", Loaded, LockHeld ? "held" : "free");
    if (Buffer)
        memset(Buffer, Glyph->n_points, min(Size, 16));
    return 16;
}
#define get_native_glyph_outline(o, n, b) Outline(o, n, b)
#define get_bezier_glyph_outline(o, n, b) Outline(o, n, b)

void FT_Set_Transform(FT_Face face, FT_Matrix *Matrix, FT_Vector *Delta) { CHECK(LockHeld, "the face is transformed unlocked"); }
void FT_Matrix_Multiply(const FT_Matrix *A, FT_Matrix *B) { }
void FT_Outline_Transform(const FT_Outline *Glyph, const FT_Matrix *Matrix) { CHECK(LockHeld && Loaded == MINE, "glyph %u is transformed", Loaded); }
void FT_Outline_Translate(const FT_Outline *Glyph, FT_Pos X, FT_Pos Y) { CHECK(LockHeld && Loaded == MINE, "glyph %u is moved", Loaded); }
void FT_Vector_Transform(FT_Vector *Vector, const FT_Matrix *Matrix) { }
FT_Fixed FT_Vector_Length(FT_Vector *Vector) { return 64; }
FT_Long FT_MulDiv(FT_Long A, FT_Long B, FT_Long C) { return A * B / C; }

FT_Error FT_Load_Glyph(FT_Face face, FT_UInt Index, FT_Int32 Flags)
{
    CHECK(LockHeld, "glyph %u is loaded unlocked", Index);
    Fill(Index);
    return 0;
}

FT_Error FT_Outline_Get_Bitmap(FT_Library Library, FT_Outline *Glyph, const FT_Bitmap *Bitmap)
{
    CHECK(LockHeld, "the glyph is drawn unlocked");
    for (unsigned Row = 0; Row < Bitmap->rows; Row++)
        memset(Bitmap->buffer + Row * Bitmap->pitch, Glyph->n_points * 40, Bitmap->width);
    return 0;
}

static const FT_Matrix identityMat = {1 << 16, 0, 0, 1 << 16};
static FT_Fixed FT_FixedFromFIXED(FIXED f) { return (FT_Fixed)((unsigned long)f.value << 16 | (unsigned long)f.fract); }

#include "glyph_outline_code.h"

static void Ask(const char *Name, UINT Format, LONG Width, ULONG Expected)
{
    BYTE Quiet[512], Shared[512];
    GLYPHMETRICS Before, After;
    ULONG Size, Result;

    memset(Quiet, 0xCC, sizeof(Quiet));
    memset(Shared, 0xCC, sizeof(Shared));
    memset(&Before, 0, sizeof(Before));
    memset(&After, 0, sizeof(After));
    Text.logfont.elfEnumLogfontEx.elfLogFont.lfWidth = Width;

    OthersDraw = FALSE;
    Size = ftGdiGetGlyphOutline(&Dc, MINE, Format, &Before, sizeof(Quiet), Quiet, NULL, FALSE);
    CHECK(Size == Expected, "%s: %u bytes", Name, Size);
    CHECK(!LockHeld && !Allocated, "%s: the lock or memory is kept", Name);

    OthersDraw = TRUE;
    Result = ftGdiGetGlyphOutline(&Dc, MINE, Format, &After, 0, NULL, NULL, FALSE);
    CHECK(Result == Size, "%s: the size is %u bytes while others draw, %u alone", Name, Result, Size);
    CHECK(!memcmp(&Before, &After, sizeof(Before)), "%s: box %ux%u at %d,%d advance %d while others draw, %ux%u at %d,%d advance %d alone", Name,
          After.gmBlackBoxX, After.gmBlackBoxY, After.gmptGlyphOrigin.x, After.gmptGlyphOrigin.y, After.gmCellIncX,
          Before.gmBlackBoxX, Before.gmBlackBoxY, Before.gmptGlyphOrigin.x, Before.gmptGlyphOrigin.y, Before.gmCellIncX);
    memset(&After, 0, sizeof(After));
    Result = ftGdiGetGlyphOutline(&Dc, MINE, Format, &After, sizeof(Shared), Shared, NULL, FALSE);
    CHECK(Result == Size, "%s: %u bytes are drawn while others draw, %u alone", Name, Result, Size);
    CHECK(!memcmp(&Before, &After, sizeof(Before)), "%s: the drawn glyph has another box", Name);
    CHECK(!memcmp(Quiet, Shared, sizeof(Quiet)), "%s: another picture is drawn", Name);
    CHECK(!LockHeld && !Allocated, "%s: the lock or memory is kept while others draw", Name);
}

int main(void)
{
    GLYPHMETRICS Metrics;
    BYTE Small[4];

    Face.glyph = &Slot;
    Face.face_flags = FT_FACE_FLAG_SCALABLE;
    for (LONG Width = 0; Width <= 12; Width += 12)
    {
        Ask("metrics", GGO_METRICS, Width, sizeof(GLYPHMETRICS));
        Ask("mono", GGO_BITMAP, Width, 32);
        Ask("gray 2", GGO_GRAY2_BITMAP, Width, 64);
        Ask("gray 4", GGO_GRAY4_BITMAP, Width, 64);
        Ask("gray 8", GGO_GRAY8_BITMAP, Width, 64);
        Ask("native", GGO_NATIVE, Width, 16);
        Ask("bezier", GGO_BEZIER, Width, 16);
    }
    for (UINT Format = GGO_BITMAP; Format <= GGO_GRAY8_BITMAP + 1; Format++)
    {
        CHECK(ftGdiGetGlyphOutline(&Dc, MINE, Format, &Metrics, sizeof(Small), Small, NULL, FALSE) == GDI_ERROR, "format %u fits four bytes", Format);
        CHECK(!LockHeld && !Allocated, "format %u: the lock or memory is kept after an error", Format);
    }
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
