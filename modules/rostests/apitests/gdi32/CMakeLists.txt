
include_directories(${LIBERNT_SOURCE_DIR}/subsystems/win/win32k ../gditools)

list(APPEND SOURCE
    AddFontMemResourceEx.c
    AddFontResource.c
    AddFontResourceEx.c
    AlphaBlend.c
    BeginPath.c
    BrushOrgState.c
    CjkFaceNames.c
    ClearTypeBlend.c
    ClearTypeStrikes.c
    CombineRgn.c
    CombineTransform.c
    CreateDC.c
    CreateBitmap.c
    CreateBitmapIndirect.c
    CreateCompatibleDC.c
    CreateDIBitmap.c
    CreateDIBPatternBrush.c
    CreateFont.c
    CreateFontIndirect.c
    CreateHalftonePalette.c
    CreateIconIndirect.c
    CreatePen.c
    CreateRectRgn.c
    DPtoLP.c
    DrawTextShortcut.c
    EngAcquireSemaphore.c
    EngCreateSemaphore.c
    EngReleaseSemaphore.c
    EnumFontFamilies.c
    FontFolder.c
    FontLinkBaseline.c
    FontSmoothingType.c
    ExcludeClipRect.c
    ExtCreatePen.c
    ExtCreateRegion.c
    ExtEscape.c
    ExtTextOut.c
    GdiBatch.c
    FrameRgn.c
    GdiConvertBitmap.c
    GdiConvertBrush.c
    GdiConvertDC.c
    GdiConvertFont.c
    GdiConvertPalette.c
    GdiConvertRegion.c
    GdiDeleteLocalDC.c
    GdiGetCharDimensions.c
    GdiGetLocalBrush.c
    GdiGetLocalDC.c
    GdiReleaseLocalDC.c
    GdiSetAttrs.c
    GetCharWidth.c
    GetClipBox.c
    GetClipRgn.c
    GetCurrentObject.c
    GetDIBColorTable.c
    GetDIBits.c
    GetDIBitsCorePal.c
    GetFontResourceInfoW.c
    GetGlyphIndices.c
    GetGlyphOutline.c
    GetGlyphOutlineContours.c
    GetObject.c
    GetRandomRgn.c
    GetPixel.c
    GetStockObject.c
    GetTextExtentExPoint.c
    GetTextFace.c
    GetTextMetrics.c
    ItemizeOverride.c
    ItemizeSpaces.c
    LongFamilyName.c
    LPtoDP.c
    MaskBlt.c
    NtGdiAddFontResource.c
    OffsetClipRgn.c
    OffsetRgn.c
    PaintRgn.c
    PatBlt.c
    PolyDraw.c
    PenDelete.c
    PlayDamagedMetaFile.c
    PlayDamagedWinMetaFile.c
    Rectangle.c
    RealizePalette.c
    RegionLockRace.c
    ScreenRows.c
    SelectObject.c
    SetBoundsRect.c
    SetBrushOrgEx.c
    SetDCPenColor.c
    SetDIBits.c
    SetDIBitsToDevice.c
    SetLayout.c
    SetMapMode.c
    SetPixel.c
    SetSysColors.c
    SetWindowExtEx.c
    SoftHyphen.c
    SetWorldTransform.c
    TextReadingOrder.c
    LayoutTextAlign.c
    StretchBlt.c
    StretchDIBitsLimits.c
    StretchDIBitsRle.c
    TextAdvance.c
    TextOutRows.c
    SymbolFont.c
    TextTransform.c
    TypoMetrics.c)

list(APPEND PCH_SKIP_SOURCE
    ArabicJoining.c
    FontFallback.c
    FontFallbackModes.c
    FontLinkCjk.c
    ScriptGetFontTags.c
    ScriptGetLogicalWidths.c
    ScriptIsComplex.c
    ScriptShapeCache.c
    ScriptStringTabs.c
    testlist.c)

add_executable(gdi32_apitest
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    resource.rc)

target_link_libraries(gdi32_apitest ${PSEH_LIB} gditools)
set_module_type(gdi32_apitest win32cui)
add_importlibs(gdi32_apitest usp10 gdi32 user32 msvcrt kernel32 ntdll)
add_pch(gdi32_apitest precomp.h "${PCH_SKIP_SOURCE}")
add_rostests_file(TARGET gdi32_apitest)
