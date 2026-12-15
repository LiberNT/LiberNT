# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Refuse each allocation of the GDI path and font loading code in turn
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

HEADER = r'''
#pragma once
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define OUT
#define OPTIONAL
#define _In_
#define _Out_
#define _Inout_
#define _Success_(x)
#define CONST const
#define VOID void
#define FASTCALL
#define APIENTRY
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define NT_ASSERT(x) ((void)0)
#define DBG_DEFAULT_CHANNEL(x)
#define TRACE(...) ((void)0)
#define ERR(...) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define UNICODE_NULL 0
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory memcpy
#define NT_SUCCESS(s) ((s) >= 0)
#define _SEH2_TRY do
#define _SEH2_EXCEPT(x) while (0); if (0)
#define _SEH2_END
#define _SEH2_LEAVE break
#define _SEH2_YIELD(x) x
#define _SEH2_GetExceptionCode() 0
#define ProbeForWrite(p, l, a) ((void)0)
#define SetLastNtError(s) ((void)0)
typedef void *PVOID, *HANDLE, *HGDIOBJ, *HDC, *HRGN, *HPEN, *LPVOID;
typedef int32_t INT, BOOL, LONG, NTSTATUS, *PINT, KFLOATING_SAVE, FIX;
typedef uint32_t ULONG, DWORD, UINT, FLONG, MIX, COLORREF, *PULONG, *PDWORD;
typedef uint16_t USHORT, WORD;
typedef uint8_t BYTE, BOOLEAN, *LPBYTE;
typedef float FLOAT, FLOATL;
typedef uintptr_t SIZE_T;
typedef wchar_t WCHAR, *PWSTR;
typedef const wchar_t *LPCWSTR, *PCWSTR;
typedef struct { LONG x, y; } POINT, POINTL, *PPOINT, *PPOINTL, *LPPOINT;
typedef struct { LONG cx, cy; } SIZE;
typedef struct { LONG left, top, right, bottom; } RECT, RECTL;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { WORD fract; short value; } FIXED;
typedef struct { FIXED x, y; } POINTFX;
typedef struct { LONG v[4]; } RECTFX;
typedef struct { FLONG flags; ULONG count; POINTFX *pptfx; } PATHDATA;
typedef struct { FLONG fl; ULONG cCurves; } PATHOBJ;
typedef struct { int Unused; } CLIPOBJ;
typedef struct { FLOAT m[6]; } XFORM, XFORML, MATRIX, *PMATRIX;
typedef struct { PMATRIX m; } XFORMOBJ;
typedef struct { double d; } FLOATOBJ, *PFLOATOBJ;
typedef union { FLOAT f; DWORD l; } gxf_long;
typedef struct { HGDIOBJ hHmgr; int Refs, Valid; } BASEOBJECT, *POBJ;
typedef struct { BASEOBJECT BaseObject; } REGION, *PREGION;
typedef struct { ULONG flAttrs; BOOL Wide; } BRUSH, *PBRUSH;
typedef struct { int SurfObj; } SURFACE;
typedef struct { DWORD lopnStyle; POINT lopnWidth; COLORREF lopnColor; } LOGPEN;
typedef struct { DWORD elpPenStyle, elpWidth; UINT elpBrushStyle; COLORREF elpColor; } EXTLOGPEN, *LPEXTLOGPEN;
typedef struct { DWORD cb, dwType; POINTFX pfxStart; } TTPOLYGONHEADER;
typedef struct { WORD wType, cpfx; POINTFX apfx[1]; } TTPOLYCURVE;
typedef struct { FIXED eM11, eM12, eM21, eM22; } MAT2;
typedef struct { short gmCellIncX, gmCellIncY; } GLYPHMETRICS;
typedef struct { ULONG ulDirty_, flXform; INT iGraphicsMode, iMapMode, jFillMode, jROP2, dwLayout; COLORREF crBackgroundClr; HPEN hpen; POINTL ptlViewportOrg, ptlWindowOrg, ptlCurrent, ptfxCurrent; SIZE szlViewportExt, szlWindowExt; MATRIX mxWorldToPage; } DC_ATTR, *PDC_ATTR;
typedef struct { struct { HGDIOBJ hPath; ULONG flPath; PBRUSH pbrLine, pbrFill; SURFACE *pSurface; struct { FLOAT eMiterLimit; } laPath; } dclevel; PDC_ATTR pdcattr; POINTL ptlDCOrig, ptlFillOrigin; ULONG fs; CLIPOBJ co; struct { int BrushObject; } eboLine, eboFill; } DC, *PDC;
enum { PT_CLOSEFIGURE = 1, PT_LINETO = 2, PT_BEZIERTO = 4, PT_MOVETO = 6 };
enum { ALTERNATE = 1, WINDING, GM_COMPATIBLE = 1, GM_ADVANCED, MM_TEXT = 1, MWT_IDENTITY = 1, MWT_SET = 4, XF_LTOL = 0, AD_CLOCKWISE = 2, GdiTypeArcTo = -1, GdiTypeArc = 0, GdiTypeChord = 1, GdiTypePie = 2 };
enum { ERROR_INVALID_HANDLE = 6, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_OUTOFMEMORY = 14, ERROR_INVALID_PARAMETER = 87, ERROR_ARITHMETIC_OVERFLOW = 534, ERROR_CAN_NOT_COMPLETE = 1003 };
enum { DIRTY_FILL = 1, DIRTY_LINE = 2, DC_BRUSH_DIRTY = 4, DC_PEN_DIRTY = 8, DIRTY_STYLESTATE = 16, DIRTY_PTLCURRENT = 32, DIRTY_PTFXCURRENT = 64, DEVICE_TO_WORLD_INVALID = 128 };
enum { PS_ENDCAP_ROUND = 0, PS_ENDCAP_SQUARE = 0x100, PS_ENDCAP_FLAT = 0x200, PS_ENDCAP_MASK = 0xF00, PS_JOIN_ROUND = 0, PS_JOIN_BEVEL = 0x1000, PS_JOIN_MITER = 0x2000, PS_JOIN_MASK = 0xF000, PS_COSMETIC = 0, PS_GEOMETRIC = 0x10000, PS_TYPE_MASK = 0xF0000 };
enum { TT_POLYGON_TYPE = 24, TT_PRIM_LINE = 1, TT_PRIM_QSPLINE, TT_PRIM_CSPLINE, GGO_NATIVE = 2, GGO_GLYPH_INDEX = 0x80, ETO_GLYPH_INDEX = 0x10, ETO_PDY = 0x2000, GDI_ERROR = -1 };
enum { GDI_OBJECT_TYPE_PATH = 1, GDI_OBJECT_TYPE_PEN, GDI_OBJECT_TYPE_EXTPEN, GDIObjType_PATH_TYPE = 1, PagedPool = 1, TAG_PATH = 1, TAG_BEZIER, TAG_FONT, TAG_USTR, GDITAG_TEMP, GDITAG_RFONT, GDITAG_PFF, FL_ZERO_MEMORY = 1 };
enum { BR_IS_NULL = 1, BR_IS_SOLID = 2, DC_ACCUM_APP = 1, DC_ACCUM_WMGR = 2, DC_REDIRECTION = 4, LAYOUT_RTL = 1 };
#ifndef M_PI_4
#define M_PI 3.14159265358979323846
#define M_PI_2 1.57079632679489661923
#define M_PI_4 0.78539816339744830962
#endif
#include "path.h"

static const char *What = "";
static void Fail(const char *Why) { printf("  %s: %s\n", What, Why); fflush(stdout); _exit(1); }

/* Request number RefuseAt is refused, and every later one too if RefuseRest is set */
static int RefuseAt, RefuseRest, Requests, Refused, Counting;
static int Refuse(void) { if (!Counting) return 0; Requests++; if (!RefuseAt || (RefuseRest ? Requests < RefuseAt : Requests != RefuseAt)) return 0; Refused++; return 1; }

/* Each block ends at a page that nobody can touch, and nobody can touch it any more once it is freed */
#define PATTERN 0xA5
typedef struct { char *Pages; size_t Size, Used; int Tag; } BLOCK;
static BLOCK Blocks[20000];
static int Count, Live;
static PVOID ExAllocatePoolWithTag(int Pool, size_t n, int Tag)
{
    BLOCK *b = &Blocks[Count];
    size_t Page = getpagesize();
    if (Refuse()) return NULL;
    if (Count == 20000) Fail("asks for too many blocks");
    b->Used = (n + 7) & ~(size_t)7; b->Size = (b->Used + Page - 1) / Page * Page; if (!b->Size) b->Size = Page; b->Tag = Tag;
    b->Pages = mmap(NULL, b->Size + Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (b->Pages == MAP_FAILED) _exit(4);
    memset(b->Pages, PATTERN, b->Size);
    mprotect(b->Pages + b->Size, Page, PROT_NONE);
    Blocks[Count].Used = n; Count++; Live++;
    return b->Pages + b->Size - ((n + 7) & ~(size_t)7);
}
static void ExFreePoolWithTag(PVOID p, int Tag)
{
    int n;
    size_t i;
    for (n = Count - 1; n >= 0; n--) if (Blocks[n].Pages && (char *)p == Blocks[n].Pages + Blocks[n].Size - ((Blocks[n].Used + 7) & ~(size_t)7)) break;
    if (n < 0) Fail("frees something that is not allocated");
    if (Blocks[n].Tag != Tag) Fail("frees a block with the wrong tag");
    for (i = Blocks[n].Used; i & 7; i++) if (((uint8_t *)p)[i] != PATTERN) Fail("writes behind the end of a block");
    mprotect(Blocks[n].Pages, Blocks[n].Size, PROT_NONE); Blocks[n].Pages = NULL; Live--;
}
static void Fault(int s) { Fail("uses memory that is not its own"); }
#define EngAllocMem(f, n, t) EngAlloc(f, n, t)
static PVOID EngAlloc(int f, size_t n, int t) { PVOID p = ExAllocatePoolWithTag(PagedPool, n, t); if (p && (f & FL_ZERO_MEMORY)) memset(p, 0, n); return p; }
static void EngFreeMem(PVOID p) { int n; for (n = Count - 1; n >= 0; n--) if (Blocks[n].Pages && (char *)p == Blocks[n].Pages + Blocks[n].Size - ((Blocks[n].Used + 7) & ~(size_t)7)) break; if (n < 0) Fail("frees something that is not allocated"); ExFreePoolWithTag(p, Blocks[n].Tag); }

/* An object goes away with its last reference, once its handle is deleted */
static int LastError;
#define EngSetLastError(e) (LastError = (e))
static BASEOBJECT *Handles[4000];
static int HandleCount;
static PVOID GDIOBJ_AllocObjWithHandle(int Type, size_t n) { BASEOBJECT *o = ExAllocatePoolWithTag(PagedPool, n, TAG_FONT); if (!o) return NULL; memset(o, 0, n); if (HandleCount == 3999) Fail("makes too many objects"); Handles[++HandleCount] = o; o->hHmgr = (HGDIOBJ)(uintptr_t)HandleCount; o->Refs = o->Valid = 1; return o; }
static void GDIOBJ_vDereferenceObject(POBJ o) { if (o->Refs <= 0) Fail("unlocks an object that is not locked"); if (!--o->Refs && !o->Valid) ExFreePoolWithTag(o, TAG_FONT); }
#define GDIOBJ_vUnlockObject GDIOBJ_vDereferenceObject
static void GDIOBJ_vDeleteObject(POBJ o) { if (o->Valid) Handles[(uintptr_t)o->hHmgr] = NULL; o->Valid = 0; GDIOBJ_vDereferenceObject(o); }
static PVOID GDIOBJ_ShareLockObj(HGDIOBJ h, int Type) { BASEOBJECT *o = (uintptr_t)h <= (uintptr_t)HandleCount ? Handles[(uintptr_t)h] : NULL; if (o) o->Refs++; return o; }

/* What the code did, to compare it with a run in which nothing was refused */
static POINT Seen[60000];
static BYTE SeenFlags[60000];
static int SeenCount;
static void See(const POINT *p, const BYTE *f, int n) { int i; for (i = 0; i < n && SeenCount < 60000; i++) { Seen[SeenCount] = p[i]; SeenFlags[SeenCount++] = f ? f[i] : 0; } }

static DC_ATTR Attr;
static BRUSH Line, Fills;
static SURFACE Surface;
static DC TheDc;
static int DcLocks, FloatSaves;
static ULONG PenStyle = PS_GEOMETRIC | PS_ENDCAP_FLAT | PS_JOIN_BEVEL;
static PDC DC_LockDc(HDC h) { DcLocks++; return &TheDc; }
static void DC_UnlockDc(PDC d) { DcLocks--; }
#define DC_vPrepareDCsForBlit(d, a, b, c) ((void)Blits++)
#define DC_vFinishBlit(d, a) ((void)Blits--)
#define DC_vUpdateLineBrush(d) ((void)0)
#define DC_vUpdateFillBrush(d) ((void)0)
#define ASSERT_DC_PREPARED(d) ((void)0)
static int Blits;
#define IntUpdateBoundsRect(d, r) ((void)0)
#define IntFillPolygon(d, s, b, p, n, r, o) TRUE
#define IntEngBitBlt(...) TRUE
#define DC_pmxDeviceToWorld(d) (&(d)->pdcattr->mxWorldToPage)
#define DC_pszlViewportExt(d) (&(d)->pdcattr->szlViewportExt)
#define XFORMOBJ_vInit(x, y) ((x)->m = (y))
#define XFORMOBJ_bApplyXform(x, a, n, i, o) TRUE
#define IntLPtoDP(d, p, n) ((void)(p))
#define IntDPtoLP(d, p, n) ((void)(p))
#define CoordLPtoDP(d, p) ((void)(p))
#define INTERNAL_LPTODP(d, p, n) ((void)(p))
#define MatrixS2XForm(x, m) memcpy(x, m, sizeof(MATRIX))
#define XForm2MatrixS(m, x) memcpy(m, x, sizeof(MATRIX))
#define GreModifyWorldTransform(d, x, m) ((void)0)
#define IntGdiSetMapMode(d, m) ((d)->pdcattr->iMapMode = (m))
#define GDI_HANDLE_GET_TYPE(h) GDI_OBJECT_TYPE_EXTPEN
static INT GreGetObject(HPEN h, INT n, PVOID p) { EXTLOGPEN e = {0}; e.elpPenStyle = PenStyle; e.elpWidth = 6; if (p) memcpy(p, &e, sizeof(e)); return sizeof(e); }
#define IntIsEffectiveWidePen(b) ((b)->Wide)
/* The lines of a wide pen are a region, which needs memory and a DC that is not scaled */
static BOOL Scaled;
static BOOL IntWidePenLines(PDC d, PPOINT p, INT n, BOOL c) { if (Scaled || Refuse()) return FALSE; See(p, NULL, n); return TRUE; }
#define AddPenLinesBounds(d, n, p) ((void)0)
#define IntGdiLineMix(d) 0
#define TranslateCOLORREF(d, c) (c)
#define IntEngLineToEx(s, c, b, x1, y1, x2, y2, r, m, k, o) (See((POINT[2]){{x1, y1}, {x2, y2}}, NULL, 2), TRUE)
#define IntEngPolyline(s, c, b, p, n, m, k) (See(p, NULL, n), TRUE)
BOOL FASTCALL IntGdiPolyline(DC *dc, LPPOINT pt, int Count);
static BOOL IntGdiMoveToEx(PDC d, INT x, INT y, LPPOINT p) { d->pdcattr->ptlCurrent.x = x; d->pdcattr->ptlCurrent.y = y; return TRUE; }
VOID FASTCALL IntGetCurrentPositionEx(PDC d, LPPOINT p) { *p = d->pdcattr->ptlCurrent; }
static NTSTATUS KeSaveFloatingPointState(KFLOATING_SAVE *f) { if (Refuse()) return -1; FloatSaves++; return 0; }
#define KeRestoreFloatingPointState(f) ((void)FloatSaves--)
static FLOATOBJ gef1 = {1}, gef2 = {2};
#define FLOATOBJ_SetFloat(f, x) ((f)->d = (x))
#define FLOATOBJ_SetLong(f, x) ((f)->d = (x))
#define FLOATOBJ_GetFloat(f) ((FLOAT)(f)->d)
#define FLOATOBJ_Add(f, g) ((f)->d += (g)->d)
#define FLOATOBJ_Sub(f, g) ((f)->d -= (g)->d)
#define FLOATOBJ_Div(f, g) ((f)->d /= (g)->d)
#define FLOATOBJ_MulLong(f, x) ((f)->d *= (x))
#define FLOATOBJ_DivLong(f, x) ((f)->d /= (x))
#define FLOATOBJ_AddLong(f, x) ((f)->d += (x))
#define FLOATOBJ_bRoundToLong(f, p) (*(p) = (LONG)floor((f)->d + 0.5), TRUE)
#define RECTL_vSetRect(r, a, b, c, d) ((r)->left = (a), (r)->top = (b), (r)->right = (c), (r)->bottom = (d))
#define RECTL_vMakeWellOrdered(r) ((void)(r))
#define RECTL_lGetWidth(r) ((r)->right - (r)->left)
#define RECTL_lGetHeight(r) ((r)->bottom - (r)->top)
#define EngMulDiv(a, b, c) ((INT)((int64_t)(a) * (b) / (c)))
static DWORD ftGdiGetGlyphOutline(PDC d, WCHAR c, UINT f, GLYPHMETRICS *g, ULONG n, PVOID p, const MAT2 *m, BOOL b) { return GDI_ERROR; }
static PREGION REGION_AllocUserRgnWithHandle(int n) { return GDIOBJ_AllocObjWithHandle(0, sizeof(REGION)); }
static PREGION IntSysCreateRectpRgn(int a, int b, int c, int d) { return GDIOBJ_AllocObjWithHandle(0, sizeof(REGION)); }
static void REGION_Delete(PREGION r) { GDIOBJ_vDeleteObject(&r->BaseObject); }
#define REGION_UnlockRgn(r) GDIOBJ_vUnlockObject(&(r)->BaseObject)
static BOOL REGION_SetPolyPolygonRgn(PREGION r, const POINT *p, const ULONG *c, ULONG n, INT m) { ULONG i; if (Refuse()) return FALSE; for (i = 0; i < n; p += c[i++]) See(p, NULL, c[i]); return TRUE; }
BOOL IntGdiFillRgn(PDC d, PREGION r, PBRUSH b) { return TRUE; }
#define IntGdiExtSelectClipRgn(d, r, m) 1
#define ERROR 0
BOOL FASTCALL PATH_FillPathEx(PDC, PPATH, PBRUSH);
POINT *GDI_Bezier(const POINT *Points, INT count, INT *nPtsOut);
'''

FONT = r'''
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { const char *Buffer; } ANSI_STRING;
typedef struct { const char *family_name, *style_name; int num_glyphs; PVOID charmap; } *FT_Face;
typedef int FT_Error; typedef long FT_Long; typedef unsigned short FT_UShort; typedef unsigned long FT_ULong;
typedef struct { USHORT version, usWeightClass, fsSelection; FT_ULong ulCodePageRange1; } TT_OS2;
typedef struct { BYTE charset, italic; USHORT weight; } FT_WinFNT_HeaderRec;
typedef struct { FT_Face Face; int Refs; } SHARED_FACE, *PSHARED_FACE;
typedef struct { PSHARED_FACE SharedFace; LONG iUnique, OriginalWeight, RequestWeight; BYTE CharSet; BOOLEAN IsVertical, OriginalItalic, RequestItalic; PWSTR Filename; } FONTGDI;
typedef struct { LIST_ENTRY ListEntry; FONTGDI *Font; UNICODE_STRING FaceName, StyleName; BOOL NotEnum; } FONT_ENTRY, *PFONT_ENTRY;
typedef struct { LIST_ENTRY ListEntry; FONT_ENTRY *Entry; } FONT_ENTRY_MEM;
typedef struct { PUNICODE_STRING pFileName; DWORD Characteristics; UNICODE_STRING RegValueName; FONT_ENTRY_MEM *PrivateEntry; } GDI_LOAD_FONT, *PGDI_LOAD_FONT;
typedef struct { LIST_ENTRY PrivateFontListHead; } PROCESSINFO, *PPROCESSINFO;
enum { ANSI_CHARSET = 0, DEFAULT_CHARSET = 1, FW_DONTCARE = 0, FW_NORMAL = 400, FT_SFNT_OS2 = 1, MAXTCIINDEX = 32, FR_PRIVATE = 0x10, FR_NOT_ENUM = 0x20, FS_VERTICAL_MASK = 0x20000 };
static PROCESSINFO Process;
static LIST_ENTRY g_FontListHead;
static LONG g_FontInstanceId, g_FontMatchCount;
static TT_OS2 Os2 = {1, 400, 0, 0x20003};
#define IntLockFreeType() ((void)0)
#define IntUnLockFreeType() ((void)0)
#define IntLockProcessPrivateFonts(p) ((void)0)
#define IntUnLockProcessPrivateFonts(p) ((void)0)
#define PsGetCurrentProcessWin32Process() (&Process)
#define SharedFace_AddRef(f) ((void)(f)->Refs++)
#define SharedFace_Release(f, l) ((void)(f)->Refs--)
#define InterlockedIncrement(p) (++*(p))
#define FT_Get_Sfnt_Table(f, t) (&Os2)
#define FT_Get_WinFNT_Header(f, w) 1
#define pick_charmap(f, c) ((void)0)
#define IntCharSetFromCodePageRangeBit(b) ((BYTE)((b) + 100))
#define RtlInitAnsiString(a, s) ((a)->Buffer = (s))
#define RtlInitUnicodeString(u, s) memset(u, 0, sizeof(UNICODE_STRING))
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void RtlFreeUnicodeString(PUNICODE_STRING u) { if (u->Buffer) { ExFreePoolWithTag(u->Buffer, TAG_USTR); memset(u, 0, sizeof(*u)); } }
static NTSTATUS RtlAnsiStringToUnicodeString(PUNICODE_STRING u, const ANSI_STRING *a, BOOL b) { size_t i, n = strlen(a->Buffer); u->Length = n * 2; u->MaximumLength = n * 2 + 2; if (!(u->Buffer = ExAllocatePoolWithTag(PagedPool, n * 2 + 2, TAG_USTR))) return -1; for (i = 0; i <= n; i++) u->Buffer[i] = a->Buffer[i]; return 0; }
static NTSTATUS Append(PUNICODE_STRING u, const WCHAR *s, size_t n) { if (u->Length + n * 2 > u->MaximumLength) return -1; memmove((char *)u->Buffer + u->Length, s, n * 2); u->Length += n * 2; if (u->Length + 1 < u->MaximumLength) u->Buffer[u->Length / 2] = 0; return 0; }
static NTSTATUS RtlAppendUnicodeToString(PUNICODE_STRING u, const WCHAR *s) { size_t n = 0; while (s[n]) n++; return Append(u, s, n); }
static NTSTATUS RtlAppendUnicodeStringToString(PUNICODE_STRING u, const UNICODE_STRING *s) { return Append(u, s->Buffer, s->Length / 2); }
static NTSTATUS IntPrependVerticalMark(PUNICODE_STRING u) { return 0; }
'''

MAIN = r'''
#define HDC1 ((HDC)1)
enum { M = PT_MOVETO, L = PT_LINETO, C = PT_LINETO | PT_CLOSEFIGURE, B = PT_BEZIERTO };
static POINT Pts[2000];
static BYTE Types[2000];
static int N;
static void Add(int x, int y, int t) { Pts[N].x = x; Pts[N].y = y; Types[N++] = t; }
static void Make(void)
{
    int On = Counting;
    Counting = 0;
    if (!NtGdiBeginPath(HDC1) || !PATH_PolyDraw(&TheDc, Pts, Types, N) || !NtGdiEndPath(HDC1)) _exit(6);
    Counting = On;
}
static BOOL SeePath(BOOL Ret) { PPATH p; if (Ret) { p = PATH_LockPath(TheDc.dclevel.hPath); if (!p) Fail("says that there is a path, but there is none"); See(p->pPoints, p->pFlags, p->numEntriesUsed); PATH_UnlockPath(p); } return Ret; }

static void Curve(void) { N = 0; Add(0, 0, M); Add(0, 40, B); Add(60, 40, B); Add(60, 0, B); Add(90, 5, L); Add(200, 200, M); Add(230, 210, L); Add(240, 260, C); }
/* A curve of more than 150 lines */
static void LongCurve(void) { N = 0; Add(0, 0, M); Add(40000, 90000, B); Add(-30000, 90000, B); Add(10000, 0, B); Add(10000, 5000, L); }
static void Figures(void) { int i; N = 0; for (i = 0; i < 6; i++) { Add(i * 100, 0, M); Add(i * 100 + 40, 10, L); Add(i * 100 + 50, 60, L); Add(i * 100 + 5, 50, i & 1 ? C : L); } }

static BOOL Begin(void) { return NtGdiBeginPath(HDC1) && TheDc.dclevel.hPath; }
static BOOL BeginAgain(void) { Curve(); Make(); return NtGdiBeginPath(HDC1); }
static BOOL Flatten(void) { Curve(); Make(); return SeePath(NtGdiFlattenPath(HDC1)); }
static BOOL FlattenLong(void)
{
    int i;
    BOOL Ret;
    LongCurve(); Make(); Ret = SeePath(NtGdiFlattenPath(HDC1));
    if (Ret) for (i = 0; i < SeenCount; i++) if (Seen[i].x < -10000 || Seen[i].x > 20000 || Seen[i].y < 0 || Seen[i].y > 70000) Fail("loses points of a long curve");
    return Ret;
}
static BOOL Fill(void) { Curve(); Make(); return NtGdiFillPath(HDC1); }
static BOOL Stroke(void) { Curve(); Make(); return NtGdiStrokePath(HDC1); }
static BOOL StrokeAndFill(void) { Curve(); Make(); return NtGdiStrokeAndFillPath(HDC1); }
static BOOL StrokeWide(void) { Line.Wide = TRUE; Figures(); Make(); return NtGdiStrokePath(HDC1); }
static BOOL StrokeScaled(void) { Scaled = TRUE; return StrokeWide(); }
static BOOL StrokeAndFillScaled(void) { Scaled = Line.Wide = TRUE; Figures(); Make(); return NtGdiStrokeAndFillPath(HDC1); }
static BOOL StrokeCurve(void) { PPATH p; BOOL Ret; LongCurve(); Make(); p = PATH_LockPath(TheDc.dclevel.hPath); Ret = PATH_StrokePath(&TheDc, p); PATH_UnlockPath(p); return Ret; }
static BOOL Widen(void) { Figures(); Make(); return SeePath(NtGdiWidenPath(HDC1)); }
static BOOL WidenRound(void) { PenStyle = PS_GEOMETRIC | PS_ENDCAP_ROUND | PS_JOIN_ROUND; return Widen(); }
static BOOL WidenMiter(void) { PenStyle = PS_GEOMETRIC | PS_ENDCAP_SQUARE | PS_JOIN_MITER; TheDc.dclevel.laPath.eMiterLimit = 1; return Widen(); }
/* A closed figure of two points is widened to nothing, and the line before it fills the new path to its last entry */
static BOOL WidenTwoPoints(void) { N = 0; Add(0, 0, M); Add(40, 53, L); Add(80, 6, L); Add(120, 59, L); Add(160, 12, L); Add(10, 10, M); Add(90, 10, C); Make(); return SeePath(NtGdiWidenPath(HDC1)); }
static BOOL ToRegion(void) { Curve(); Make(); return NtGdiPathToRegion(HDC1) != NULL; }
static BOOL SelectClip(void) { Curve(); Make(); return NtGdiSelectClipPath(HDC1, 1); }
static DC Saved;
static BOOL Save(void) { BOOL Ret; HGDIOBJ Old; memset(&Saved, 0, sizeof(Saved)); Figures(); Make(); Ret = PATH_SavePath(&Saved, &TheDc); Old = TheDc.dclevel.hPath; TheDc.dclevel.hPath = Saved.dclevel.hPath; SeePath(Ret); TheDc.dclevel.hPath = Old; return Ret; }
static BOOL Restore(void) { BOOL Ret; memset(&Saved, 0, sizeof(Saved)); Figures(); Make(); Saved.dclevel = TheDc.dclevel; TheDc.dclevel.hPath = NULL; Ret = PATH_RestorePath(&TheDc, &Saved); return SeePath(Ret); }
static BOOL PolyPolyline(void) { DWORD Counts[2] = {12, 12}; BOOL Ret; Figures(); Counting = 0; if (!NtGdiBeginPath(HDC1)) _exit(6); Counting = 1; Ret = PATH_PolyPolyline(&TheDc, Pts, Counts, 2); return SeePath(Ret); }
static BOOL WideLine(void) { Scaled = Line.Wide = TRUE; return IntGdiLineTo(&TheDc, 50, 60); }
static BOOL WidePolyline(void) { Scaled = Line.Wide = TRUE; Figures(); return IntGdiPolyline(&TheDc, Pts, 4); }
/* The first three requests are for the path of the outline */
static BOOL Outline(BOOL Ret) { if (Ret && RefuseAt && RefuseAt <= 3) Fail("reports success without an outline"); return Ret; }
static BOOL WidePolygon(void) { Scaled = Line.Wide = TRUE; Figures(); return Outline(IntGdiPolygon(&TheDc, Pts, 4)); }
static BOOL WideRectangle(void) { Scaled = Line.Wide = TRUE; return Outline(IntRectangle(&TheDc, 10, 20, 90, 70)); }
/* Three long curves in one go, which need the memory for the points to grow more than once */
static BOOL Curves(void)
{
    int i;
    BOOL Ret;
    N = 0; Add(0, 0, M);
    for (i = 0; i < 3; i++) { Add(0, 90000, B); Add(-30000, 90000, B); Add(10000, 0, B); }
    Ret = IntGdiPolyBezier(&TheDc, Pts, N);
    if (Ret) for (i = 0; i < SeenCount; i++) if (Seen[i].x < -30000 || Seen[i].x > 20000 || Seen[i].y < 0 || Seen[i].y > 90000) Fail("loses points of a long curve");
    if (Ret && SeenCount <= 300) Fail("has too few points for this test");
    return Ret;
}
/* The program goes on drawing after a line that failed */
static BOOL Draw(void)
{
    static const BYTE Two[] = {M, L};
    static const int Lines = 15;
    int i;
    BOOL Ret = TRUE;
    POINT p[2] = {{0, 0}, {10, 10}};
    Counting = 0; if (!NtGdiBeginPath(HDC1)) _exit(6); PATH_PolyDraw(&TheDc, p, Two, 2); for (i = 2; i < Lines; i++) { p[0].x = i * 10; p[0].y = i * i; PATH_PolylineTo(&TheDc, p, 1); } Counting = 1;
    for (i = 0; i < 8; i++) { p[0].x = 500 + i * 50; p[0].y = 3; p[1].x = p[0].x + 20; p[1].y = 33; if (!PATH_PolyDraw(&TheDc, p, Two, 2)) Ret = FALSE; }
    NtGdiEndPath(HDC1);
    return Ret;
}
static BOOL DrawToRegion(void) { BOOL Ret = Draw(); return (NtGdiPathToRegion(HDC1) != NULL) && Ret; }
/* The figure in the middle has its first point, but there was no memory for its lines */
static BOOL PointToRegion(void)
{
    static const BYTE Two[] = {M, L};
    int i;
    BOOL Ret = TRUE;
    Counting = 0; if (!NtGdiBeginPath(HDC1)) _exit(6); Counting = 1;
    N = 0; for (i = 0; i < 20; i++) Add(i * 10, i * i, L);
    if (!PATH_PolyDraw(&TheDc, Pts, Two, 2)) Ret = FALSE;
    if (!PATH_PolyDraw(&TheDc, Pts + 2, Two, 1) || !PATH_PolylineTo(&TheDc, Pts, 20)) Ret = FALSE;
    if (!PATH_PolyDraw(&TheDc, Pts + 4, Two, 2)) Ret = FALSE;
    NtGdiEndPath(HDC1);
    return (NtGdiPathToRegion(HDC1) != NULL) && Ret;
}
static BOOL DrawToWide(void) { BOOL Ret = Draw(); return SeePath(NtGdiWidenPath(HDC1)) && Ret; }

static int HasName(PUNICODE_STRING u, const WCHAR *s) { size_t n = 0, i; while (s[n]) n++; for (i = 0; i + n <= u->Length / 2u; i++) if (!memcmp(u->Buffer + i, s, n * 2)) return 1; return 0; }
static int Entries(void) { int n = 0; PLIST_ENTRY e; for (e = g_FontListHead.Flink; e != &g_FontListHead; e = e->Flink) n++; return n; }
static BOOL Font(void)
{
    static const WCHAR *const Names[2] = {L"First", L"Second"};
    typeof(*(FT_Face)0) Faces[2] = {{"First", "Bold", 9, &Os2}, {"Second", NULL, 9, &Os2}};
    SHARED_FACE Shared[2] = {{&Faces[0], 1}, {&Faces[1], 1}};
    WCHAR FileBuffer[] = L"font.ttf";
    UNICODE_STRING File = {16, 18, FileBuffer};
    GDI_LOAD_FONT Load = {&File};
    BOOL Ret = TRUE;
    int i, Found, Before;
    InitializeListHead(&g_FontListHead);
    for (i = 0; i < 2; i++)
    {
        Before = Entries();
        Found = IntGdiLoadFontsFromMemory(&Load, &Shared[i], i, -1, FALSE);
        if (!Found) { Ret = FALSE; if (Entries() != Before) Fail("keeps a font that it could not load"); }
        else if (!HasName(&Load.RegValueName, Names[i])) Fail("loads a font without its name");
        if (Found != 2) Ret = FALSE;
    }
    See((POINT *)0, NULL, 0); SeenCount = Entries(); memset(Seen, 0, sizeof(*Seen) * SeenCount);
    RtlFreeUnicodeString(&Load.RegValueName);
    while (g_FontListHead.Flink != &g_FontListHead)
    {
        PFONT_ENTRY e = CONTAINING_RECORD(g_FontListHead.Flink, FONT_ENTRY, ListEntry);
        RemoveEntryList(&e->ListEntry); SharedFace_Release(e->Font->SharedFace, TRUE); RtlFreeUnicodeString(&e->FaceName); RtlFreeUnicodeString(&e->StyleName);
        ExFreePoolWithTag(e->Font->Filename, GDITAG_PFF); EngFreeMem(e->Font); ExFreePoolWithTag(e, TAG_FONT);
    }
    if (Shared[0].Refs != 1 || Shared[1].Refs != 1) Fail("holds a face for ever");
    return Ret;
}

/* Runs a routine, and checks that nothing is left over */
static BOOL Run(BOOL (*Test)(void))
{
    BOOL Ret;
    int n;
    memset(&Attr, 0, sizeof(Attr)); memset(&TheDc, 0, sizeof(TheDc)); memset(&Line, 0, sizeof(Line));
    Attr.iGraphicsMode = GM_ADVANCED; Attr.iMapMode = MM_TEXT; Attr.jFillMode = ALTERNATE; Attr.hpen = &Line;
    TheDc.pdcattr = &Attr; TheDc.dclevel.pbrLine = &Line; TheDc.dclevel.pbrFill = &Fills; Fills.flAttrs = BR_IS_NULL; Blits = 0; TheDc.dclevel.pSurface = &Surface; TheDc.dclevel.laPath.eMiterLimit = 10;
    Line.flAttrs = BR_IS_SOLID; PenStyle = PS_GEOMETRIC | PS_ENDCAP_FLAT | PS_JOIN_BEVEL;
    SeenCount = Requests = Refused = LastError = Scaled = 0;
    Counting = 1; Ret = Test(); Counting = 0;
    if (TheDc.dclevel.hPath && !PATH_Delete(TheDc.dclevel.hPath)) Fail("leaves a path in the DC that does not exist");
    if (Saved.dclevel.hPath && Saved.dclevel.hPath != TheDc.dclevel.hPath) PATH_Delete(Saved.dclevel.hPath);
    memset(&Saved, 0, sizeof(Saved));
    for (n = 1; n <= HandleCount; n++) if (Handles[n] && (Test == ToRegion || Test == DrawToRegion || Test == PointToRegion) && !Handles[n]->Refs) REGION_Delete((PVOID)GDIOBJ_ShareLockObj((HGDIOBJ)(uintptr_t)n, 0));
    if (DcLocks) Fail("leaves the DC locked");
    if (Blits) Fail("does not finish the blit");
    if (FloatSaves) Fail("does not restore the floating point state");
    if (Live) Fail("loses memory");
    return Ret;
}
static POINT First[60000];
static int Try(BOOL (*Test)(void), int Same)
{
    int At = RefuseAt, n;
    RefuseAt = 0; What = "nothing refused";
    if (!Run(Test)) Fail("fails");
    n = SeenCount; memcpy(First, Seen, n * sizeof(POINT));
    RefuseAt = At; What = RefuseRest ? "nothing left from some point on" : "one request refused";
    if (!At) return 0;
    if (Run(Test) ? Same && (n != SeenCount || memcmp(First, Seen, n * sizeof(POINT))) : !Refused) Fail("reports success, but its result is not complete");
    return Refused ? 0 : 5;
}

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child || (WIFEXITED(Result) && (WEXITSTATUS(Result) == 4 || WEXITSTATUS(Result) == 6)))
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *Name, BOOL (*Test)(void), int Same, int Least)
{
    int Bad = 0, Runs = 0, Result, Broken = 0;
    for (RefuseRest = 0; RefuseRest < 2 && !Broken; RefuseRest++)
    {
        for (RefuseAt = RefuseRest; RefuseAt < 500; RefuseAt++)
        {
            pid_t Child;
            fflush(stdout);
            Child = fork();
            if (!Child) { if (Bad) fclose(stdout); alarm(20); signal(SIGSEGV, Fault); signal(SIGBUS, Fault); Result = Try(Test, Same); fflush(stdout); _exit(Result); }
            Result = WaitForCase(Child);
            if (WIFEXITED(Result) && WEXITSTATUS(Result) == 5) break;
            Runs++;
            if (Result && !Bad++) printf("  first at request %d\n", RefuseAt);
            if ((Result && !RefuseAt) || WIFSIGNALED(Result)) { Broken = 1; break; }
        }
        if (RefuseAt == 500) { printf("  the requests cannot be counted\n"); Bad++; }
    }
    if (!Bad && Runs < 2 * Least + 1) { printf("  only %d runs\n", Runs); Bad++; }
    Cases++; if (Bad) Failures++;
    printf("%s %s: %d of %d runs fail\n", Bad ? "FAIL" : "ok  ", Name, Bad, Runs);
}
int main(void)
{
    Case("begin a path", Begin, 1, 3);
    Case("begin a path instead of an old one", BeginAgain, 1, 3);
    Case("flatten a path", Flatten, 1, 4);
    Case("flatten a long curve", FlattenLong, 1, 5);
    Case("fill a path", Fill, 1, 7);
    Case("stroke a path", Stroke, 0, 5);
    Case("stroke and fill a path", StrokeAndFill, 0, 8);
    Case("stroke a path with a wide pen", StrokeWide, 0, 12);
    Case("stroke a path with a wide pen, scaled", StrokeScaled, 0, 12);
    Case("stroke and fill a path with a wide pen, scaled", StrokeAndFillScaled, 0, 12);
    Case("stroke a long curve", StrokeCurve, 0, 4);
    Case("widen a path", Widen, 1, 20);
    Case("widen a path with round ends", WidenRound, 1, 20);
    Case("widen a path with square ends", WidenMiter, 1, 20);
    Case("widen a closed figure of two points", WidenTwoPoints, 1, 10);
    Case("make a region of a path", ToRegion, 1, 6);
    Case("clip to a path", SelectClip, 1, 6);
    Case("save a path", Save, 1, 3);
    Case("restore a path", Restore, 1, 3);
    Case("add lines to a path", PolyPolyline, 1, 2);
    Case("draw a line with a wide pen", WideLine, 0, 5);
    Case("draw lines with a wide pen", WidePolyline, 0, 5);
    Case("draw a polygon with a wide pen", WidePolygon, 0, 5);
    Case("draw a rectangle with a wide pen", WideRectangle, 0, 5);
    Case("draw three long curves", Curves, 1, 4);
    Case("make a region of a figure without lines", PointToRegion, 1, 5);
    Case("make a region after a line failed", DrawToRegion, 1, 5);
    Case("widen a path after a line failed", DrawToWide, 1, 8);
    Case("load two faces of a font", Font, 0, 12);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = (options.root / 'subsystems/win/win32k/gdi/ntgdi').resolve()


def function(name, head):
    text = (folder / name).read_text(errors='replace').replace('\r\n', '\n')
    return re.search(r'(?m)^(?:[\w ]+\n)*(?:[\w ]+ )?' + head + r'\(.*?^\}\n', text, re.S).group(0)


code = ['#include <win32k.h>', '#include "%s"' % (folder / 'path.c'), '#include "%s"' % (folder / 'bezier.c')]
code += [function('line.c', 'IntGdiLineTo'), function('line.c', 'IntGdiPolyline'), function('line.c', 'IntGdiPolyBezier'), function('fillshap.c', 'IntGdiPolygon'), function('fillshap.c', 'IntRectangle'), function('dcobjs.c', 'NtGdiSelectClipPath')]
code += [FONT, function('freetype.c', 'IntGdiLoadFontsFromMemory'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    (Path(temp) / 'win32k.h').write_text(HEADER)
    (Path(temp) / 'path.h').write_text((folder / 'path.h').read_text(errors='replace'))
    (Path(temp) / 'suppress.h').write_text('')
    (Path(temp) / 'debug.h').write_text('')
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fshort-wchar', '-fno-strict-aliasing', '-I', temp, '-o', str(binary), str(path), '-lm'], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
