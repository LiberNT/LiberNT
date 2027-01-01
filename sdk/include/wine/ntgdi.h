/*
 * Copyright 2021 Jacek Caban for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifndef _NTGDI_
#define _NTGDI_

#include <wingdi.h>
#ifdef __LIBERNT__
#include <wine/winternl.h>
#else
#include <winternl.h>
#endif
#include <winspool.h>
#include <ddk/d3dkmthk.h>

#ifndef W32KAPI
# if defined(__LIBERNT__) && (defined(_GDI32_) || defined(_W32KCLIENT_))
#  define W32KAPI
# elif defined(_WIN32U_) || defined(WINE_UNIX_LIB)
#  define W32KAPI DECLSPEC_EXPORT
# else
#  define W32KAPI DECLSPEC_IMPORT
# endif
#endif

typedef struct _GDI_HANDLE_ENTRY
{
    UINT64 Object;
    union
    {
        struct
        {
            USHORT ProcessId;
            USHORT Lock : 1;
            USHORT Count : 15;
        };
        ULONG Value;
    } Owner;
    union
    {
        struct
        {
            UCHAR ExtType : 7;
            UCHAR StockFlag : 1;
            UCHAR Generation;
        };
        USHORT Unique;
    };
    UCHAR Type;
    UCHAR Flags;
    UINT64 UserPointer;
} GDI_HANDLE_ENTRY, *PGDI_HANDLE_ENTRY;

#define GDI_MAX_HANDLE_COUNT 0x10000

#define NTGDI_OBJ_DC              0x010000
#define NTGDI_OBJ_ENHMETADC       0x210000
#define NTGDI_OBJ_REGION          0x040000
#define NTGDI_OBJ_SURF            0x050000
#define NTGDI_OBJ_METAFILE        0x260000
#define NTGDI_OBJ_ENHMETAFILE     0x460000
#define NTGDI_OBJ_METADC          0x660000
#define NTGDI_OBJ_PAL             0x080000
#define NTGDI_OBJ_BITMAP          NTGDI_OBJ_SURF
#define NTGDI_OBJ_FONT            0x0a0000
#define NTGDI_OBJ_COLORSPACE      0x090000
#define NTGDI_OBJ_BRUSH           0x100000
#define NTGDI_OBJ_PEN             0x300000
#define NTGDI_OBJ_EXTPEN          0x500000

/* Wine extension, native uses NTGDI_OBJ_DC */
#define NTGDI_OBJ_MEMDC           0x410000

#define NTGDI_HANDLE_TYPE_SHIFT    16
#define NTGDI_HANDLE_TYPE_MASK     0x007f0000
#define NTGDI_HANDLE_STOCK_OBJECT  0x00800000

typedef struct _GDI_SHARED_MEMORY
{
    GDI_HANDLE_ENTRY Handles[GDI_MAX_HANDLE_COUNT];
} GDI_SHARED_MEMORY, *PGDI_SHARED_MEMORY;

enum
{
    NtGdiArc,
    NtGdiArcTo,
    NtGdiChord,
    NtGdiPie,
};

enum
{
    NtGdiPolyPolygon = 1,
    NtGdiPolyPolyline,
    NtGdiPolyBezier,
    NtGdiPolyBezierTo,
    NtGdiPolylineTo,
    NtGdiPolyPolygonRgn,
};

enum
{
    NtGdiDPtoLP,
    NtGdiLPtoDP,
    NtGdiLPtoFX,
};

enum
{
    NtGdiSetMapMode = 8,
    /* not compatible with Windows */
    NtGdiSetBkColor = 100,
    NtGdiSetBkMode,
    NtGdiSetTextColor,
    NtGdiSetDCBrushColor,
    NtGdiSetDCPenColor,
    NtGdiSetGraphicsMode,
    NtGdiSetROP2,
    NtGdiSetTextAlign,
};

/* NtGdiGetDCDword parameter, not compatible with Windows */
enum
{
    NtGdiGetArcDirection,
    NtGdiGetBkColor,
    NtGdiGetBkMode,
    NtGdiGetDCBrushColor,
    NtGdiGetDCPenColor,
    NtGdiGetGraphicsMode,
    NtGdiGetLayout,
    NtGdiGetPolyFillMode,
    NtGdiGetROP2,
    NtGdiGetTextColor,
    NtGdiIsMemDC,
    NtGdiHasOpenGL,
};

/* NtGdiGetDCPoint parameter, not compatible with Windows */
enum
{
    NtGdiGetBrushOrgEx,
    NtGdiGetCurrentPosition,
    NtGdiGetDCOrg,
    NtGdiGetViewportExt,
};

enum
{
    NtGdiAnimatePalette,
    NtGdiSetPaletteEntries,
    NtGdiGetPaletteEntries,
    NtGdiGetSystemPaletteEntries,
    NtGdiGetDIBColorTable,
    NtGdiSetDIBColorTable,
};

#define NTGDI_GETCHARWIDTH_INT      0x02
#define NTGDI_GETCHARWIDTH_INDICES  0x08

#define NTGDI_GETCHARABCWIDTHS_INT      0x01
#define NTGDI_GETCHARABCWIDTHS_INDICES  0x02

#define MWT_SET  4

/* structs not compatible with native Windows */
typedef struct _LOGCOLORSPACEEXW
{
    LOGCOLORSPACEW lcsColorSpace;
    DWORD          dwFlags;
} LOGCOLORSPACEEXW, *PLOGCOLORSPACEEXW;

#ifdef __WINESRC__

typedef struct DC_ATTR
{
    UINT      hdc;                 /* handle to self */
    LONG      disabled;            /* disabled flag, controlled by DCHF_(DISABLE|ENABLE)DC */
    int       save_level;
    COLORREF  background_color;
    COLORREF  brush_color;
    COLORREF  pen_color;
    COLORREF  text_color;
    POINT     cur_pos;
    INT       graphics_mode;
    INT       arc_direction;
    DWORD     layout;
    WORD      text_align;
    WORD      background_mode;
    WORD      poly_fill_mode;
    WORD      rop_mode;
    WORD      rel_abs_mode;
    WORD      stretch_blt_mode;
    INT       map_mode;
    INT       char_extra;
    DWORD     mapper_flags;        /* font mapper flags */
    RECT      vis_rect;            /* visible rectangle in screen coords */
    FLOAT     miter_limit;
    POINT     brush_org;           /* brush origin */
    POINT     wnd_org;             /* window origin */
    SIZE      wnd_ext;             /* window extent */
    POINT     vport_org;           /* viewport origin */
    SIZE      vport_ext;           /* viewport extent */
    SIZE      virtual_res;
    SIZE      virtual_size;
    UINT      font_code_page;
    RECTL     emf_bounds;
    UINT64    emf;                 /* client EMF record pointer */
    UINT64    abort_proc;          /* AbortProc for printing */
    UINT64    print;               /* client printer info pointer */
    UINT      color_space;         /* selected colour space handle */
    UINT      icm_mode;            /* ICM_ON, ICM_OFF or ICM_DONE_OUTSIDEDC */
} DC_ATTR;

struct font_enum_entry
{
    DWORD            type;
    ENUMLOGFONTEXW   lf;
    NEWTEXTMETRICEXW tm;
};

/* flag for NtGdiGetRandomRgn to respect LAYOUT_RTL */
#define NTGDI_RGN_MIRROR_RTL   0x80000000
/* internal flag to get region in monitor raw DPI */
#define NTGDI_RGN_MONITOR_DPI  0x40000000

#endif /* __WINESRC__ */

struct font_realization_info
{
    DWORD size;          /* could be 16 or 24 */
    DWORD flags;         /* 1 for bitmap fonts, 3 for scalable fonts */
    DWORD cache_num;     /* keeps incrementing */
    DWORD instance_id;   /* identifies a realized font instance */
    DWORD file_count;    /* number of files that make up this font */
    WORD  face_index;    /* face index in case of font collections */
    WORD  simulations;   /* 0 bit - bold simulation, 1 bit - oblique simulation */
};

struct char_width_info
{
    INT lsb;   /* minimum left side bearing */
    INT rsb;   /* minimum right side bearing */
    INT unk;   /* unknown */
};

struct font_fileinfo
{
    FILETIME writetime;
    LARGE_INTEGER size;
    WCHAR path[1];
};

#pragma pack(push,1)
struct fontdir
{
    WORD   num_of_resources;
    WORD   res_id;
    WORD   dfVersion;
    DWORD  dfSize;
    CHAR   dfCopyright[60];
    WORD   dfType;
    WORD   dfPoints;
    WORD   dfVertRes;
    WORD   dfHorizRes;
    WORD   dfAscent;
    WORD   dfInternalLeading;
    WORD   dfExternalLeading;
    BYTE   dfItalic;
    BYTE   dfUnderline;
    BYTE   dfStrikeOut;
    WORD   dfWeight;
    BYTE   dfCharSet;
    WORD   dfPixWidth;
    WORD   dfPixHeight;
    BYTE   dfPitchAndFamily;
    WORD   dfAvgWidth;
    WORD   dfMaxWidth;
    BYTE   dfFirstChar;
    BYTE   dfLastChar;
    BYTE   dfDefaultChar;
    BYTE   dfBreakChar;
    WORD   dfWidthBytes;
    DWORD  dfDevice;
    DWORD  dfFace;
    DWORD  dfReserved;
    CHAR   szDeviceName;
    CHAR   szFaceName[0x85];
};
C_ASSERT( sizeof(struct fontdir) == 251 );
#pragma pack(pop)


W32KAPI INT      WINAPI NtGdiAbortDoc( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiAbortPath( HDC hdc );
W32KAPI HANDLE   WINAPI NtGdiAddFontMemResourceEx( void *ptr, DWORD size, void *dv, ULONG dv_size,
                                                   DWORD *count );
W32KAPI INT      WINAPI NtGdiAddFontResourceW( const WCHAR *str, ULONG size, ULONG files, DWORD flags,
                                               DWORD tid, void *dv );
W32KAPI BOOL     WINAPI NtGdiAlphaBlend( HDC hdc_dst, int x_dst, int y_dst, int width_dst, int height_dst,
                                         HDC hdc_src, int x_src, int y_src, int width_src, int height_src,
                                         DWORD blend_function, HANDLE xform );
W32KAPI BOOL     WINAPI NtGdiAngleArc( HDC hdc, INT x, INT y, DWORD radius, DWORD start_angle,
                                       DWORD sweep_angle );
W32KAPI BOOL     WINAPI NtGdiArcInternal( UINT type, HDC hdc, INT left, INT top, INT right, INT bottom,
                                          INT xstart, INT ystart, INT xend, INT yend );
W32KAPI BOOL     WINAPI NtGdiBeginPath( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiBitBlt( HDC hdc_dst, INT x_dst, INT y_dst, INT width, INT height, HDC hdc_src,
                                     INT x_src, INT y_src, DWORD rop, DWORD bk_color, FLONG fl );
W32KAPI BOOL     WINAPI NtGdiCancelDC( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiCloseFigure( HDC hdc );
W32KAPI INT      WINAPI NtGdiCombineRgn( HRGN dest, HRGN src1, HRGN src2, INT mode );
W32KAPI BOOL     WINAPI NtGdiComputeXformCoefficients( HDC hdc );
W32KAPI HANDLE   WINAPI NtGdiCreateColorSpace( LOGCOLORSPACEEXW *logcs );
W32KAPI HBITMAP  WINAPI NtGdiCreateBitmap( INT width, INT height, UINT planes,
                                           UINT bpp, const void *bits );
W32KAPI HANDLE   WINAPI NtGdiCreateClientObj( ULONG type );
W32KAPI HBITMAP  WINAPI NtGdiCreateCompatibleBitmap( HDC hdc, INT width, INT height );
W32KAPI HDC      WINAPI NtGdiCreateCompatibleDC( HDC hdc );
W32KAPI HBRUSH   WINAPI NtGdiCreateDIBBrush( const void *data, UINT coloruse, UINT size,
                                             BOOL is_8x8, BOOL pen, const void *client );
W32KAPI HBITMAP  WINAPI NtGdiCreateDIBSection( HDC hdc, HANDLE section, DWORD offset, const BITMAPINFO *bmi,
                                               UINT usage, UINT header_size, ULONG flags,
                                               ULONG_PTR color_space, void **bits );
W32KAPI HBITMAP  WINAPI NtGdiCreateDIBitmapInternal( HDC hdc, INT width, INT height, DWORD init,
                                                     const void *bits, const BITMAPINFO *data,
                                                     UINT coloruse, UINT max_info, UINT max_bits,
                                                     ULONG flags, HANDLE xform );
W32KAPI HRGN     WINAPI NtGdiCreateEllipticRgn( INT left, INT top, INT right, INT bottom );
W32KAPI HPALETTE WINAPI NtGdiCreateHalftonePalette( HDC hdc );
W32KAPI HBRUSH   WINAPI NtGdiCreateHatchBrushInternal( INT style, COLORREF color, BOOL pen );
W32KAPI HDC      WINAPI NtGdiCreateMetafileDC( HDC hdc );
W32KAPI HPALETTE WINAPI NtGdiCreatePaletteInternal( const LOGPALETTE *palette, UINT count );
W32KAPI HBRUSH   WINAPI NtGdiCreatePatternBrushInternal( HBITMAP hbitmap, BOOL pen, BOOL is_8x8 );
W32KAPI HPEN     WINAPI NtGdiCreatePen( INT style, INT width, COLORREF color, HBRUSH brush );
W32KAPI HRGN     WINAPI NtGdiCreateRectRgn( INT left, INT top, INT right, INT bottom );
W32KAPI HRGN     WINAPI NtGdiCreateRoundRectRgn( INT left, INT top, INT right, INT bottom,
                                                 INT ellipse_width, INT ellipse_height );
W32KAPI HBRUSH   WINAPI NtGdiCreateSolidBrush( COLORREF color, HBRUSH brush );
W32KAPI BOOL     WINAPI NtGdiDeleteClientObj( HGDIOBJ obj );
W32KAPI BOOL     WINAPI NtGdiDeleteObjectApp( HGDIOBJ obj );
W32KAPI INT      WINAPI NtGdiDescribePixelFormat( HDC hdc, INT format, UINT size,
                                                  PIXELFORMATDESCRIPTOR *descr );
W32KAPI LONG     WINAPI NtGdiDoPalette( HGDIOBJ handle, WORD start, WORD count, void *entries,
                                        DWORD func, BOOL inbound );
W32KAPI BOOL     WINAPI NtGdiDrawStream( HDC hdc, ULONG in, void *pvin );
W32KAPI BOOL     WINAPI NtGdiDeleteColorSpace( HANDLE colorspace );
W32KAPI INT      WINAPI NtGdiDrawEscape( HDC hdc, INT escape, INT size, char *data );
W32KAPI BOOL     WINAPI NtGdiEllipse( HDC hdc, INT left, INT top, INT right, INT bottom );
W32KAPI INT      WINAPI NtGdiEndDoc( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiEndPath( HDC hdc );
W32KAPI INT      WINAPI NtGdiEndPage( HDC hdc );
W32KAPI ULONG    WINAPI NtGdiEnumObjects( HDC hdc, INT type, ULONG size, void *buffer );
W32KAPI BOOL     WINAPI NtGdiEnumFonts( HDC hdc, ULONG type, ULONG win32_compat, ULONG face_name_len,
                                        const WCHAR *face_name, ULONG charset, ULONG *count, void *buf );
W32KAPI BOOL     WINAPI NtGdiEqualRgn( HRGN hrgn1, HRGN hrgn2 );
W32KAPI INT      WINAPI NtGdiExcludeClipRect( HDC hdc, INT left, INT top, INT right, INT bottom );
W32KAPI HPEN     WINAPI NtGdiExtCreatePen( DWORD style, DWORD width, ULONG brush_style, ULONG color,
                                           ULONG_PTR client_hatch, ULONG_PTR hatch, DWORD style_count,
                                           const DWORD *style_bits, ULONG dib_size, BOOL old_style,
                                           HBRUSH brush );
W32KAPI INT      WINAPI NtGdiExtEscape( HDC hdc, WCHAR *driver, INT driver_id, INT escape, INT input_size,
                                        const char *input, INT output_size, char *output );
W32KAPI BOOL     WINAPI NtGdiExtFloodFill( HDC hdc, INT x, INT y, COLORREF color, UINT type );
W32KAPI BOOL     WINAPI NtGdiExtTextOutW( HDC hdc, INT x, INT y, UINT flags, const RECT *rect,
                                          const WCHAR *str, UINT count, const INT *dx, DWORD cp );
W32KAPI HRGN     WINAPI NtGdiExtCreateRegion( const XFORM *xform, DWORD count, const RGNDATA *data );
W32KAPI INT      WINAPI NtGdiExtGetObjectW( HGDIOBJ handle, INT count, void *buffer );
W32KAPI INT      WINAPI NtGdiExtSelectClipRgn( HDC hdc, HRGN region, INT mode );
W32KAPI BOOL     WINAPI NtGdiFillPath( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiFillRgn( HDC hdc, HRGN hrgn, HBRUSH hbrush );
W32KAPI BOOL     WINAPI NtGdiFlattenPath( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiFontIsLinked( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiFlush(void);
W32KAPI BOOL     WINAPI NtGdiFrameRgn( HDC hdc, HRGN hrgn, HBRUSH brush, INT width, INT height );
W32KAPI BOOL     WINAPI NtGdiGetAndSetDCDword( HDC hdc, UINT method, DWORD value, DWORD *result );
W32KAPI INT      WINAPI NtGdiGetAppClipBox( HDC hdc, RECT *rect );
W32KAPI LONG     WINAPI NtGdiGetBitmapBits( HBITMAP bitmap, LONG count, void *bits );
W32KAPI BOOL     WINAPI NtGdiGetBitmapDimension( HBITMAP bitmap, SIZE *size );
W32KAPI UINT     WINAPI NtGdiGetBoundsRect( HDC hdc, RECT *rect, UINT flags );
W32KAPI BOOL     WINAPI NtGdiGetCharABCWidthsW( HDC hdc, UINT first, UINT last, WCHAR *chars,
                                                ULONG flags, void *buffer );
W32KAPI BOOL     WINAPI NtGdiGetCharWidthW( HDC hdc, UINT first_char, UINT last_char, WCHAR *chars,
                                            ULONG flags, void *buffer );
W32KAPI BOOL     WINAPI NtGdiGetCharWidthInfo( HDC hdc, struct char_width_info *info );
W32KAPI BOOL     WINAPI NtGdiGetColorAdjustment( HDC hdc, COLORADJUSTMENT *ca );
W32KAPI BOOL     WINAPI NtGdiGetDCDword( HDC hdc, UINT method, DWORD *result );
W32KAPI HANDLE   WINAPI NtGdiGetDCObject( HDC hdc, UINT type );
W32KAPI BOOL     WINAPI NtGdiGetDCPoint( HDC hdc, UINT method, POINT *result );
W32KAPI INT      WINAPI NtGdiGetDIBitsInternal( HDC hdc, HBITMAP hbitmap, UINT startscan, UINT lines,
                                                void *bits, BITMAPINFO *info, UINT coloruse,
                                                UINT max_bits, UINT max_info );
W32KAPI INT      WINAPI NtGdiGetDeviceCaps( HDC hdc, INT cap );
W32KAPI BOOL     WINAPI NtGdiGetDeviceGammaRamp( HDC hdc, void *ptr );
W32KAPI DWORD    WINAPI NtGdiGetFontData( HDC hdc, DWORD table, DWORD offset, void *buffer, DWORD length );
W32KAPI BOOL     WINAPI NtGdiGetFontFileData( DWORD instance_id, DWORD file_index, UINT64 *offset,
                                              void *buff, SIZE_T buff_size );
W32KAPI BOOL     WINAPI NtGdiGetFontFileInfo( DWORD instance_id, DWORD file_index, struct font_fileinfo *info,
                                              SIZE_T size, SIZE_T *needed );
W32KAPI DWORD    WINAPI NtGdiGetFontUnicodeRanges( HDC hdc, GLYPHSET *lpgs );
W32KAPI DWORD    WINAPI NtGdiGetGlyphIndicesW( HDC hdc, const WCHAR *str, INT count,
                                               WORD *indices, DWORD flags );
W32KAPI DWORD    WINAPI NtGdiGetGlyphOutline( HDC hdc, UINT ch, UINT format, GLYPHMETRICS *metrics,
                                              DWORD size, void *buffer, const MAT2 *mat2,
                                              BOOL ignore_rotation );
W32KAPI DWORD    WINAPI NtGdiGetKerningPairs( HDC hdc, DWORD count, KERNINGPAIR *kern_pair );
W32KAPI BOOL     WINAPI NtGdiGetMiterLimit( HDC hdc, FLOAT *limit );
W32KAPI COLORREF WINAPI NtGdiGetNearestColor( HDC hdc, COLORREF color );
W32KAPI UINT     WINAPI NtGdiGetNearestPaletteIndex( HPALETTE hpalette, COLORREF color );
W32KAPI UINT     WINAPI NtGdiGetOutlineTextMetricsInternalW( HDC hdc, UINT cbData,
                                                             OUTLINETEXTMETRICW *otm, ULONG opts );
W32KAPI INT      WINAPI NtGdiGetPath( HDC hdc, POINT *points, BYTE *types, INT size );
W32KAPI COLORREF WINAPI NtGdiGetPixel( HDC hdc, INT x, INT y );
W32KAPI INT      WINAPI NtGdiGetRandomRgn( HDC hdc, HRGN region, INT code );
W32KAPI BOOL     WINAPI NtGdiGetRasterizerCaps( RASTERIZER_STATUS *status, UINT size );
W32KAPI BOOL     WINAPI NtGdiGetRealizationInfo( HDC hdc, struct font_realization_info *info );
W32KAPI DWORD    WINAPI NtGdiGetRegionData( HRGN hrgn, DWORD count, RGNDATA *data );
W32KAPI INT      WINAPI NtGdiGetRgnBox( HRGN hrgn, RECT *rect );
W32KAPI DWORD    WINAPI NtGdiGetSpoolMessage( void *ptr1, DWORD data2, void *ptr3, DWORD data4 );
W32KAPI UINT     WINAPI NtGdiGetSystemPaletteUse( HDC hdc );
W32KAPI UINT     WINAPI NtGdiGetTextCharsetInfo( HDC hdc, FONTSIGNATURE *fs, DWORD flags );
W32KAPI BOOL     WINAPI NtGdiGetTextExtentExW( HDC hdc, const WCHAR *str, INT count, INT max_ext,
                                               INT *nfit, INT *dxs, SIZE *size, UINT flags );
W32KAPI INT      WINAPI NtGdiGetTextFaceW( HDC hdc, INT count, WCHAR *name, BOOL alias_name );
W32KAPI BOOL     WINAPI NtGdiGetTextMetricsW( HDC hdc, TEXTMETRICW *metrics, ULONG flags );
W32KAPI BOOL     WINAPI NtGdiGetTransform( HDC hdc, DWORD which, XFORM *xform );
W32KAPI BOOL     WINAPI NtGdiGradientFill( HDC hdc, TRIVERTEX *vert_array, ULONG nvert,
                                           void *grad_array, ULONG ngrad, ULONG mode );
W32KAPI HFONT    WINAPI NtGdiHfontCreate( const void *logfont, ULONG unk2, ULONG unk3,
                                          ULONG unk4, void *data );
W32KAPI BOOL     WINAPI NtGdiIcmBrushInfo( HDC hdc, HBRUSH handle, BITMAPINFO *info, void *bits,
                                           ULONG *bits_size, UINT *usage, BOOL *unk, UINT mode );
W32KAPI DWORD    WINAPI NtGdiInitSpool(void);
W32KAPI INT      WINAPI NtGdiIntersectClipRect( HDC hdc, INT left, INT top, INT right, INT bottom );
W32KAPI BOOL     WINAPI NtGdiInvertRgn( HDC hdc, HRGN hrgn );
W32KAPI BOOL     WINAPI NtGdiLineTo( HDC hdc, INT x, INT y );
W32KAPI ULONG    WINAPI NtGdiMakeFontDir( DWORD embed, BYTE *buffer, UINT size, const WCHAR *path, UINT len );
W32KAPI BOOL     WINAPI NtGdiMaskBlt( HDC hdc, INT x_dst, INT y_dst, INT width_dst, INT height_dst,
                                      HDC hdc_src, INT x_src, INT y_src, HBITMAP mask,
                                      INT x_mask, INT y_mask, DWORD rop, DWORD bk_color );
W32KAPI BOOL     WINAPI NtGdiModifyWorldTransform( HDC hdc, const XFORM *xform, DWORD mode );
W32KAPI BOOL     WINAPI NtGdiMoveTo( HDC hdc, INT x, INT y, POINT *pt );
W32KAPI INT      WINAPI NtGdiOffsetClipRgn( HDC hdc, INT x, INT y );
W32KAPI INT      WINAPI NtGdiOffsetRgn( HRGN hrgn, INT x, INT y );
W32KAPI HDC      WINAPI NtGdiOpenDCW( UNICODE_STRING *device, const DEVMODEW *devmode,
                                      UNICODE_STRING *output, ULONG type, BOOL is_display,
                                      BOOL skip_redirection, HANDLE hspool, DRIVER_INFO_2W *driver_info,
                                      void *pdev );
W32KAPI BOOL     WINAPI NtGdiPatBlt( HDC hdc, INT left, INT top, INT width, INT height, DWORD rop );
W32KAPI HRGN     WINAPI NtGdiPathToRegion( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiPlgBlt( HDC hdc, const POINT *point, HDC hdc_src, INT x_src, INT y_src,
                                     INT width, INT height, HBITMAP mask, INT x_mask, INT y_mask,
                                     DWORD bk_color );
W32KAPI BOOL     WINAPI NtGdiPolyDraw(HDC hdc, const POINT *points, const BYTE *types, DWORD count );
W32KAPI ULONG    WINAPI NtGdiPolyPolyDraw( HDC hdc, const POINT *points, const ULONG *counts,
                                           DWORD count, UINT function );
W32KAPI BOOL     WINAPI NtGdiPtInRegion( HRGN hrgn, INT x, INT y );
W32KAPI BOOL     WINAPI NtGdiPtVisible( HDC hdc, INT x, INT y );
W32KAPI BOOL     WINAPI NtGdiRectInRegion( HRGN hrgn, const RECT *rect );
W32KAPI BOOL     WINAPI NtGdiRectVisible( HDC hdc, const RECT *rect );
W32KAPI BOOL     WINAPI NtGdiRectangle( HDC hdc, INT left, INT top, INT right, INT bottom );
W32KAPI BOOL     WINAPI NtGdiRemoveFontMemResourceEx( HANDLE handle );
W32KAPI BOOL     WINAPI NtGdiRemoveFontResourceW( const WCHAR *str, ULONG size, ULONG files,
                                                  DWORD flags, DWORD tid, void *dv );
W32KAPI BOOL     WINAPI NtGdiResetDC( HDC hdc, const DEVMODEW *devmode, BOOL *banding,
                                      DRIVER_INFO_2W *driver_info, void *dev );
W32KAPI BOOL     WINAPI NtGdiResizePalette( HPALETTE palette, UINT count );
W32KAPI BOOL     WINAPI NtGdiRestoreDC( HDC hdc, INT level );
W32KAPI BOOL     WINAPI NtGdiRoundRect( HDC hdc, INT left, INT top, INT right,
                                        INT bottom, INT ell_width, INT ell_height );
W32KAPI INT      WINAPI NtGdiSaveDC( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiScaleViewportExtEx( HDC hdc, INT x_num, INT x_denom,
                                                INT y_num, INT y_denom, SIZE *size );
W32KAPI BOOL     WINAPI NtGdiScaleWindowExtEx( HDC hdc, INT x_num, INT x_denom,
                                               INT y_num, INT y_denom, SIZE *size );
W32KAPI HGDIOBJ  WINAPI NtGdiSelectBitmap( HDC hdc, HGDIOBJ handle );
W32KAPI HGDIOBJ  WINAPI NtGdiSelectBrush( HDC hdc, HGDIOBJ handle );
W32KAPI BOOL     WINAPI NtGdiSelectClipPath( HDC hdc, INT mode );
W32KAPI HGDIOBJ  WINAPI NtGdiSelectFont( HDC hdc, HGDIOBJ handle );
W32KAPI HGDIOBJ  WINAPI NtGdiSelectPen( HDC hdc, HGDIOBJ handle );
W32KAPI LONG     WINAPI NtGdiSetBitmapBits( HBITMAP hbitmap, LONG count, const void *bits );
W32KAPI BOOL     WINAPI NtGdiSetBitmapDimension( HBITMAP hbitmap, INT x, INT y, SIZE *prev_size );
W32KAPI BOOL     WINAPI NtGdiSetBrushOrg( HDC hdc, INT x, INT y, POINT *prev_org );
W32KAPI UINT     WINAPI NtGdiSetBoundsRect( HDC hdc, const RECT *rect, UINT flags );
W32KAPI BOOL     WINAPI NtGdiSetColorAdjustment( HDC hdc, const COLORADJUSTMENT *ca );
W32KAPI BOOL     WINAPI NtGdiSetColorSpace( HDC hdc, HCOLORSPACE colorspace );
#ifndef ICM_SET_MODE
#define ICM_SET_MODE 1
#endif
W32KAPI BOOL     WINAPI NtGdiSetIcmMode( HDC hdc, ULONG command, ULONG mode );
W32KAPI BOOL     WINAPI NtGdiAnyLinkedFonts( void );
W32KAPI BOOL     WINAPI NtGdiCombineTransform( LPXFORM pxfDst, LPXFORM pxfSrc1, LPXFORM pxfSrc2 );
W32KAPI ULONG    WINAPI NtGdiDdQueryVisRgnUniqueness( void );
W32KAPI ULONG_PTR WINAPI NtGdiGetColorSpaceforBitmap( HBITMAP handle );
W32KAPI void *   WINAPI NtGdiGetDhpdev( HANDLE device );
W32KAPI UINT     WINAPI NtGdiGetPublicFontTableChangeCookie( void );
W32KAPI BOOL     WINAPI NtGdiGetTextExtent( HDC handle, LPWSTR string, INT count, LPSIZE size, UINT flags );
W32KAPI BOOL     WINAPI NtGdiMakeInfoDC( HDC hdc, BOOL bSet );
W32KAPI BOOL     WINAPI NtGdiMonoBitmap( HBITMAP handle );
W32KAPI DWORD    WINAPI NtGdiGetCharacterPlacementW( HDC hdc, WCHAR *str, INT count, INT max_extent, GCP_RESULTSW *results, DWORD flags );
W32KAPI BOOL     WINAPI NtGdiPolyTextOutW( HDC hdc, POLYTEXTW *texts, UINT count, DWORD codepage );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICacheHybridQueryValue( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetCachedHybridQueryValue( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDDisplayEnum( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDispMgrCreate( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDispMgrSourceOperation( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDispMgrTargetOperation( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetMemoryBudgetTarget( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetMemoryBudgetTarget( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetProcessSchedulingPriorityBand( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetProcessSchedulingPriorityBand( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetYieldPercentage( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetYieldPercentage( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetSharedResourceAdapterLuidFlipManager( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetSwapChainSurfacePhysicalAddress( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDINetDispGetNextChunkInfo( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDINetDispQueryMiracastDisplayDeviceStatus( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDINetDispQueryMiracastDisplayDeviceSupport( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDINetDispStartMiracastDisplayDevice( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDINetDispStopMiracastDisplayDevice( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenBundleObjectNtHandleFromName( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetProcessDeviceRemovalSupport( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetStereoEnabled( BOOL enabled );
W32KAPI HANDLE   WINAPI NtGdiCreateServerMetaFile( DWORD type, ULONG size, BYTE * data, DWORD mm, DWORD xext, DWORD yext );
W32KAPI ULONG    WINAPI NtGdiGetServerMetaFileBits( HANDLE handle, ULONG size, BYTE * data, DWORD * type, DWORD * mm, DWORD * xext, DWORD * yext );
W32KAPI NTSTATUS WINAPI NtGdiEnsureDpiDepDefaultGuiFontForPlateau( INT dpi );
W32KAPI NTSTATUS WINAPI NtGdiGetCurrentDpiInfo( HMONITOR monitor, void * info );
W32KAPI HANDLE   WINAPI NtGdiCreateColorTransform( HDC hdc, LOGCOLORSPACEW * cs, void * src, ULONG src_size, void * dst, ULONG dst_size, void * target, ULONG target_size );
W32KAPI BOOL     WINAPI NtGdiDeleteColorTransform( HDC hdc, HANDLE transform );
W32KAPI BOOL     WINAPI NtGdiCheckBitmapBits( HDC hdc, HANDLE transform, void * bits, ULONG format, DWORD width, DWORD height, DWORD stride, BYTE * results );
W32KAPI ULONG    WINAPI NtGdiColorCorrectPalette( HDC hdc, HPALETTE palette, ULONG first, ULONG count, PALETTEENTRY * entries, ULONG command );
W32KAPI LONG     WINAPI NtGdiGetDCDpiScaleValue( HDC hdc );
W32KAPI LONG     WINAPI NtGdiGetBitmapDpiScaleValue( HBITMAP bitmap );
W32KAPI HBITMAP  WINAPI NtGdiCreateSessionMappedDIBSection( HDC hdc, HANDLE section, DWORD offset, BITMAPINFO * info, DWORD usage, UINT header_size, ULONG flags, ULONG_PTR color_space );
W32KAPI HBITMAP  WINAPI NtGdiCreateBitmapFromDxSurface( HDC hdc, UINT width, UINT height, DWORD format, HANDLE surface );
W32KAPI HBITMAP  WINAPI NtGdiCreateBitmapFromDxSurface2( HDC hdc, UINT width, UINT height, DWORD format, DWORD subresource, BOOL nt_handle, HANDLE surface );
W32KAPI BOOL     WINAPI NtGdiBeginGdiRendering( HBITMAP bitmap, BOOL discard, void * device );
W32KAPI BOOL     WINAPI NtGdiEndGdiRendering( HBITMAP bitmap, BOOL discard, BOOL * removed, void * device );
W32KAPI BOOL     WINAPI NtGdiDwmCreatedBitmapRemotingOutput( void );
W32KAPI BOOL     WINAPI NtGdiGetUFI( HDC hdc, void * ufi, DESIGNVECTOR * dv, ULONG * dv_size, ULONG * checksum, ULONG * flags );
W32KAPI BOOL     WINAPI NtGdiGetEmbUFI( HDC hdc, void * ufi, DESIGNVECTOR * dv, ULONG * dv_size, ULONG * checksum, ULONG * flags, void ** embed_id );
W32KAPI INT      WINAPI NtGdiQueryFonts( void * ufis, ULONG count, LARGE_INTEGER * timestamp );
W32KAPI BOOL     WINAPI NtGdiForceUFIMapping( HDC hdc, void * ufi );
W32KAPI BOOL     WINAPI NtGdiGetUFIPathname( void * ufi, ULONG * chars, WCHAR * path, ULONG * files, ULONG flags, BOOL * mem_font, ULONG * view_size, void * view, BOOL * ttc, ULONG * ttc_index );
W32KAPI INT      WINAPI NtGdiGetLinkedUFIs( HDC hdc, void * ufis, INT count );
W32KAPI BOOL     WINAPI NtGdiSetLinkedUFIs( HDC hdc, void * ufis, ULONG count );
W32KAPI BOOL     WINAPI NtGdiGetFontResourceInfoInternalW( WCHAR * files, ULONG chars, ULONG count, UINT size, DWORD * written, void * buffer, DWORD type );
W32KAPI BOOL     WINAPI NtGdiGetETM( HDC hdc, void * etm );
W32KAPI BOOL     WINAPI NtGdiGetWidthTable( HDC hdc, ULONG special, const WCHAR * chars, ULONG count, USHORT * widths, void * width_data, ULONG * info );
W32KAPI UINT     WINAPI NtGdiGetStringBitmapW( HDC hdc, WCHAR * str, UINT count, UINT size, BYTE * bitmap );
W32KAPI BOOL     WINAPI NtGdiSetFontXform( HDC hdc, DWORD xscale, DWORD yscale );
W32KAPI BOOL     WINAPI NtGdiScaleRgn( HDC hdc, HRGN region );
W32KAPI BOOL     WINAPI NtGdiGetDeviceCapsAll( HDC hdc, void * caps );
W32KAPI BOOL     WINAPI NtGdiGetMonitorID( HDC hdc, DWORD size, WCHAR * id );
W32KAPI NTSTATUS WINAPI NtGdiFullscreenControl( ULONG command, void *input, DWORD input_length,
                                                void *output, ULONG *output_length );
W32KAPI BOOL     WINAPI NtGdiHLSurfGetInformation( HANDLE surface, ULONG info_class, void * info, ULONG * length );
W32KAPI BOOL     WINAPI NtGdiHLSurfSetInformation( HANDLE surface, ULONG info_class, void * info, ULONG length );
W32KAPI NTSTATUS WINAPI NtGdiDdCreateFullscreenSprite( HDC hdc, COLORREF key, HANDLE * sprite, HDC * sprite_dc );
W32KAPI NTSTATUS WINAPI NtGdiDdDestroyFullscreenSprite( HDC hdc, HANDLE sprite );
W32KAPI NTSTATUS WINAPI NtGdiDdNotifyFullscreenSpriteUpdate( HDC hdc, HANDLE sprite );
W32KAPI NTSTATUS WINAPI NtGdiGetPhysicalMonitorFromTarget( void *reserved1, void *reserved2, void *reserved3, void *reserved4 );
W32KAPI BOOL     WINAPI NtGdiBRUSHOBJ_DeleteRbrush( void * pbo, void * pboB );
W32KAPI HANDLE   WINAPI NtGdiBRUSHOBJ_hGetColorTransform( void * pbo );
W32KAPI void *   WINAPI NtGdiBRUSHOBJ_pvAllocRbrush( void * pbo, ULONG cj );
W32KAPI void *   WINAPI NtGdiBRUSHOBJ_pvGetRbrush( void * pbo );
W32KAPI ULONG    WINAPI NtGdiBRUSHOBJ_ulGetBrushColor( void * pbo );
W32KAPI BOOL     WINAPI NtGdiCLIPOBJ_bEnum( void * pco, ULONG cj, void * pul );
W32KAPI ULONG    WINAPI NtGdiCLIPOBJ_cEnumStart( void * pco, BOOL bAll, ULONG iType, ULONG iDirection, ULONG cLimit );
W32KAPI void *   WINAPI NtGdiCLIPOBJ_ppoGetPath( void * pco );
W32KAPI BOOL     WINAPI NtGdiEngAlphaBlend( void * psoDest, void * psoSrc, void * pco, void * pxlo, void * prclDest, void * prclSrc, void * pBlendObj );
W32KAPI BOOL     WINAPI NtGdiEngAssociateSurface( HANDLE hsurf, HANDLE hdev, ULONG flHooks );
W32KAPI BOOL     WINAPI NtGdiEngBitBlt( void * psoDst, void * psoSrc, void * psoMask, void * pco, void * pxlo, void * prclDst, void * pptlSrc, void * pptlMask, void * pbo, void * pptlBrush, ULONG rop4 );
W32KAPI BOOL     WINAPI NtGdiEngCheckAbort( void * pso );
W32KAPI void *   WINAPI NtGdiEngComputeGlyphSet( INT nCodePage, INT nFirstChar, INT cChars );
W32KAPI BOOL     WINAPI NtGdiEngCopyBits( void * psoDst, void * psoSrc, void * pco, void * pxlo, void * prclDst, void * pptlSrc );
W32KAPI HANDLE   WINAPI NtGdiEngCreateBitmap( SIZEL sizl, LONG lWidth, ULONG iFormat, ULONG fl, void * pvBits );
W32KAPI void *   WINAPI NtGdiEngCreateClip( void );
W32KAPI HANDLE   WINAPI NtGdiEngCreateDeviceBitmap( HANDLE dhsurf, SIZEL sizl, ULONG iFormatCompat );
W32KAPI HANDLE   WINAPI NtGdiEngCreateDeviceSurface( HANDLE dhsurf, SIZEL sizl, ULONG iFormatCompat );
W32KAPI HANDLE   WINAPI NtGdiEngCreatePalette( ULONG iMode, ULONG cColors, void * pulColors, ULONG flRed, ULONG flGreen, ULONG flBlue );
W32KAPI NTSTATUS WINAPI NtGdiEngDeleteClip( void * pco );
W32KAPI BOOL     WINAPI NtGdiEngDeletePalette( HANDLE hPal );
W32KAPI NTSTATUS WINAPI NtGdiEngDeletePath( void * ppo );
W32KAPI BOOL     WINAPI NtGdiEngDeleteSurface( HANDLE hsurf );
W32KAPI BOOL     WINAPI NtGdiEngEraseSurface( void * pso, void * prcl, ULONG iColor );
W32KAPI BOOL     WINAPI NtGdiEngFillPath( void * pso, void * ppo, void * pco, void * pbo, void * pptlBrushOrg, ULONG mix, ULONG flOptions );
W32KAPI BOOL     WINAPI NtGdiEngGradientFill( void * psoDest, void * pco, void * pxlo, void * pVertex, ULONG nVertex, void * pMesh, ULONG nMesh, void * prclExtents, void * pptlDitherOrg, ULONG ulMode );
W32KAPI BOOL     WINAPI NtGdiEngLineTo( void * pso, void * pco, void * pbo, LONG x1, LONG y1, LONG x2, LONG y2, void * prclBounds, ULONG mix );
W32KAPI void *   WINAPI NtGdiEngLockSurface( HANDLE hsurf );
W32KAPI BOOL     WINAPI NtGdiEngMarkBandingSurface( HANDLE hsurf );
W32KAPI BOOL     WINAPI NtGdiEngPaint( void * pso, void * pco, void * pbo, void * pptlBrushOrg, ULONG mix );
W32KAPI BOOL     WINAPI NtGdiEngPlgBlt( void * psoTrg, void * psoSrc, void * psoMsk, void * pco, void * pxlo, void * pca, void * pptlBrushOrg, void * pptfxDest, void * prclSrc, void * pptlMask, ULONG iMode );
W32KAPI BOOL     WINAPI NtGdiEngStretchBlt( void * psoDest, void * psoSrc, void * psoMask, void * pco, void * pxlo, void * pca, void * pptlHTOrg, void * prclDest, void * prclSrc, void * pptlMask, ULONG iMode );
W32KAPI BOOL     WINAPI NtGdiEngStretchBltROP( void * psoTrg, void * psoSrc, void * psoMask, void * pco, void * pxlo, void * pca, void * pptlBrushOrg, void * prclTrg, void * prclSrc, void * pptlMask, ULONG iMode, void * pbo, ULONG rop4 );
W32KAPI BOOL     WINAPI NtGdiEngStrokeAndFillPath( void * pso, void * ppo, void * pco, void * pxo, void * pboStroke, void * plineattrs, void * pboFill, void * pptlBrushOrg, ULONG mix, ULONG flOptions );
W32KAPI BOOL     WINAPI NtGdiEngStrokePath( void * pso, void * ppo, void * pco, void * pxo, void * pbo, void * pptlBrushOrg, void * plineattrs, ULONG mix );
W32KAPI BOOL     WINAPI NtGdiEngTextOut( void * pso, void * pstro, void * pfo, void * pco, void * prclExtra, void * prclOpaque, void * pboFore, void * pboOpaque, void * pptlOrg, ULONG mix );
W32KAPI BOOL     WINAPI NtGdiEngTransparentBlt( void * psoDst, void * psoSrc, void * pco, void * pxlo, void * prclDst, void * prclSrc, ULONG iTransColor, ULONG ulReserved );
W32KAPI NTSTATUS WINAPI NtGdiEngUnlockSurface( void * pso );
W32KAPI ULONG    WINAPI NtGdiFONTOBJ_cGetAllGlyphHandles( void * pfo, void * phg );
W32KAPI ULONG    WINAPI NtGdiFONTOBJ_cGetGlyphs( void * pfo, ULONG iMode, ULONG cGlyph, void * phg, void * ppvGlyph );
W32KAPI void *   WINAPI NtGdiFONTOBJ_pQueryGlyphAttrs( void * pfo, ULONG iMode );
W32KAPI void *   WINAPI NtGdiFONTOBJ_pfdg( void * pfo );
W32KAPI void *   WINAPI NtGdiFONTOBJ_pifi( void * pfo );
W32KAPI void *   WINAPI NtGdiFONTOBJ_pvTrueTypeFontFile( void * pfo, void * pcjFile );
W32KAPI void *   WINAPI NtGdiFONTOBJ_pxoGetXform( void * pfo );
W32KAPI NTSTATUS WINAPI NtGdiFONTOBJ_vGetInfo( void * pfo, ULONG cjSize, void * pfi );
W32KAPI LONG     WINAPI NtGdiHT_Get8BPPFormatPalette( void * pPaletteEntry, USHORT RedGamma, USHORT GreenGamma, USHORT BlueGamma );
W32KAPI LONG     WINAPI NtGdiHT_Get8BPPMaskPalette( void * pPaletteEntry, BOOL Use8BPPMaskPal, BYTE CMYMask, USHORT RedGamma, USHORT GreenGamma, USHORT BlueGamma );
W32KAPI BOOL     WINAPI NtGdiPATHOBJ_bEnum( void * ppo, void * ppd );
W32KAPI BOOL     WINAPI NtGdiPATHOBJ_bEnumClipLines( void * ppo, ULONG cb, void * pcl );
W32KAPI NTSTATUS WINAPI NtGdiPATHOBJ_vEnumStart( void * ppo );
W32KAPI NTSTATUS WINAPI NtGdiPATHOBJ_vEnumStartClipLines( void * ppo, void * pco, void * pso, void * pla );
W32KAPI NTSTATUS WINAPI NtGdiPATHOBJ_vGetBounds( void * ppo, void * prectfx );
W32KAPI BOOL     WINAPI NtGdiSTROBJ_bEnum( void * pstro, void * pc, void * ppgpos );
W32KAPI BOOL     WINAPI NtGdiSTROBJ_bEnumPositionsOnly( void * pstro, void * pc, void * ppgpos );
W32KAPI BOOL     WINAPI NtGdiSTROBJ_bGetAdvanceWidths( void * pstro, ULONG iFirst, ULONG c, void * pptqD );
W32KAPI DWORD    WINAPI NtGdiSTROBJ_dwGetCodePage( void * pstro );
W32KAPI NTSTATUS WINAPI NtGdiSTROBJ_vEnumStart( void * pstro );
W32KAPI BOOL     WINAPI NtGdiXFORMOBJ_bApplyXform( void * pxo, ULONG iMode, ULONG cPoints, void * pvIn, void * pvOut );
W32KAPI ULONG    WINAPI NtGdiXFORMOBJ_iGetXform( void * pxo, void * pxform );
W32KAPI ULONG    WINAPI NtGdiXLATEOBJ_cGetPalette( void * pxlo, ULONG iPal, ULONG cPal, void * pPal );
W32KAPI HANDLE   WINAPI NtGdiXLATEOBJ_hGetColorTransform( void * pxlo );
W32KAPI ULONG    WINAPI NtGdiXLATEOBJ_iXlate( void * pxlo, ULONG iColor );
W32KAPI DWORD    WINAPI NtGdiGetGlyphIndicesWInternal( HDC hdc, WCHAR * str, INT count, WORD * indices, DWORD mode, BOOL subset );
W32KAPI ULONG    WINAPI NtGdiSetFontEnumeration( ULONG type );
W32KAPI ULONG    WINAPI NtGdiQueryFontAssocInfo( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiEnableEudc( BOOL enable );
W32KAPI BOOL     WINAPI NtGdiEudcLoadUnloadLink( const WCHAR * face, UINT face_len, const WCHAR * path, UINT path_len, INT priority, INT type, BOOL load );
W32KAPI ULONG    WINAPI NtGdiGetEudcTimeStampEx( WCHAR * face, ULONG face_len, BOOL system );
W32KAPI ULONG    WINAPI NtGdiGetEmbedFonts( void );
W32KAPI BOOL     WINAPI NtGdiAddEmbFontToDC( HDC hdc, void ** id );
W32KAPI BOOL     WINAPI NtGdiChangeGhostFont( void ** id, BOOL load );
W32KAPI BOOL     WINAPI NtGdiUnmapMemFont( void * view );
W32KAPI BOOL     WINAPI NtGdiRemoveMergeFont( HDC hdc, void * ufi );
W32KAPI BOOL     WINAPI NtGdiAddRemoteMMInstanceToDC( HDC hdc, void * ddv, ULONG size );
W32KAPI BOOL     WINAPI NtGdiAddRemoteFontToDC( HDC hdc, void * buffer, ULONG size, void * ufi );
W32KAPI NTSTATUS WINAPI NtGdiAddInitialFonts( void );
W32KAPI NTSTATUS WINAPI NtGdiGetProcessSessionFonts( HANDLE process, HANDLE * files, DWORD * count, WCHAR * paths, DWORD * size );
W32KAPI ULONG_PTR WINAPI NtGdiInit2( void );
W32KAPI BOOL     WINAPI NtGdiDisableUMPDSandboxing( void );
W32KAPI NTSTATUS WINAPI NtGdiSetUMPDSandboxState( BOOL enabled );
W32KAPI NTSTATUS WINAPI NtGdiGetStats( HANDLE process, INT index, INT pid_type, void * results, UINT size );
W32KAPI BOOL     WINAPI NtGdiDoBanding( HDC hdc, BOOL start, POINTL * origin, SIZE * size );
W32KAPI ULONG    WINAPI NtGdiGetPerBandInfo( HDC hdc, void * info );
W32KAPI BOOL     WINAPI NtGdiUnloadPrinterDriver( WCHAR * name, ULONG size );
W32KAPI BOOL     WINAPI NtGdiSetPUMPDOBJ( HANDLE umpd, BOOL store, HANDLE * out, BOOL * wow64 );
W32KAPI BOOL     WINAPI NtGdiUMPDEngFreeUserMem( void ** mem );
W32KAPI NTSTATUS WINAPI NtGdiGetNumberOfPhysicalMonitors( UNICODE_STRING * name, DWORD * count );
W32KAPI NTSTATUS WINAPI NtGdiGetPhysicalMonitors( UNICODE_STRING * name, DWORD size, DWORD * count, HANDLE * handles );
W32KAPI NTSTATUS WINAPI NtGdiDestroyPhysicalMonitor( HANDLE monitor );
W32KAPI NTSTATUS WINAPI NtGdiGetPhysicalMonitorDescription( HANDLE monitor, DWORD chars, WCHAR * description );
W32KAPI NTSTATUS WINAPI NtGdiDDCCIGetVCPFeature( HANDLE monitor, DWORD code, void * type, DWORD * current, DWORD * maximum );
W32KAPI NTSTATUS WINAPI NtGdiDDCCISetVCPFeature( HANDLE monitor, DWORD code, DWORD value );
W32KAPI NTSTATUS WINAPI NtGdiDDCCISaveCurrentSettings( HANDLE monitor );
W32KAPI NTSTATUS WINAPI NtGdiDDCCIGetCapabilitiesStringLength( HANDLE monitor, DWORD * length );
W32KAPI NTSTATUS WINAPI NtGdiDDCCIGetCapabilitiesString( HANDLE monitor, char * str, DWORD length );
W32KAPI NTSTATUS WINAPI NtGdiDDCCIGetTimingReport( HANDLE monitor, void * report );
W32KAPI NTSTATUS WINAPI NtGdiCreateOPMProtectedOutputs( UNICODE_STRING * name, ULONG semantics, DWORD size, DWORD * count, HANDLE * handles );
W32KAPI NTSTATUS WINAPI NtGdiCreateOPMProtectedOutput( void * luid, ULONG target, ULONG semantics, HANDLE * handle );
W32KAPI NTSTATUS WINAPI NtGdiGetSuggestedOPMProtectedOutputArraySize( UNICODE_STRING * name, DWORD * size );
W32KAPI NTSTATUS WINAPI NtGdiDestroyOPMProtectedOutput( HANDLE output );
W32KAPI NTSTATUS WINAPI NtGdiGetOPMInformation( HANDLE output, void * params, void * info );
W32KAPI NTSTATUS WINAPI NtGdiGetCOPPCompatibleOPMInformation( HANDLE output, void * params, void * info );
W32KAPI NTSTATUS WINAPI NtGdiConfigureOPMProtectedOutput( HANDLE output, void * params, ULONG size, void * additional );
W32KAPI NTSTATUS WINAPI NtGdiGetOPMRandomNumber( HANDLE output, void * random );
W32KAPI NTSTATUS WINAPI NtGdiSetOPMSigningKeyAndSequenceNumbers( HANDLE output, void * params );
W32KAPI NTSTATUS WINAPI NtGdiGetCertificate( UNICODE_STRING * name, ULONG type, BYTE * cert, ULONG size );
W32KAPI NTSTATUS WINAPI NtGdiGetCertificateSize( UNICODE_STRING * name, ULONG type, ULONG * size );
W32KAPI NTSTATUS WINAPI NtGdiGetCertificateByHandle( HANDLE output, ULONG type, BYTE * cert, ULONG size );
W32KAPI NTSTATUS WINAPI NtGdiGetCertificateSizeByHandle( HANDLE output, ULONG type, ULONG * size );
W32KAPI HBITMAP  WINAPI NtGdiSetBitmapAttributes( HBITMAP hbm, DWORD flags );
W32KAPI HBITMAP  WINAPI NtGdiClearBitmapAttributes( HBITMAP hbm, DWORD flags );
W32KAPI HBRUSH   WINAPI NtGdiSetBrushAttributes( HBRUSH hbr, DWORD flags );
W32KAPI HBRUSH   WINAPI NtGdiClearBrushAttributes( HBRUSH hbr, DWORD flags );
W32KAPI BOOL     WINAPI NtGdiMakeObjectXferable( HANDLE handle, DWORD pid );
W32KAPI BOOL     WINAPI NtGdiMakeObjectUnXferable( HANDLE handle );
W32KAPI BOOL     WINAPI NtGdiSetSizeDevice( HDC hdc, INT cx, INT cy );
W32KAPI LONG     WINAPI NtGdiMirrorWindowOrg( HDC hdc );
W32KAPI LONG     WINAPI NtGdiConvertMetafileRect( HDC hdc, RECTL * rect );
W32KAPI BOOL     WINAPI NtGdiScaleValues( HDC hdc, LONG * values, UINT count );
W32KAPI BOOL     WINAPI NtGdiUpdateTransform( HDC handle );
W32KAPI BOOL     WINAPI NtGdiWaitForTextReady( void );
W32KAPI INT      WINAPI NtGdiSetDIBitsToDeviceInternal( HDC hdc, INT x_dst, INT y_dst, DWORD cx,
                                                        DWORD cy, INT x_src, INT y_src, UINT startscan,
                                                        UINT lines, const void *bits, const BITMAPINFO *bmi,
                                                        UINT coloruse, UINT max_bits, UINT max_info,
                                                        BOOL xform_coords, HANDLE xform );
W32KAPI BOOL     WINAPI NtGdiSetDeviceGammaRamp( HDC hdc, void *ptr );
W32KAPI DWORD    WINAPI NtGdiSetLayout( HDC hdc, LONG wox, DWORD layout );
W32KAPI BOOL     WINAPI NtGdiSetMagicColors( HDC hdc, DWORD magic, ULONG index );
W32KAPI INT      WINAPI NtGdiSetMetaRgn( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiSetMiterLimit( HDC hdc, DWORD limit, FLOAT *prev_limit );
W32KAPI COLORREF WINAPI NtGdiSetPixel( HDC hdc, INT x, INT y, COLORREF color );
W32KAPI BOOL     WINAPI NtGdiSetPixelFormat( HDC hdc, INT format );
W32KAPI BOOL     WINAPI NtGdiSetRectRgn( HRGN hrgn, INT left, INT top, INT right, INT bottom );
W32KAPI UINT     WINAPI NtGdiSetSystemPaletteUse( HDC hdc, UINT use );
W32KAPI BOOL     WINAPI NtGdiSetTextJustification( HDC hdc, INT extra, INT breaks );
W32KAPI BOOL     WINAPI NtGdiSetVirtualResolution( HDC hdc, DWORD horz_res, DWORD vert_res,
                                                   DWORD horz_size, DWORD vert_size );
W32KAPI INT      WINAPI NtGdiStartDoc( HDC hdc, const DOCINFOW *doc, BOOL *banding, INT job );
W32KAPI INT      WINAPI NtGdiStartPage( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiStretchBlt( HDC hdc, INT x_dst, INT y_dst, INT width_dst, INT height_dst,
                                         HDC hdc_src, INT x_src, INT y_src, INT width_src, INT height_src,
                                         DWORD rop, COLORREF bk_color );
W32KAPI INT      WINAPI NtGdiStretchDIBitsInternal( HDC hdc, INT x_dst, INT y_dst, INT width_dst,
                                                    INT height_dst, INT x_src, INT y_src, INT width_src,
                                                    INT height_src, const void *bits, const BITMAPINFO *bmi,
                                                    UINT coloruse, DWORD rop, UINT max_info, UINT max_bits,
                                                    HANDLE xform );
W32KAPI BOOL     WINAPI NtGdiStrokeAndFillPath( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiStrokePath( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiSwapBuffers( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiTransparentBlt( HDC hdc, int x_dst, int y_dst, int width_dst, int height_dst,
                                             HDC hdc_src, int x_src, int y_src, int width_src, int height_src,
                                             UINT color );
W32KAPI BOOL     WINAPI NtGdiTransformPoints( HDC hdc, const POINT *points_in, POINT *points_out,
                                              INT count, UINT mode );
W32KAPI BOOL     WINAPI NtGdiUnrealizeObject( HGDIOBJ obj );
W32KAPI BOOL     WINAPI NtGdiUpdateColors( HDC hdc );
W32KAPI BOOL     WINAPI NtGdiWidenPath( HDC hdc );

W32KAPI NTSTATUS WINAPI NtGdiDdDDIAcquireKeyedMutex( D3DKMT_ACQUIREKEYEDMUTEX *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIAcquireKeyedMutex2( D3DKMT_ACQUIREKEYEDMUTEX2 *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICheckOcclusion( const D3DKMT_CHECKOCCLUSION *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICheckVidPnExclusiveOwnership( const D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICloseAdapter( const D3DKMT_CLOSEADAPTER *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateAllocation( D3DKMT_CREATEALLOCATION *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateAllocation2( D3DKMT_CREATEALLOCATION *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateDCFromMemory( D3DKMT_CREATEDCFROMMEMORY *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateDevice( D3DKMT_CREATEDEVICE *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateKeyedMutex( D3DKMT_CREATEKEYEDMUTEX *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateKeyedMutex2( D3DKMT_CREATEKEYEDMUTEX2 *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateSynchronizationObject( D3DKMT_CREATESYNCHRONIZATIONOBJECT *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateSynchronizationObject2( D3DKMT_CREATESYNCHRONIZATIONOBJECT2 *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyAllocation( const D3DKMT_DESTROYALLOCATION *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyAllocation2( const D3DKMT_DESTROYALLOCATION2 *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyDCFromMemory( const D3DKMT_DESTROYDCFROMMEMORY *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyDevice( const D3DKMT_DESTROYDEVICE *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyKeyedMutex( const D3DKMT_DESTROYKEYEDMUTEX *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroySynchronizationObject( const D3DKMT_DESTROYSYNCHRONIZATIONOBJECT *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIEnumAdapters( D3DKMT_ENUMADAPTERS *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIEnumAdapters2( D3DKMT_ENUMADAPTERS2 *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIEscape( const D3DKMT_ESCAPE *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenAdapterFromDeviceName( D3DKMT_OPENADAPTERFROMDEVICENAME *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenAdapterFromHdc( D3DKMT_OPENADAPTERFROMHDC *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenAdapterFromLuid( D3DKMT_OPENADAPTERFROMLUID *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenKeyedMutex( D3DKMT_OPENKEYEDMUTEX *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenKeyedMutex2( D3DKMT_OPENKEYEDMUTEX2 *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenKeyedMutexFromNtHandle( D3DKMT_OPENKEYEDMUTEXFROMNTHANDLE *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenNtHandleFromName( D3DKMT_OPENNTHANDLEFROMNAME *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenResource( D3DKMT_OPENRESOURCE *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenResource2( D3DKMT_OPENRESOURCE *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenResourceFromNtHandle( D3DKMT_OPENRESOURCEFROMNTHANDLE *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenSynchronizationObject( D3DKMT_OPENSYNCHRONIZATIONOBJECT *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenSyncObjectFromNtHandle( D3DKMT_OPENSYNCOBJECTFROMNTHANDLE *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenSyncObjectFromNtHandle2( D3DKMT_OPENSYNCOBJECTFROMNTHANDLE2 *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenSyncObjectNtHandleFromName( D3DKMT_OPENSYNCOBJECTNTHANDLEFROMNAME *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryAdapterInfo( D3DKMT_QUERYADAPTERINFO *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryResourceInfo( D3DKMT_QUERYRESOURCEINFO *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryResourceInfoFromNtHandle( D3DKMT_QUERYRESOURCEINFOFROMNTHANDLE *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryStatistics( D3DKMT_QUERYSTATISTICS *stats );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryVideoMemoryInfo( D3DKMT_QUERYVIDEOMEMORYINFO *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIReleaseKeyedMutex( D3DKMT_RELEASEKEYEDMUTEX *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIReleaseKeyedMutex2( D3DKMT_RELEASEKEYEDMUTEX2 *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetQueuedLimit( D3DKMT_SETQUEUEDLIMIT *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetVidPnSourceOwner( const D3DKMT_SETVIDPNSOURCEOWNER *desc );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIShareObjects( UINT count, const D3DKMT_HANDLE *handles, OBJECT_ATTRIBUTES *attr, UINT access, HANDLE *handle );
W32KAPI NTSTATUS WINAPI NtGdiDdDDISignalSynchronizationObjectFromCpu( const D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU *params );
W32KAPI NTSTATUS WINAPI NtGdiDdDDIWaitForSynchronizationObjectFromCpu( const D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU *params );

/* Wine extensions */
W32KAPI const struct vulkan_funcs *__wine_get_vulkan_driver( UINT version );
W32KAPI const struct opengl_funcs *__wine_get_opengl_driver( UINT version );

#endif /* _NTGDI_ */
