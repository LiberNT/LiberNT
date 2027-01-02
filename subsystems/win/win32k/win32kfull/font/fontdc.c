/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Device context, memory and start of the font engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fontp.h"

#define W32K_FONT_DEBUG_SLOTS 16
#define W32K_FONT_DEBUG_CHARS 128

#define W32K_FONT_NOT_LOADED 0
#define W32K_FONT_LOADING 1
#define W32K_FONT_LOADED 2

typedef struct _W32K_FONT_BLOCK
{
    SIZE_T Size;
    SIZE_T Padding;
} W32K_FONT_BLOCK, *PW32K_FONT_BLOCK;

C_ASSERT(sizeof(W32K_FONT_BLOCK) % MEMORY_ALLOCATION_ALIGNMENT == 0);

extern const struct gdi_dc_funcs font_driver;

static char W32kFontDebugSlots[W32K_FONT_DEBUG_SLOTS][W32K_FONT_DEBUG_CHARS];
static LONG W32kFontDebugNext;
typedef struct _W32K_FONT_LOAD_SESSION
{
    LONG W32kFontLoadState;
    KEVENT W32kFontLoadedEvent;
} W32K_FONT_LOAD_SESSION;

W32K_DEFINE_SESSION_PART(W32kFontLoadSession, W32K_FONT_LOAD_SESSION, NULL);

#define W32kFontLoadSessionOf() W32K_FULL_SESSION(W32kFontLoadSession, W32K_FONT_LOAD_SESSION)
#define W32kFontLoadState (W32kFontLoadSessionOf()->W32kFontLoadState)
#define W32kFontLoadedEvent (W32kFontLoadSessionOf()->W32kFontLoadedEvent)

PVOID
W32kFontAlloc(
    SIZE_T Size,
    BOOLEAN Zero)
{
    PW32K_FONT_BLOCK Block;

    if (Size > MAXSIZE_T - sizeof(*Block))
        return NULL;
    UNREFERENCED_PARAMETER(Zero);
    Block = ExAllocatePoolZero(PagedPool, sizeof(*Block) + Size, W32K_FONT_TAG);
    if (Block == NULL)
        return NULL;
    Block->Size = Size;
    return Block + 1;
}

PVOID
W32kFontRealloc(
    PVOID Pointer,
    SIZE_T Size)
{
    PW32K_FONT_BLOCK Block;
    PVOID Grown;

    if (Pointer == NULL)
        return W32kFontAlloc(Size, FALSE);
    Block = (PW32K_FONT_BLOCK)Pointer - 1;
    Grown = W32kFontAlloc(Size, FALSE);
    if (Grown == NULL)
        return NULL;
    RtlCopyMemory(Grown, Pointer, min(Block->Size, Size));
    W32kFontFree(Pointer);
    return Grown;
}

VOID
W32kFontFree(
    PVOID Pointer)
{
    if (Pointer != NULL)
        ExFreePoolWithTag((PW32K_FONT_BLOCK)Pointer - 1, W32K_FONT_TAG);
}

WCHAR *
W32kFontWcsdup(
    const WCHAR *String)
{
    SIZE_T Bytes;
    WCHAR *Copy;

    if (String == NULL)
        return NULL;
    Bytes = (wcslen(String) + 1) * sizeof(WCHAR);
    Copy = W32kFontAlloc(Bytes, FALSE);
    if (Copy != NULL)
        RtlCopyMemory(Copy, String, Bytes);
    return Copy;
}

static
char *
W32kFontDebugSlot(VOID)
{
    LONG Slot = InterlockedIncrement(&W32kFontDebugNext);

    return W32kFontDebugSlots[(ULONG)Slot % W32K_FONT_DEBUG_SLOTS];
}

const char *
W32kFontDebugW(
    const WCHAR *String,
    int Length)
{
    char *Slot;
    int Index;

    if (String == NULL)
        return "(null)";
    Slot = W32kFontDebugSlot();
    Slot[0] = '"';
    for (Index = 0; (Length < 0 || Index < Length) && String[Index] != 0 && Index < W32K_FONT_DEBUG_CHARS - 3; Index++)
        Slot[Index + 1] = String[Index] < 0x80 && String[Index] >= 0x20 ? (char)String[Index] : '?';
    Slot[Index + 1] = '"';
    Slot[Index + 2] = 0;
    return Slot;
}

const char *
W32kFontDebugA(
    const char *String,
    int Length)
{
    char *Slot;
    int Index;

    if (String == NULL)
        return "(null)";
    Slot = W32kFontDebugSlot();
    Slot[0] = '"';
    for (Index = 0; (Length < 0 || Index < Length) && String[Index] != 0 && Index < W32K_FONT_DEBUG_CHARS - 3; Index++)
        Slot[Index + 1] = String[Index];
    Slot[Index + 1] = '"';
    Slot[Index + 2] = 0;
    return Slot;
}

static BOOL null_EnumFonts(PHYSDEV dev, LOGFONTW *lf, font_enum_proc proc, LPARAM lparam)
{
    return TRUE;
}

static BOOL null_FontIsLinked(PHYSDEV dev)
{
    return FALSE;
}

static BOOL null_GetCharABCWidths(PHYSDEV dev, UINT first, UINT count, WCHAR *chars, ABC *abc)
{
    return FALSE;
}

static BOOL null_GetCharABCWidthsI(PHYSDEV dev, UINT first, UINT count, WORD *indices, ABC *abc)
{
    return FALSE;
}

static BOOL null_GetCharWidth(PHYSDEV dev, UINT first, UINT count, const WCHAR *chars, INT *buffer)
{
    return FALSE;
}

static BOOL null_GetCharWidthInfo(PHYSDEV dev, void *info)
{
    return FALSE;
}

static DWORD null_GetFontData(PHYSDEV dev, DWORD table, DWORD offset, void *buffer, DWORD length)
{
    return FALSE;
}

static BOOL null_GetFontRealizationInfo(PHYSDEV dev, void *info)
{
    return FALSE;
}

static DWORD null_GetFontUnicodeRanges(PHYSDEV dev, GLYPHSET *glyphs)
{
    return 0;
}

static DWORD null_GetGlyphIndices(PHYSDEV dev, const WCHAR *str, INT count, WORD *indices, DWORD flags)
{
    return GDI_ERROR;
}

static DWORD null_GetGlyphOutline(PHYSDEV dev, UINT ch, UINT format, GLYPHMETRICS *metrics, DWORD size,
                                  void *buffer, const MAT2 *mat)
{
    return GDI_ERROR;
}

static DWORD null_GetKerningPairs(PHYSDEV dev, DWORD count, KERNINGPAIR *pairs)
{
    return 0;
}

static UINT null_GetOutlineTextMetrics(PHYSDEV dev, UINT size, OUTLINETEXTMETRICW *otm)
{
    return 0;
}

static UINT null_GetTextCharsetInfo(PHYSDEV dev, FONTSIGNATURE *fs, DWORD flags)
{
    return DEFAULT_CHARSET;
}

static BOOL null_GetTextExtentExPoint(PHYSDEV dev, const WCHAR *str, INT count, INT *dx)
{
    return FALSE;
}

static BOOL null_GetTextExtentExPointI(PHYSDEV dev, const WORD *indices, INT count, INT *dx)
{
    return FALSE;
}

static INT null_GetTextFace(PHYSDEV dev, INT size, WCHAR *name)
{
    LOGFONTW font;
    INT ret = 0;

    if (W32kFontGetLogFont(dev->dc->hFont, &font))
    {
        ret = (INT)wcslen(font.lfFaceName) + 1;
        if (name != NULL)
        {
            lstrcpynW(name, font.lfFaceName, size);
            ret = min(size, ret);
        }
    }
    return ret;
}

static BOOL null_GetTextMetrics(PHYSDEV dev, TEXTMETRICW *metrics)
{
    return FALSE;
}

static HFONT null_SelectFont(PHYSDEV dev, HFONT font, UINT *aa_flags)
{
    return font;
}

static const struct gdi_dc_funcs null_font_driver =
{
    .pEnumFonts = null_EnumFonts,
    .pFontIsLinked = null_FontIsLinked,
    .pGetCharABCWidths = null_GetCharABCWidths,
    .pGetCharABCWidthsI = null_GetCharABCWidthsI,
    .pGetCharWidth = null_GetCharWidth,
    .pGetCharWidthInfo = null_GetCharWidthInfo,
    .pGetFontData = null_GetFontData,
    .pGetFontRealizationInfo = null_GetFontRealizationInfo,
    .pGetFontUnicodeRanges = null_GetFontUnicodeRanges,
    .pGetGlyphIndices = null_GetGlyphIndices,
    .pGetGlyphOutline = null_GetGlyphOutline,
    .pGetKerningPairs = null_GetKerningPairs,
    .pGetOutlineTextMetrics = null_GetOutlineTextMetrics,
    .pGetTextCharsetInfo = null_GetTextCharsetInfo,
    .pGetTextExtentExPoint = null_GetTextExtentExPoint,
    .pGetTextExtentExPointI = null_GetTextExtentExPointI,
    .pGetTextFace = null_GetTextFace,
    .pGetTextMetrics = null_GetTextMetrics,
    .pSelectFont = null_SelectFont,
};

BOOL
W32kFontGetLogFont(
    HFONT Handle,
    LOGFONTW *LogFont)
{
    PW32K_GDI_FONT Font = W32kReferenceFont(Handle);

    if (Font == NULL)
        return FALSE;
    *LogFont = Font->Logical.elfEnumLogfontEx.elfLogFont;
    W32kDereferenceGdiObject(Font);
    return TRUE;
}

NTSTATUS
W32kFontInitialize(VOID)
{
    NTSTATUS Status;

    Status = ExInitializeResourceLite(&font_lock);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = W32kFontNlsInitialize();
    if (!NT_SUCCESS(Status))
        return Status;
    KeInitializeEvent(&W32kFontLoadedEvent, NotificationEvent, FALSE);
    return W32kUmfdInitialize();
}

VOID
W32kFontEnsureLoaded(VOID)
{
    LONG State;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (ReadAcquire(&W32kFontLoadState) == W32K_FONT_LOADED || !W32kUmfdIsHostRegistered())
        return;
    State = InterlockedCompareExchange(&W32kFontLoadState, W32K_FONT_LOADING, W32K_FONT_NOT_LOADED);
    if (State == W32K_FONT_NOT_LOADED)
    {
        font_init();
        State = InterlockedExchange(&W32kFontLoadState, W32K_FONT_LOADED);
        ASSERT(State == W32K_FONT_LOADING);
        KeSetEvent(&W32kFontLoadedEvent, IO_NO_INCREMENT, FALSE);
        /* FIXME: GetDialogBaseUnits returns 0 until a font call after the font host started has loaded the fonts */
        W32kPublishDialogBaseUnits();
        return;
    }
    ASSERT(State == W32K_FONT_LOADING || State == W32K_FONT_LOADED);
    if (State == W32K_FONT_LOADING)
        KeWaitForSingleObject(&W32kFontLoadedEvent, Executive, KernelMode, FALSE, NULL);
}

/* FIXME: the remote form, which LoadRemoteFonts asks for, loads the same fonts as the local one */
NTSTATUS
APIENTRY
NtUserLW_LoadFonts(
    _In_ BOOL Remote)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Remote);
    W32kFontEnsureLoaded();
    return STATUS_SUCCESS;
}

static
VOID
W32kFontDcTransform(
    _In_ const W32K_DC_ATTR *Attr,
    _In_ const XFORM *World,
    _Out_ XFORM *World2Vport,
    _Out_ XFORM *Vport2World,
    _Out_ BOOL *Valid)
{
    XFORM Page;

    W32kXformPageToDevice(Attr, &Page);
    W32kXformCombine(World2Vport, World, &Page);
    *Valid = W32kXformInvert(World2Vport, Vport2World);
    if (!*Valid)
        RtlZeroMemory(Vport2World, sizeof(*Vport2World));
}

VOID
W32kFontInitDc(
    DC *Dc,
    PW32K_DC Object)
{
    PW32K_DC_FONT State = &Object->FontState;
    UINT AaFlags = 0;

    RtlZeroMemory(Dc, sizeof(*Dc));
    Dc->Dc = Object;
    Dc->hSelf = Object->Header.Handle;
    Dc->hFont = Object->Font != NULL ? W32kStockAwareHandle(&Object->Font->Header) : NULL;
    W32kDcPeekAttr(Object, &Dc->Attr);
    Dc->attr = &Dc->attr_data;
    Dc->attr_data.font_code_page = Dc->Attr.FontCodePage;
    Dc->attr_data.graphics_mode = Dc->Attr.GraphicsMode;
    Dc->attr_data.char_extra = Dc->Attr.CharExtra;
    Dc->attr_data.wnd_ext = Dc->Attr.WindowExtent;
    Dc->attr_data.vport_ext = Dc->Attr.ViewportExtent;
    Dc->attr_data.text_color = Dc->Attr.TextColor;
    Dc->attr_data.background_color = Dc->Attr.BackgroundColor;
    Dc->attr_data.background_mode = Dc->Attr.BackgroundMode;
    Dc->attr_data.text_align = Dc->Attr.TextAlign;
    Dc->attr_data.map_mode = Dc->Attr.MapMode;
    Dc->attr_data.layout = Dc->Attr.Layout;
    Dc->attr_data.cur_pos = Dc->Attr.CurrentPosition;
    W32kFontDcTransform(&Dc->Attr, &Object->World, &Dc->xformWorld2Vport, &Dc->xformVport2World, &Dc->vport2WorldValid);
    Dc->breakExtra = State->BreakExtra;
    Dc->aa_flags = State->AaFlags;
    Dc->null_dev.funcs = &null_font_driver;
    Dc->null_dev.hdc = Dc->hSelf;
    Dc->null_dev.dc = Dc;
    Dc->font_dev.dev.funcs = &font_driver;
    Dc->font_dev.dev.next = &Dc->null_dev;
    Dc->font_dev.dev.hdc = Dc->hSelf;
    Dc->font_dev.dev.dc = Dc;
    Dc->font_dev.font = State->Realized;
    ASSERT(State->RealizedFor == NULL || State->RealizedFor == Object->Font);
    if (Object->Font == NULL)
        return;
    if (State->RealizedFor == Object->Font && State->GraphicsMode == Dc->Attr.GraphicsMode &&
        RtlEqualMemory(&State->Xform, &Dc->xformWorld2Vport, FIELD_OFFSET(XFORM, eDx)))
        return;
    font_driver.pSelectFont(&Dc->font_dev.dev, Dc->hFont, &AaFlags);
    Dc->aa_flags = AaFlags != 0 ? AaFlags : GGO_BITMAP;
    State->Realized = Dc->font_dev.font;
    State->RealizedFor = Dc->font_dev.font != NULL ? Object->Font : NULL;
    State->Xform = Dc->xformWorld2Vport;
    State->GraphicsMode = Dc->Attr.GraphicsMode;
    State->AaFlags = Dc->aa_flags;
}

VOID
W32kFontFinishDc(
    DC *Dc)
{
    PW32K_DC Object = Dc->Dc;
    PW32K_DC_FONT State = &Object->FontState;
    W32K_DC_ATTR Attr;

    State->Realized = Dc->font_dev.font;
    State->AaFlags = Dc->aa_flags;
    State->BreakExtra = Dc->breakExtra;
    if (Object->IsotropicFitPending && !Dc->SelectsFont)
        W32kDcReadAttr(Object, &Attr);
    if (Dc->attr_data.font_code_page != Dc->Attr.FontCodePage ||
        Dc->attr_data.cur_pos.x != Dc->Attr.CurrentPosition.x ||
        Dc->attr_data.cur_pos.y != Dc->Attr.CurrentPosition.y)
    {
        W32kDcCopyAttr(Object, &Attr);
        Attr.FontCodePage = Dc->attr_data.font_code_page;
        Attr.CurrentPosition = Dc->attr_data.cur_pos;
        W32kDcWriteAttr(Object, &Attr);
    }
}

static
DC *
W32kFontLockDc(
    _In_opt_ HDC hdc,
    _In_ BOOLEAN Quiet)
{
    PW32K_DC Object;
    DC *Dc;

    Object = W32kReferenceDc(hdc);
    if (Object != NULL && *(PKTHREAD volatile *)&Object->FontState.Owner == KeGetCurrentThread())
    {
        Dc = Object->FontState.Engine;
        ASSERT(Dc != NULL);
        ASSERT(Dc->Dc == Object);
        ASSERT(Object->FontState.Nesting != 0);
        Object->FontState.Nesting++;
        W32kDereferenceGdiObject(Object);
        return Dc;
    }
    if (Object != NULL)
        W32kDereferenceGdiObject(Object);

    W32kFontEnsureLoaded();
    Dc = W32kFontAlloc(sizeof(*Dc), TRUE);
    if (Dc == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Object = Quiet ? W32kLockDcQuiet(hdc) : W32kLockDc(hdc);
    if (Object == NULL)
    {
        W32kFontFree(Dc);
        return NULL;
    }
    ASSERT(Object->FontState.Owner == NULL);
    ASSERT(Object->FontState.Nesting == 0);
    W32kFontInitDc(Dc, Object);
    Object->FontState.Engine = Dc;
    Object->FontState.Nesting = 1;
    *(PKTHREAD volatile *)&Object->FontState.Owner = KeGetCurrentThread();
    return Dc;
}

DC *
get_dc_ptr(
    HDC hdc)
{
    return W32kFontLockDc(hdc, FALSE);
}

/* For the services that leave the last error alone when the DC is not valid */
DC *
get_dc_ptr_quiet(
    HDC hdc)
{
    return W32kFontLockDc(hdc, TRUE);
}

void
release_dc_ptr(
    DC *dc)
{
    PW32K_DC Object = dc->Dc;

    ASSERT(Object->FontState.Owner == KeGetCurrentThread());
    ASSERT(Object->FontState.Engine == dc);
    ASSERT(Object->FontState.Nesting != 0);
    if (--Object->FontState.Nesting != 0)
        return;
    *(PKTHREAD volatile *)&Object->FontState.Owner = NULL;
    Object->FontState.Engine = NULL;
    W32kFontFinishDc(dc);
    W32kUnlockDc(Object);
    W32kFontFree(dc);
}

VOID
W32kFontReleaseDc(
    PW32K_DC Object)
{
    struct gdi_font *Font = Object->FontState.Realized;

    Object->FontState.Realized = NULL;
    Object->FontState.RealizedFor = NULL;
    if (Font != NULL)
        release_gdi_font(Font);
}

void
lp_to_dp(
    DC *dc,
    POINT *points,
    INT count)
{
    INT Index;

    for (Index = 0; Index < count; Index++)
    {
        double X = points[Index].x;
        double Y = points[Index].y;

        points[Index].x = GDI_ROUND(X * dc->xformWorld2Vport.eM11 + Y * dc->xformWorld2Vport.eM21 +
                                    dc->xformWorld2Vport.eDx);
        points[Index].y = GDI_ROUND(X * dc->xformWorld2Vport.eM12 + Y * dc->xformWorld2Vport.eM22 +
                                    dc->xformWorld2Vport.eDy);
    }
}

BOOL
dp_to_lp(
    DC *dc,
    POINT *points,
    INT count)
{
    INT Index;

    if (!dc->vport2WorldValid)
        return FALSE;
    for (Index = 0; Index < count; Index++)
    {
        double X = points[Index].x;
        double Y = points[Index].y;

        points[Index].x = GDI_ROUND(X * dc->xformVport2World.eM11 + Y * dc->xformVport2World.eM21 +
                                    dc->xformVport2World.eDx);
        points[Index].y = GDI_ROUND(X * dc->xformVport2World.eM12 + Y * dc->xformVport2World.eM22 +
                                    dc->xformVport2World.eDy);
    }
    return TRUE;
}
