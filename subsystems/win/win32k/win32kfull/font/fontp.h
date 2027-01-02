/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel environment of the font engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "../gdi/gdip.h"
#include "../userp.h"
#include <limits.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <stdlib.h>
#include <string.h>
#include <wine/rbtree.h>
#include "../../include/fontbackend.h"
#include "../../include/w32kumfd.h"
#include "../../include/w32kdwm.h"

#ifndef CP_ACP
#define CP_ACP 0
#define CP_OEMCP 1
#define CP_MACCP 2
#define CP_THREAD_ACP 3
#define CP_SYMBOL 42
#define CP_UTF7 65000
#define CP_UTF8 65001
#endif

#define W32K_FONT_TAG 'tnFW'

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#endif

#ifndef WINE_GGO_GRAY16_BITMAP
#define WINE_GGO_GRAY16_BITMAP 0x10
#define WINE_GGO_HRGB_BITMAP 0x11
#define WINE_GGO_HBGR_BITMAP 0x12
#define WINE_GGO_VRGB_BITMAP 0x13
#define WINE_GGO_VBGR_BITMAP 0x14
#endif

#define NTGDI_GETCHARWIDTH_INT 0x02
#define NTGDI_GETCHARWIDTH_INDICES 0x08
#define NTGDI_GETCHARABCWIDTHS_INT 0x01
#define NTGDI_GETCHARABCWIDTHS_INDICES 0x02
#define NTGDI_GETGLYPHOUTLINE_INDICES 0x80

struct font_realization_info
{
    DWORD size;
    DWORD flags;
    DWORD cache_num;
    DWORD instance_id;
    DWORD file_count;
    WORD face_index;
    WORD simulations;
};

struct char_width_info
{
    INT lsb;
    INT rsb;
    INT unk;
};

struct font_fileinfo
{
    FILETIME writetime;
    LARGE_INTEGER size;
    WCHAR path[1];
};

struct font_enum_entry
{
    DWORD type;
    ENUMLOGFONTEXW lf;
    NEWTEXTMETRICEXW tm;
};

typedef BOOL (*font_enum_proc)(const LOGFONTW *, const TEXTMETRICW *, DWORD, LPARAM);

struct font_gamma_ramp
{
    UINT gamma;
    BYTE encode[256];
    BYTE decode[256];
};

typedef struct gdi_physdev *PHYSDEV;
struct font_dc;

struct gdi_dc_funcs
{
    BOOL (*pEnumFonts)(PHYSDEV, LOGFONTW *, font_enum_proc, LPARAM);
    BOOL (*pFontIsLinked)(PHYSDEV);
    BOOL (*pGetCharABCWidths)(PHYSDEV, UINT, UINT, WCHAR *, ABC *);
    BOOL (*pGetCharABCWidthsI)(PHYSDEV, UINT, UINT, WORD *, ABC *);
    BOOL (*pGetCharWidth)(PHYSDEV, UINT, UINT, const WCHAR *, INT *);
    BOOL (*pGetCharWidthInfo)(PHYSDEV, void *);
    DWORD (*pGetFontData)(PHYSDEV, DWORD, DWORD, void *, DWORD);
    BOOL (*pGetFontRealizationInfo)(PHYSDEV, void *);
    DWORD (*pGetFontUnicodeRanges)(PHYSDEV, GLYPHSET *);
    DWORD (*pGetGlyphIndices)(PHYSDEV, const WCHAR *, INT, WORD *, DWORD);
    DWORD (*pGetGlyphOutline)(PHYSDEV, UINT, UINT, GLYPHMETRICS *, DWORD, void *, const MAT2 *);
    DWORD (*pGetKerningPairs)(PHYSDEV, DWORD, KERNINGPAIR *);
    UINT (*pGetOutlineTextMetrics)(PHYSDEV, UINT, OUTLINETEXTMETRICW *);
    UINT (*pGetTextCharsetInfo)(PHYSDEV, FONTSIGNATURE *, DWORD);
    BOOL (*pGetTextExtentExPoint)(PHYSDEV, const WCHAR *, INT, INT *);
    BOOL (*pGetTextExtentExPointI)(PHYSDEV, const WORD *, INT, INT *);
    INT (*pGetTextFace)(PHYSDEV, INT, WCHAR *);
    BOOL (*pGetTextMetrics)(PHYSDEV, TEXTMETRICW *);
    HFONT (*pSelectFont)(PHYSDEV, HFONT, UINT *);
};

struct gdi_physdev
{
    const struct gdi_dc_funcs *funcs;
    struct gdi_physdev *next;
    HDC hdc;
    struct font_dc *dc;
};

struct font_physdev
{
    struct gdi_physdev dev;
    struct gdi_font *font;
};

struct font_dc_attr
{
    UINT font_code_page;
    INT graphics_mode;
    INT char_extra;
    SIZE wnd_ext;
    SIZE vport_ext;
    COLORREF text_color;
    COLORREF background_color;
    UINT background_mode;
    UINT text_align;
    INT map_mode;
    DWORD layout;
    POINT cur_pos;
};

#define W32K_BREAK_SHIFT 4
#define W32K_BREAK_UNITS (1 << W32K_BREAK_SHIFT)
#define W32K_BREAK_LIMIT (1LL << (32 - W32K_BREAK_SHIFT))

typedef struct font_dc
{
    HDC hSelf;
    HFONT hFont;
    PW32K_DC Dc;
    W32K_DC_ATTR Attr;
    struct font_dc_attr attr_data;
    struct font_dc_attr *attr;
    XFORM xformWorld2Vport;
    XFORM xformVport2World;
    BOOL vport2WorldValid;
    /* The justification of one break in W32K_BREAK_UNITS of a pixel */
    INT breakExtra;
    BOOLEAN SelectsFont;
    UINT aa_flags;
    const struct font_gamma_ramp *font_gamma_ramp;
    struct gdi_physdev null_dev;
    struct font_physdev font_dev;
} DC;

#define GET_DC_PHYSDEV(dc, func) (&(dc)->font_dev.dev)
#define GET_NEXT_PHYSDEV(dev, func) ((dev)->next)

static inline DC *get_physdev_dc(PHYSDEV dev)
{
    return dev->dc;
}

DC *get_dc_ptr(HDC hdc);
DC *get_dc_ptr_quiet(HDC hdc);
void release_dc_ptr(DC *dc);
BOOL dp_to_lp(DC *dc, POINT *points, INT count);
void lp_to_dp(DC *dc, POINT *points, INT count);
BOOL W32kFontGetLogFont(HFONT Handle, LOGFONTW *LogFont);
VOID W32kFontInitDc(DC *Dc, PW32K_DC Object);
VOID W32kFontFinishDc(DC *Dc);

#define assert(x) ASSERT(x)
#define RtlSetLastWin32Error(e) W32kSetLastError(e)

VOID W32kFontInitCodePages(VOID);
NTSTATUS W32kFontNlsInitialize(VOID);
NTSTATUS W32kFontInitialize(VOID);
VOID NTAPI W32kFontSmoothingChanged(_In_ ULONG Smoothing, _In_ ULONG Type, _In_ ULONG Orientation, _In_ ULONG Contrast);
const UCHAR *W32kFontLinearRamp(VOID);
const UCHAR *W32kFontGammaCurve(VOID);
VOID W32kFontEnsureLoaded(VOID);

static inline INT muldiv(INT a, INT b, INT c)
{
    LONGLONG product;
    LONGLONG result;

    if (c == 0)
        return -1;
    if (c < 0)
    {
        a = -a;
        c = -c;
    }
    product = (LONGLONG)a * b;
    if (product >= 0)
        result = (product + c / 2) / c;
    else
        result = (product - c / 2) / c;
    if (result > MAXLONG || result < -MAXLONG)
        return -1;
    return (INT)result;
}

static inline INT GDI_ROUND(double val)
{
    return (int)floor(val + 0.5);
}

PVOID W32kFontAlloc(SIZE_T Size, BOOLEAN Zero);
PVOID W32kFontRealloc(PVOID Block, SIZE_T Size);
VOID W32kFontFree(PVOID Block);
WCHAR *W32kFontWcsdup(const WCHAR *String);
const char *W32kFontDebugW(const WCHAR *String, int Length);
const char *W32kFontDebugA(const char *String, int Length);

#define lstrlenW(s) ((INT)wcslen(s))
#define lstrcpyW(d, s) wcscpy((d), (s))
#define lstrcatW(d, s) wcscat((d), (s))
#define lstrcmpiW(a, b) _wcsicmp((a), (b))
#define wcsicmp(a, b) _wcsicmp((a), (b))
#define wcsnicmp(a, b, n) _wcsnicmp((a), (b), (n))
#define towupper(c) RtlUpcaseUnicodeChar(c)
#define towlower(c) RtlDowncaseUnicodeChar(c)

static inline WCHAR *lstrcpynW(WCHAR *dst, const WCHAR *src, INT count)
{
    INT index;

    if (count <= 0)
        return dst;
    for (index = 0; index < count - 1 && src[index] != 0; index++)
        dst[index] = src[index];
    dst[index] = 0;
    return dst;
}

static inline UINT asciiz_to_unicode(WCHAR *dst, const char *src)
{
    WCHAR *start = dst;

    while ((*dst++ = (UCHAR)*src++) != 0)
        ;
    return (UINT)(dst - start) * sizeof(WCHAR);
}

static inline BOOL W32kFontRectEmpty(const RECT *rect)
{
    return rect->left >= rect->right || rect->top >= rect->bottom;
}

#define IsRectEmpty(r) W32kFontRectEmpty(r)

static inline void order_rect(RECT *rect)
{
    INT tmp;

    if (rect->left > rect->right)
    {
        tmp = rect->left;
        rect->left = rect->right;
        rect->right = tmp;
    }
    if (rect->top > rect->bottom)
    {
        tmp = rect->top;
        rect->top = rect->bottom;
        rect->bottom = tmp;
    }
}

static inline BOOL intersect_rect(RECT *dst, const RECT *src1, const RECT *src2)
{
    dst->left = max(src1->left, src2->left);
    dst->top = max(src1->top, src2->top);
    dst->right = min(src1->right, src2->right);
    dst->bottom = min(src1->bottom, src2->bottom);
    return !IsRectEmpty(dst);
}

#define W32kFontLock(m) (KeEnterCriticalRegion(), (void)ExAcquireResourceExclusiveLite((m), TRUE))
#define W32kFontUnlock(m) (ExReleaseResourceLite(m), KeLeaveCriticalRegion())

#define TRACE(...) do { } while (0)
#define WARN(...) do { } while (0)
#define FIXME(...) do { } while (0)
#define ERR(...) DbgPrint("win32k font: " __VA_ARGS__)
#define TRACE_ON(x) FALSE
#define debugstr_w(s) W32kFontDebugW((s), -1)
#define debugstr_wn(s, n) W32kFontDebugW((s), (n))
#define debugstr_a(s) W32kFontDebugA((s), -1)
#define wine_dbgstr_w(s) W32kFontDebugW((s), -1)
#define wine_dbgstr_rect(r) ""
#define wine_dbgstr_point(p) ""
#define wine_dbgstr_longlong(v) ""

#define NtOpenKeyEx ZwOpenKeyEx
#define NtCreateKey ZwCreateKey
#define NtQueryValueKey ZwQueryValueKey
#define NtSetValueKey ZwSetValueKey
#define NtEnumerateValueKey ZwEnumerateValueKey
#define NtDeleteValueKey ZwDeleteValueKey
#define NtDeleteKey ZwDeleteKey
#define NtEnumerateKey ZwEnumerateKey
#define NtClose ZwClose
#define NtOpenFile ZwOpenFile
#define NtQueryDirectoryFile ZwQueryDirectoryFile
#define NtQueryFullAttributesFile ZwQueryFullAttributesFile

extern CPTABLEINFO ansi_cp;
extern CPTABLEINFO oem_cp;
CPTABLEINFO *get_cptable(WORD cp);
DWORD win32u_mbtowc(CPTABLEINFO *info, WCHAR *dst, DWORD dstlen, const char *src, DWORD srclen);
DWORD win32u_wctomb(CPTABLEINFO *info, char *dst, DWORD dstlen, const WCHAR *src, DWORD srclen);
DWORD win32u_wctomb_size(CPTABLEINFO *info, const WCHAR *src, DWORD srclen);
DWORD win32u_mbtowc_size(CPTABLEINFO *info, const char *src, DWORD srclen);
extern const struct font_backend_funcs W32kUmfdBackend;
NTSTATUS W32kUmfdInitialize(VOID);
BOOLEAN W32kUmfdIsHostRegistered(VOID);
VOID W32kUmfdThreadExit(_In_ PETHREAD Thread);
INT W32kUmfdAddMemoryFont(_In_reads_bytes_(Size) const VOID *Data, _In_ SIZE_T Size, _In_ UINT Flags,
                          _Out_ PULONG MemoryId);
struct _W32K_UMFD_CHAR;
BOOLEAN W32kUmfdGetCharMetricsOf(_Inout_ struct gdi_font *Font,
                                 _Inout_updates_(Count) struct _W32K_UMFD_CHAR *Chars, _In_ ULONG Count);
struct _W32K_UMFD_INDEX;
BOOLEAN W32kUmfdGetGlyphIndicesOf(_Inout_ struct gdi_font *Font,
                                  _Inout_updates_(Count) struct _W32K_UMFD_INDEX *Chars, _In_ ULONG Count);
VOID W32kUmfdRemoveMemoryFont(_In_ ULONG MemoryId);
BOOLEAN W32kMemoryFontOwned(_In_ ULONG MemoryId);
ULONG W32kProcessMemoryFont(_In_ HANDLE ProcessId);
INT W32kUmfdEscape(_In_ INT InputSize, _In_reads_bytes_opt_(InputSize) PCSTR Input, _In_ INT OutputSize,
                   _Out_writes_bytes_opt_(OutputSize) PSTR Output);
VOID W32kFontHostRegistered(VOID);

UINT GreGetTextCharsetInfo(HDC hdc, FONTSIGNATURE *fs, DWORD flags);
UINT GreGetPublicFontTableChangeCookie(void);
void GrePublicFontsChanged(void);
BOOLEAN W32kAddType1Font(_In_reads_(Size) const WCHAR *Paths, _In_ ULONG Size, _In_ DWORD Flags);
BOOLEAN W32kRemoveType1Font(_In_reads_(Size) const WCHAR *Paths, _In_ ULONG Size, _In_ DWORD Flags);
BOOL GreAnyLinkedFonts(void);
HGDIOBJ GreSelectFont(HDC hdc, HGDIOBJ handle);
BOOL GreEnumFonts(HDC hdc, ULONG type, ULONG win32_compat, ULONG face_name_len, const WCHAR *face_name,
                  ULONG charset, ULONG *count, void *buf);
BOOL GreSetTextJustification(HDC hdc, INT extra, INT breaks);
BOOL GreExtTextOutW(HDC hdc, INT x, INT y, UINT flags, const RECT *lprect, const WCHAR *str, UINT count,
                    const INT *lpDx, DWORD cp);
BOOL W32kFontTextBackground(DC *dc, const RECT *rect);
BOOL W32kFontTextLine(DC *dc, const POINT *points, UINT count);
BOOL W32kFontTextGlyphs(DC *dc, INT x, INT y, UINT flags, const RECT *rect, const WCHAR *str, UINT count,
                        const INT *dx);
INT GreGetTextFaceW(HDC hdc, INT count, WCHAR *name, BOOL alias_name);
BOOL GreGetTextExtentExW(HDC hdc, const WCHAR *str, INT count, INT max_ext, INT *nfit, INT *dxs, SIZE *size,
                         UINT flags);
BOOL GreGetTextMetricsW(HDC hdc, TEXTMETRICW *metrics, ULONG flags);
UINT GreGetOutlineTextMetricsInternalW(HDC hdc, UINT cbData, OUTLINETEXTMETRICW *lpOTM, ULONG opts);
BOOL GreGetCharWidthW(HDC hdc, UINT first, UINT last, WCHAR *chars, ULONG flags, void *buf);
BOOL GreGetCharABCWidthsW(HDC hdc, UINT first, UINT last, WCHAR *chars, ULONG flags, void *buffer);
DWORD GreGetGlyphOutline(HDC hdc, UINT ch, UINT format, GLYPHMETRICS *metrics, DWORD size, void *buffer,
                         const MAT2 *mat2, BOOL ignore_rotation);
DWORD GreGetKerningPairs(HDC hdc, DWORD count, KERNINGPAIR *kern_pair);
DWORD GreGetFontData(HDC hdc, DWORD table, DWORD offset, void *buffer, DWORD length);
DWORD GreGetFontGlyphCount(HDC hdc);
DWORD GreGetGlyphIndicesW(HDC hdc, const WCHAR *str, INT count, WORD *indices, DWORD flags);
ULONG GreMakeFontDir(DWORD embed, BYTE *buffer, UINT size, const WCHAR *path, UINT len);
INT GreAddFontResourceW(const WCHAR *str, ULONG size, ULONG files, DWORD flags, DWORD tid, void *dv);
HANDLE GreAddFontMemResourceEx(void *ptr, DWORD size, void *dv, ULONG dv_size, DWORD *count);
BOOL GreRemoveFontMemResourceEx(HANDLE handle);
BOOL GreRemoveFontResourceW(const WCHAR *str, ULONG size, ULONG files, DWORD flags, DWORD tid, void *dv);
DWORD GreGetFontUnicodeRanges(HDC hdc, GLYPHSET *lpgs);
BOOL GreFontIsLinked(HDC hdc);
BOOL GreGetRealizationInfo(HDC hdc, struct font_realization_info *info);
BOOL GreGetRasterizerCaps(RASTERIZER_STATUS *status, UINT size);
BOOL GreGetFontFileData(DWORD instance_id, DWORD file_index, UINT64 *offset, void *buff, SIZE_T buff_size);
BOOL GreGetFontFileInfo(DWORD instance_id, DWORD file_index, struct font_fileinfo *info, SIZE_T size,
                        SIZE_T *needed);
BOOL GreGetCharWidthInfo(HDC hdc, struct char_width_info *info);
BOOL GreGetFontResourceInfo(const WCHAR *file, UINT type, UINT size, void *buffer, UINT *needed);
UINT font_init(void);
void release_gdi_font(struct gdi_font *font);
ERESOURCE *W32kFontLockOf(VOID);
#define font_lock (*W32kFontLockOf())
