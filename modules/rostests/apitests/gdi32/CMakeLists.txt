
include_directories(${LIBERNT_SOURCE_DIR}/subsystems/win/win32k ../gditools)

list(APPEND SOURCE
    AdapterPopulationUniqueness.c
    AddFontMemResourceEx.c
    AddFontResource.c
    AddFontResourceEx.c
    AlphaBlend.c
    BadDcHandles.c
    BeginPath.c
    BrushOrgState.c
    CjkFaceNames.c
    ClearTypeBlend.c
    ClearTypeStrikes.c
    ColorSpaceObject.c
    CombineRgn.c
    CombineTransform.c
    CharWidthOrder.c
    ControlCharacters.c
    CreateDC.c
    CreateBitmap.c
    CreateBitmapIndirect.c
    CreateCompatibleDC.c
    CreateDIBitmap.c
    CreateDIBPatternBrush.c
    CreateDIBSection.c
    CreateFont.c
    CreateFontIndirect.c
    CreateHalftonePalette.c
    CreateIconIndirect.c
    CreatePen.c
    CreatePolygonRgn.c
    CreateRectRgn.c
    DPtoLP.c
    DrawTextShortcut.c
    EngAcquireSemaphore.c
    EngCreateSemaphore.c
    EngReleaseSemaphore.c
    EnumFontFamilies.c
    FontFolder.c
    FontLinkBaseline.c
    FontRealizeAfterDelete.c
    FontSmoothingType.c
    ExcludeClipRect.c
    ExtCreatePen.c
    ExtCreateRegion.c
    ExtEscape.c
    ExtTextOut.c
    GdiApiSetHost.c
    GdiHandleExtension.c
    GdiExports.c
    GdiSharedHandleTable.c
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
    GeometricDashPen.c
    GeometricPenBrush.c
    GlyphOutlineAlignment.c
    GradientFill.c
    GetCharWidth.c
    GetClipBox.c
    GetClipRgn.c
    GetCurrentObject.c
    GetDIBColorTable.c
    GetDIBits.c
    GetDIBitsCorePal.c
    GetDIBitsDdbDepth.c
    GetDeviceCapsDpi.c
    GetFontResourceInfoW.c
    GetGlyphIndices.c
    GetGlyphOutline.c
    GetObject.c
    GetRandomRgn.c
    GetPixel.c
    GetStockObject.c
    GetTextExtentExPoint.c
    GetTextFace.c
    GetTextMetrics.c
    GlyphRangeWidths.c
    ItemizeOverride.c
    ItemizeSpaces.c
    LongFamilyName.c
    LPtoDP.c
    MarlettGlyphs.c
    MaskBlt.c
    MirroredMapping.c
    NtGdiAddFontResource.c
    OffsetClipRgn.c
    OffsetRgn.c
    PaintRgn.c
    PatBlt.c
    PolyDraw.c
    PrivateGdiExports.c
    PenDelete.c
    PlayDamagedMetaFile.c
    PlayDamagedWinMetaFile.c
    PlgBlt.c
    PolygonFill.c
    Rectangle.c
    RealizePalette.c
    RoundRectOutline.c
    RoundRegion.c
    RegionLockRace.c
    ScreenRows.c
    SelectObject.c
    SetBoundsRect.c
    SetBrushOrgEx.c
    SetDCPenColor.c
    SetDIBits.c
    SetDIBitsToDevice.c
    SetDIBitsToDeviceRle.c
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
    StretchDIBitsRows.c
    SystemBitmapFonts.c
    TextOutRows.c
    SymbolFont.c
    TextAxes.c
    TextSmoothing.c
    TextTransform.c
    TransparentBlt.c
    TypoMetrics.c
    UserStylePen.c)

list(APPEND PCH_SKIP_SOURCE
    ArabicJoining.c
    ExtremeValues.c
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

# This test uses public GDI imports and can run independently of the GDI suite.
add_executable(printerdocument_apitest PrinterDocument.c)
set_module_type(printerdocument_apitest win32cui)
add_importlibs(printerdocument_apitest gdi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET printerdocument_apitest)
