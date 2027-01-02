
#define STANDALONE
#include <apitest.h>

extern void func_LayoutTextAlign(void);
extern void func_AdapterPopulationUniqueness(void);
extern void func_AddFontMemResourceEx(void);
extern void func_AddFontResource(void);
extern void func_AddFontResourceEx(void);
extern void func_AlphaBlend(void);
extern void func_ArabicJoining(void);
extern void func_BadDcHandles(void);
extern void func_BeginPath(void);
extern void func_BrushOrgState(void);
extern void func_CjkFaceNames(void);
extern void func_ClearTypeBlend(void);
extern void func_ClearTypeStrikes(void);
extern void func_ColorSpaceObject(void);
extern void func_CombineRgn(void);
extern void func_CombineTransform(void);
extern void func_CharWidthOrder(void);
extern void func_ControlCharacters(void);
extern void func_CreateDC(void);
extern void func_CreateBitmap(void);
extern void func_CreateBitmapIndirect(void);
extern void func_CreateCompatibleDC(void);
extern void func_CreateDIBitmap(void);
extern void func_CreateDIBPatternBrush(void);
extern void func_CreateDIBSection(void);
extern void func_CreateFont(void);
extern void func_CreateFontIndirect(void);
extern void func_CreateIconIndirect(void);
extern void func_CreatePen(void);
extern void func_CreatePolygonRgn(void);
extern void func_CreateRectRgn(void);
extern void func_DPtoLP(void);
extern void func_DrawTextShortcut(void);
extern void func_EngAcquireSemaphore(void);
extern void func_EngCreateSemaphore(void);
extern void func_EngReleaseSemaphore(void);
extern void func_EnumFontFamilies(void);
extern void func_FontFolder(void);
extern void func_FontLinkBaseline(void);
extern void func_ExtremeValues(void);
extern void func_FontFallback(void);
extern void func_FontFallbackModes(void);
extern void func_FontSmoothingType(void);
extern void func_FontLinkCjk(void);
extern void func_FontRealizeAfterDelete(void);
extern void func_ExcludeClipRect(void);
extern void func_ExtCreatePen(void);
extern void func_ExtCreateRegion(void);
extern void func_ExtEscape(void);
extern void func_ExtTextOut(void);
extern void func_FrameRgn(void);
extern void func_GdiApiSetHost(void);
extern void func_GdiHandleExtension(void);
extern void func_GdiExports(void);
extern void func_GdiSharedHandleTable(void);
extern void func_GdiConvertBitmap(void);
extern void func_GdiConvertBrush(void);
extern void func_GdiConvertDC(void);
extern void func_GdiConvertFont(void);
extern void func_GdiConvertPalette(void);
extern void func_GdiConvertRegion(void);
extern void func_GdiDeleteLocalDC(void);
extern void func_GdiGetCharDimensions(void);
extern void func_GdiGetLocalBrush(void);
extern void func_GdiGetLocalDC(void);
extern void func_GdiReleaseLocalDC(void);
extern void func_GdiSetAttrs(void);
extern void func_GeometricDashPen(void);
extern void func_GeometricPenBrush(void);
extern void func_GlyphOutlineAlignment(void);
extern void func_GradientFill(void);
extern void func_GetCharWidth(void);
extern void func_GetClipBox(void);
extern void func_GetClipRgn(void);
extern void func_GetCurrentObject(void);
extern void func_GetDIBColorTable(void);
extern void func_GetDIBits(void);
extern void func_GetDIBitsCorePal(void);
extern void func_GetDIBitsDdbDepth(void);
extern void func_GetDeviceCapsDpi(void);
extern void func_GetFontResourceInfoW(void);
extern void func_GetGlyphIndices(void);
extern void func_GetGlyphOutline(void);
extern void func_GetGlyphOutlineContours(void);
extern void func_GetObject(void);
extern void func_GetPixel(void);
extern void func_GetRandomRgn(void);
extern void func_GetStockObject(void);
extern void func_GetTextExtentExPoint(void);
extern void func_GetTextFace(void);
extern void func_GetTextMetrics(void);
extern void func_GlyphRangeWidths(void);
extern void func_ItemizeOverride(void);
extern void func_ItemizeSpaces(void);
extern void func_LPtoDP(void);
extern void func_LongFamilyName(void);
extern void func_MarlettGlyphs(void);
extern void func_MaskBlt(void);
extern void func_MirroredMapping(void);
extern void func_NtGdiAddFontResource(void);
extern void func_OffsetClipRgn(void);
extern void func_OffsetRgn(void);
extern void func_PaintRgn(void);
extern void func_PatBlt(void);
extern void func_PolyDraw(void);
extern void func_PrivateGdiExports(void);
extern void func_PenDelete(void);
extern void func_PlayDamagedMetaFile(void);
extern void func_PlayDamagedWinMetaFile(void);
extern void func_PlgBlt(void);
extern void func_PolygonFill(void);
extern void func_Rectangle(void);
extern void func_RealizePalette(void);
extern void func_RoundRectOutline(void);
extern void func_RoundRegion(void);
extern void func_RegionLockRace(void);
extern void func_ScreenRows(void);
extern void func_ScriptGetFontTags(void);
extern void func_ScriptGetLogicalWidths(void);
extern void func_ScriptShapeBounds(void);
extern void func_ScriptShapeCache(void);
extern void func_ScriptIsComplex(void);
extern void func_ScriptStringTabs(void);
extern void func_SelectObject(void);
extern void func_SetBoundsRect(void);
extern void func_SetBrushOrgEx(void);
extern void func_SetDCPenColor(void);
extern void func_SetDIBits(void);
extern void func_SetDIBitsToDevice(void);
extern void func_SetDIBitsToDeviceRle(void);
extern void func_SetLayout(void);
extern void func_SetMapMode(void);
extern void func_SetPixel(void);
extern void func_SetSysColors(void);
extern void func_SetWindowExtEx(void);
extern void func_SetWorldTransform(void);
extern void func_TextAdvance(void);
extern void func_TextReadingOrder(void);
extern void func_StretchBlt(void);
extern void func_StretchDIBitsLimits(void);
extern void func_StretchDIBitsRle(void);
extern void func_SoftHyphen(void);
extern void func_StretchDIBitsRows(void);
extern void func_SystemBitmapFonts(void);
extern void func_TextOutRows(void);
extern void func_SymbolFont(void);
extern void func_TextAxes(void);
extern void func_TextSmoothing(void);
extern void func_TextTransform(void);
extern void func_TransparentBlt(void);
extern void func_TypoMetrics(void);
extern void func_UserStylePen(void);

const struct test winetest_testlist[] =
{
    { "LayoutTextAlign", func_LayoutTextAlign },
    { "AdapterPopulationUniqueness", func_AdapterPopulationUniqueness },
    { "AddFontMemResourceEx", func_AddFontMemResourceEx },
    { "AddFontResource", func_AddFontResource },
    { "AddFontResourceEx", func_AddFontResourceEx },
    { "AlphaBlend", func_AlphaBlend },
    { "ArabicJoining", func_ArabicJoining },
    { "BadDcHandles", func_BadDcHandles },
    { "BeginPath", func_BeginPath },
    { "BrushOrgState", func_BrushOrgState },
    { "CjkFaceNames", func_CjkFaceNames },
    { "ClearTypeBlend", func_ClearTypeBlend },
    { "ClearTypeStrikes", func_ClearTypeStrikes },
    { "ColorSpaceObject", func_ColorSpaceObject },
    { "CombineRgn", func_CombineRgn },
    { "CombineTransform", func_CombineTransform },
    { "CharWidthOrder", func_CharWidthOrder },
    { "ControlCharacters", func_ControlCharacters },
    { "CreateDC", func_CreateDC },
    { "CreateBitmap", func_CreateBitmap },
    { "CreateBitmapIndirect", func_CreateBitmapIndirect },
    { "CreateCompatibleDC", func_CreateCompatibleDC },
    { "CreateDIBitmap", func_CreateDIBitmap },
    { "CreateDIBPatternBrush", func_CreateDIBPatternBrush },
    { "CreateDIBSection", func_CreateDIBSection },
    { "CreateFont", func_CreateFont },
    { "CreateFontIndirect", func_CreateFontIndirect },
    { "CreateIconIndirect", func_CreateIconIndirect },
    { "CreatePen", func_CreatePen },
    { "CreatePolygonRgn", func_CreatePolygonRgn },
    { "CreateRectRgn", func_CreateRectRgn },
    { "DPtoLP", func_DPtoLP },
    { "DrawTextShortcut", func_DrawTextShortcut },
    { "EngAcquireSemaphore", func_EngAcquireSemaphore },
    { "EngCreateSemaphore", func_EngCreateSemaphore },
    { "EngReleaseSemaphore", func_EngReleaseSemaphore },
    { "EnumFontFamilies", func_EnumFontFamilies },
    { "FontFolder", func_FontFolder },
    { "FontLinkBaseline", func_FontLinkBaseline },
    { "ExtremeValues", func_ExtremeValues },
    { "FontFallback", func_FontFallback },
    { "FontFallbackModes", func_FontFallbackModes },
    { "FontSmoothingType", func_FontSmoothingType },
    { "FontLinkCjk", func_FontLinkCjk },
    { "FontRealizeAfterDelete", func_FontRealizeAfterDelete },
    { "ExcludeClipRect", func_ExcludeClipRect },
    { "ExtCreatePen", func_ExtCreatePen },
    { "ExtCreateRegion", func_ExtCreateRegion },
    { "ExtEscape", func_ExtEscape },
    { "ExtTextOut", func_ExtTextOut },
    { "FrameRgn", func_FrameRgn },
    { "GdiApiSetHost", func_GdiApiSetHost },
    { "GdiHandleExtension", func_GdiHandleExtension },
    { "GdiExports", func_GdiExports },
    { "GdiSharedHandleTable", func_GdiSharedHandleTable },
    { "GdiConvertBitmap", func_GdiConvertBitmap },
    { "GdiConvertBrush", func_GdiConvertBrush },
    { "GdiConvertDC", func_GdiConvertDC },
    { "GdiConvertFont", func_GdiConvertFont },
    { "GdiConvertPalette", func_GdiConvertPalette },
    { "GdiConvertRegion", func_GdiConvertRegion },
    { "GdiDeleteLocalDC", func_GdiDeleteLocalDC },
    { "GdiGetCharDimensions", func_GdiGetCharDimensions },
    { "GdiGetLocalBrush", func_GdiGetLocalBrush },
    { "GdiGetLocalDC", func_GdiGetLocalDC },
    { "GdiReleaseLocalDC", func_GdiReleaseLocalDC },
    { "GdiSetAttrs", func_GdiSetAttrs },
    { "GeometricDashPen", func_GeometricDashPen },
    { "GeometricPenBrush", func_GeometricPenBrush },
    { "GlyphOutlineAlignment", func_GlyphOutlineAlignment },
    { "GradientFill", func_GradientFill },
    { "GetCharWidth", func_GetCharWidth },
    { "GetClipBox", func_GetClipBox },
    { "GetClipRgn", func_GetClipRgn },
    { "GetCurrentObject", func_GetCurrentObject },
    { "GetDIBColorTable", func_GetDIBColorTable },
    { "GetDIBits", func_GetDIBits },
    { "GetDIBitsCorePal", func_GetDIBitsCorePal },
    { "GetDIBitsDdbDepth", func_GetDIBitsDdbDepth },
    { "GetDeviceCapsDpi", func_GetDeviceCapsDpi },
    { "GetFontResourceInfoW", func_GetFontResourceInfoW },
    { "GetGlyphIndices", func_GetGlyphIndices },
    { "GetGlyphOutline", func_GetGlyphOutline },
    { "GetGlyphOutlineContours", func_GetGlyphOutlineContours },
    { "GetPixel", func_GetPixel },
    { "GetObject", func_GetObject },
    { "GetRandomRgn", func_GetRandomRgn },
    { "GetStockObject", func_GetStockObject },
    { "GetTextExtentExPoint", func_GetTextExtentExPoint },
    { "GetTextMetrics", func_GetTextMetrics },
    { "GlyphRangeWidths", func_GlyphRangeWidths },
    { "GetTextFace", func_GetTextFace },
    { "ItemizeOverride", func_ItemizeOverride },
    { "ItemizeSpaces", func_ItemizeSpaces },
    { "LPtoDP", func_LPtoDP },
    { "LongFamilyName", func_LongFamilyName },
    { "MarlettGlyphs", func_MarlettGlyphs },
    { "MaskBlt", func_MaskBlt },
    { "MirroredMapping", func_MirroredMapping },
    { "NtGdiAddFontResource", func_NtGdiAddFontResource},
    { "OffsetClipRgn", func_OffsetClipRgn },
    { "OffsetRgn", func_OffsetRgn },
    { "PaintRgn", func_PaintRgn },
    { "PatBlt", func_PatBlt },
    { "PolyDraw", func_PolyDraw },
    { "PrivateGdiExports", func_PrivateGdiExports },
    { "PenDelete", func_PenDelete },
    { "PlayDamagedMetaFile", func_PlayDamagedMetaFile },
    { "PlayDamagedWinMetaFile", func_PlayDamagedWinMetaFile },
    { "PlgBlt", func_PlgBlt },
    { "PolygonFill", func_PolygonFill },
    { "Rectangle", func_Rectangle },
    { "RealizePalette", func_RealizePalette },
    { "RoundRectOutline", func_RoundRectOutline },
    { "RoundRegion", func_RoundRegion },
    { "RegionLockRace", func_RegionLockRace },
    { "ScreenRows", func_ScreenRows },
    { "ScriptGetFontTags", func_ScriptGetFontTags },
    { "ScriptGetLogicalWidths", func_ScriptGetLogicalWidths },
    { "ScriptShapeBounds", func_ScriptShapeBounds },
    { "ScriptShapeCache", func_ScriptShapeCache },
    { "ScriptIsComplex", func_ScriptIsComplex },
    { "ScriptStringTabs", func_ScriptStringTabs },
    { "SelectObject", func_SelectObject },
    { "SetBoundsRect", func_SetBoundsRect },
    { "SetBrushOrgEx", func_SetBrushOrgEx },
    { "SetDCPenColor", func_SetDCPenColor },
    { "SetDIBits", func_SetDIBits },
    { "SetDIBitsToDevice", func_SetDIBitsToDevice },
    { "SetDIBitsToDeviceRle", func_SetDIBitsToDeviceRle },
    { "SetLayout", func_SetLayout },
    { "SetMapMode", func_SetMapMode },
    { "SetPixel", func_SetPixel },
    { "SetSysColors", func_SetSysColors },
    { "SetWindowExtEx", func_SetWindowExtEx },
    { "SetWorldTransform", func_SetWorldTransform },
    { "TextAdvance", func_TextAdvance },
    { "TextReadingOrder", func_TextReadingOrder },
    { "StretchBlt", func_StretchBlt },
    { "StretchDIBitsLimits", func_StretchDIBitsLimits },
    { "StretchDIBitsRle", func_StretchDIBitsRle },
    { "SoftHyphen",  func_SoftHyphen },
    { "StretchDIBitsRows", func_StretchDIBitsRows },
    { "SystemBitmapFonts", func_SystemBitmapFonts },
    { "TextOutRows", func_TextOutRows },
    { "SymbolFont", func_SymbolFont },
    { "TextAxes", func_TextAxes },
    { "TextSmoothing", func_TextSmoothing },
    { "TextTransform", func_TextTransform },
    { "TransparentBlt", func_TransparentBlt },
    { "TypoMetrics", func_TypoMetrics },
    { "UserStylePen", func_UserStylePen },

    { 0, 0 }
};

