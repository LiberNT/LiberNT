@ stdcall AbortDoc(long)
@ stdcall AbortPath(long)
@ stdcall AddFontMemResourceEx(ptr long ptr ptr)
@ stdcall AddFontResourceA(str)
@ stdcall AddFontResourceExA(str long ptr)
@ stdcall AddFontResourceExW(wstr long ptr)
@ stdcall AddFontResourceW(wstr)
@ stdcall AngleArc(long long long long float float)
@ stdcall AnimatePalette(long long long ptr)
@ stdcall Arc(long long long long long long long long long)
@ stdcall ArcTo(long long long long long long long long long)
@ stdcall BeginPath(long)
@ stdcall BitBlt(long long long long long long long long long)
@ stdcall CancelDC(long)
@ stdcall CheckColorsInGamut(ptr ptr ptr ptr)
@ stdcall ClearBitmapAttributes(long long) NtGdiClearBitmapAttributes
@ stdcall ClearBrushAttributes(long long) NtGdiClearBrushAttributes
@ stdcall ChoosePixelFormat(long ptr)
@ stdcall Chord(long long long long long long long long long)
@ stdcall CloseEnhMetaFile(long)
@ stdcall CloseFigure(long)
@ stdcall CloseMetaFile(long)
@ stdcall ColorCorrectPalette(ptr ptr ptr ptr)
@ stdcall ColorMatchToTarget(ptr ptr ptr)
@ stdcall CombineRgn(long long long long) NtGdiCombineRgn
@ stdcall CombineTransform(ptr ptr ptr)
@ stdcall CopyEnhMetaFileA(long str)
@ stdcall CopyEnhMetaFileW(long wstr)
@ stdcall CopyMetaFileA(long str)
@ stdcall CopyMetaFileW(long wstr)
@ stdcall CreateBitmap(long long long long ptr)
@ stdcall CreateBitmapIndirect(ptr)
@ stdcall CreateBrushIndirect(ptr)
@ stdcall CreateColorSpaceA(ptr)
@ stdcall CreateColorSpaceW(ptr)
@ stdcall CreateCompatibleBitmap(long long long)
@ stdcall CreateCompatibleDC(long) NtGdiCreateCompatibleDC
@ stdcall CreateDCA(str str str ptr)
@ stdcall CreateDCW(wstr wstr wstr ptr)
@ stdcall CreateDIBitmap(long ptr long ptr ptr long)
@ stdcall CreateDIBPatternBrush(long long)
@ stdcall CreateDIBPatternBrushPt(ptr long)
@ stdcall CreateDIBSection(long ptr long ptr long long)
@ stdcall CreateDiscardableBitmap(long long long)
@ stdcall CreateEllipticRgn(long long long long) NtGdiCreateEllipticRgn
@ stdcall CreateEllipticRgnIndirect(ptr)
@ stdcall CreateEnhMetaFileA(long str ptr str)
@ stdcall CreateEnhMetaFileW(long wstr ptr wstr)
@ stdcall CreateFontA(long long long long long long long long long long long long long str)
@ stdcall CreateFontIndirectA(ptr)
@ stdcall CreateFontIndirectExA(ptr)
@ stdcall CreateFontIndirectExW(ptr)
@ stdcall CreateFontIndirectW(ptr)
@ stdcall CreateFontW(long long long long long long long long long long long long long wstr)
@ stdcall CreateHalftonePalette(long) NtGdiCreateHalftonePalette
@ stdcall CreateHatchBrush(long long)
@ stdcall CreateICA(str str str ptr)
@ stdcall CreateICW(wstr wstr wstr ptr)
@ stdcall CreateMetaFileA(str)
@ stdcall CreateMetaFileW(wstr)
@ stdcall CreatePalette(ptr)
@ stdcall CreatePatternBrush(long)
@ stdcall CreatePen(long long long)
@ stdcall CreatePenIndirect(ptr)
@ stdcall CreatePolygonRgn(ptr long long)
@ stdcall CreatePolyPolygonRgn(ptr ptr long long)
@ stdcall CreateRectRgn(long long long long) NtGdiCreateRectRgn
@ stdcall CreateRectRgnIndirect(ptr)
@ stdcall CreateRoundRectRgn(long long long long long long) NtGdiCreateRoundRectRgn
@ stdcall CreateScalableFontResourceA(long str str str)
@ stdcall CreateScalableFontResourceW(long wstr wstr wstr)
@ stdcall CreateSolidBrush(long)
@ stdcall D3DKMTCreateAllocation(ptr)
@ stdcall D3DKMTCreateSynchronizationObject(ptr)
@ stdcall D3DKMTDDisplayEnum2(ptr)
@ stdcall D3DKMTNetDispStartMiracastDisplayDeviceEx(ptr)
@ stdcall D3DKMTOpenAdapterFromGdiDisplayName(ptr)
@ stdcall D3DKMTOpenResource(ptr)
@ stdcall D3DKMTQueryFeatureInterface(ptr)
@ stdcall D3DKMTSetVidPnSourceOwner(ptr)
@ stdcall D3DKMTSetVidPnSourceOwner1(ptr)
@ stdcall D3DKMTSignalSynchronizationObject(ptr)
@ stdcall D3DKMTWaitForSynchronizationObject(ptr)
@ stdcall DeleteColorSpace(long)
@ stdcall DeleteDC(long)
@ stdcall DeleteEnhMetaFile(long)
@ stdcall DeleteMetaFile(long)
@ stdcall DeleteObject(long)
@ stdcall DescribePixelFormat(long long long ptr)
@ stdcall DeviceCapabilitiesExA(ptr ptr ptr ptr ptr ptr)
@ stdcall DeviceCapabilitiesExW(ptr ptr ptr ptr ptr ptr)
@ stdcall DPtoLP(long ptr long)
@ stdcall DrawEscape(long long long ptr)
@ stdcall Ellipse(long long long long long)
@ stdcall EnableEUDC(long)
@ stdcall EndDoc(long)
@ stdcall EndFormPage(ptr)
@ stdcall EndPage(long)
@ stdcall EndPath(long)
@ stdcall EngAcquireSemaphore(ptr)
@ stdcall EngCreateSemaphore()
@ stdcall EngDeleteSemaphore(ptr)
@ stdcall EngReleaseSemaphore(ptr)
@ stdcall EngCreateBitmap(int64 long long long ptr) win32u.NtGdiEngCreateBitmap
@ stdcall EngCreateDeviceBitmap(ptr ptr ptr ptr)
@ stdcall EngCreateDeviceSurface(ptr ptr ptr ptr)
@ stdcall EngCreatePalette(long long ptr long long long) win32u.NtGdiEngCreatePalette
@ stdcall EngDeletePalette(ptr) win32u.NtGdiEngDeletePalette
@ stdcall EngDeleteSurface(ptr) win32u.NtGdiEngDeleteSurface
@ stdcall EnumEnhMetaFile(long long ptr ptr ptr)
@ stdcall EnumFontFamiliesA(long str ptr long)
@ stdcall EnumFontFamiliesExA(long ptr ptr long long)
@ stdcall EnumFontFamiliesExW(long ptr ptr long long)
@ stdcall EnumFontFamiliesW(long wstr ptr long)
@ stdcall EnumFontsA(long str ptr long)
@ stdcall EnumFontsW(long wstr ptr long)
@ stdcall EnumICMProfilesA(long ptr long)
@ stdcall EnumICMProfilesW(long ptr long)
@ stdcall EnumMetaFile(long long ptr ptr)
@ stdcall EnumObjects(long long ptr long)
@ stdcall EqualRgn(long long) NtGdiEqualRgn
@ stdcall Escape(long long long ptr ptr)
@ stdcall EudcLoadLinkW(ptr ptr ptr ptr)
@ stdcall EudcUnloadLinkW(ptr ptr)
@ stdcall ExcludeClipRect(long long long long long)
@ stdcall ExtCreatePen(long long ptr long ptr)
@ stdcall ExtCreateRegion(ptr long ptr)
@ stdcall ExtEscape(long long long ptr long ptr)
@ stdcall ExtFloodFill(long long long long long)
@ stdcall ExtSelectClipRgn(long long long)
@ stdcall ExtTextOutA(long long long long ptr str long ptr)
@ stdcall ExtTextOutW(long long long long ptr wstr long ptr)
@ stdcall FillPath(long)
@ stdcall FillRgn(long long long)
@ stdcall FixBrushOrgEx(long long long ptr)
@ stdcall FlattenPath(long)
@ stdcall FloodFill(long long long long)
@ stdcall FrameRgn(long long long long long)
@ stdcall Gdi32DllInitialize(ptr ptr ptr)
@ stdcall GdiAlphaBlend(long long long long long long long long long long long)
@ stdcall GdiArtificialDecrementDriver(ptr ptr)
@ stdcall GdiComment(long long ptr)
@ stdcall GdiDeleteSpoolFileHandle(ptr)
@ stdcall GdiEndDocEMF(ptr)
@ stdcall GdiEndPageEMF(ptr ptr)
@ stdcall GdiFlush() NtGdiFlush
@ stdcall GdiGetBatchLimit()
@ stdcall GdiGetDC(ptr)
@ stdcall GdiGetDevmodeForPage(ptr long ptr ptr)
@ stdcall GdiGetPageCount(ptr)
@ stdcall GdiGetPageHandle(ptr ptr ptr)
@ stdcall GdiGetSpoolFileHandle(wstr ptr wstr)
@ stdcall GdiGradientFill(long ptr long ptr long long)
@ stdcall GdiPlayDCScript(ptr ptr ptr ptr ptr ptr)
@ stdcall GdiPlayEMF(ptr ptr ptr ptr ptr)
@ stdcall GdiPlayJournal(ptr ptr ptr ptr ptr)
@ stdcall GdiPlayPageEMF(ptr ptr ptr ptr ptr)
@ stdcall GdiPlayPrivatePageEMF(ptr ptr ptr)
@ stdcall GdiPlayScript(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall gdiPlaySpoolStream(ptr ptr ptr ptr ptr ptr)
@ stdcall GdiResetDCEMF(ptr ptr)
@ stdcall GdiSetBatchLimit(long)
@ stdcall GdiStartDocEMF(ptr ptr)
@ stdcall GdiStartPageEMF(ptr)
@ stdcall GdiTransparentBlt(long long long long long long long long long long long)
@ stdcall GetArcDirection(long)
@ stdcall GetAspectRatioFilterEx(long ptr)
@ stdcall GetBitmapAttributes(long)
@ stdcall GetBitmapBits(long long ptr) NtGdiGetBitmapBits
@ stdcall GetBitmapDimensionEx(long ptr) NtGdiGetBitmapDimension
@ stdcall GetBkColor(long)
@ stdcall GetBkMode(long)
@ stdcall GetBoundsRect(long ptr long) NtGdiGetBoundsRect
@ stdcall GetBrushAttributes(long)
@ stdcall GetBrushOrgEx(long ptr)
@ stdcall GetCharABCWidthsA(long long long ptr)
@ stdcall GetCharABCWidthsFloatA(long long long ptr)
@ stdcall GetCharABCWidthsFloatW(long long long ptr)
@ stdcall GetCharABCWidthsI(long long long ptr ptr)
@ stdcall GetCharABCWidthsW(long long long ptr)
@ stdcall GetCharacterPlacementA(long str long long ptr long)
@ stdcall GetCharacterPlacementW(long wstr long long ptr long)
@ stdcall GetCharWidth32A(long long long ptr)
@ stdcall GetCharWidth32W(long long long ptr)
@ stdcall GetCharWidthA(long long long ptr) GetCharWidth32A
@ stdcall GetCharWidthFloatA(long long long ptr)
@ stdcall GetCharWidthFloatW(long long long ptr)
@ stdcall GetCharWidthI(ptr long long ptr ptr)
@ stdcall GetCharWidthW(long long long ptr) GetCharWidth32W
@ stdcall GetClipBox(long ptr) NtGdiGetAppClipBox
@ stdcall GetClipRgn(long long)
@ stdcall GetColorAdjustment(long ptr) NtGdiGetColorAdjustment
@ stdcall GetColorSpace(long)
@ stdcall GetCurrentObject(long long)
@ stdcall GetCurrentPositionEx(long ptr)
@ stdcall GetDCBrushColor(long)
@ stdcall GetDCOrgEx(long ptr)
@ stdcall GetDCPenColor(long)
@ stdcall GetDeviceCaps(long long)
@ stdcall GetDeviceGammaRamp(long ptr) NtGdiGetDeviceGammaRamp
@ stdcall GetDIBColorTable(long long long ptr)
@ stdcall GetDIBits(long long long long ptr ptr long)
@ stdcall GetEnhMetaFileA(str)
@ stdcall GetEnhMetaFileBits(long long ptr)
@ stdcall GetEnhMetaFileDescriptionA(long long ptr)
@ stdcall GetEnhMetaFileDescriptionW(long long ptr)
@ stdcall GetEnhMetaFileHeader(long long ptr)
@ stdcall GetEnhMetaFilePaletteEntries(long long ptr)
@ stdcall GetEnhMetaFilePixelFormat(long long ptr)
@ stdcall GetEnhMetaFileW(wstr)
@ stdcall GetFontAssocStatus(ptr)
@ stdcall GetFontData(long long long ptr long) NtGdiGetFontData
@ stdcall GetFontLanguageInfo(long)
@ stdcall GetFontResourceInfoW(wstr ptr ptr long)
@ stdcall GetFontUnicodeRanges(ptr ptr) NtGdiGetFontUnicodeRanges
@ stdcall GetGlyphIndicesA(long ptr long ptr long)
@ stdcall GetGlyphIndicesW(long ptr long ptr long) NtGdiGetGlyphIndicesW
@ stdcall GetGlyphOutline(long long long ptr long ptr ptr) GetGlyphOutlineA
@ stdcall GetGlyphOutlineA(long long long ptr long ptr ptr)
@ stdcall GetGlyphOutlineW(long long long ptr long ptr ptr)
@ stdcall GetGraphicsMode(long)
@ stdcall GetICMProfileA(long ptr ptr)
@ stdcall GetICMProfileW(long ptr ptr)
@ stdcall GetKerningPairs(long long ptr) GetKerningPairsA
@ stdcall GetKerningPairsA(long long ptr)
@ stdcall GetKerningPairsW(long long ptr) NtGdiGetKerningPairs
@ stdcall GetLayout(long)
@ stdcall GetLogColorSpaceA(long ptr long)
@ stdcall GetLogColorSpaceW(long ptr long)
@ stdcall GetMapMode(long)
@ stdcall GetMetaFileA(str)
@ stdcall GetMetaFileBitsEx(long long ptr)
@ stdcall GetMetaFileW(wstr)
@ stdcall GetMetaRgn(long long)
@ stdcall GetMiterLimit(long ptr) NtGdiGetMiterLimit
@ stdcall GetNearestColor(long long) NtGdiGetNearestColor
@ stdcall GetNearestPaletteIndex(long long) NtGdiGetNearestPaletteIndex
@ stdcall GetObjectA(long long ptr)
@ stdcall GetObjectType(long)
@ stdcall GetObjectW(long long ptr)
@ stdcall GetOutlineTextMetricsA(long long ptr)
@ stdcall GetOutlineTextMetricsW(long long ptr)
@ stdcall GetPaletteEntries(long long long ptr)
@ stdcall GetPath(long ptr ptr long) NtGdiGetPath
@ stdcall GetPixel(long long long) NtGdiGetPixel
@ stdcall GetPixelFormat(long)
@ stdcall GetPolyFillMode(long)
@ stdcall GetRandomRgn(long long long) NtGdiGetRandomRgn
@ stdcall GetRasterizerCaps(ptr long) NtGdiGetRasterizerCaps
@ stdcall GetRegionData(long long ptr) NtGdiGetRegionData
@ stdcall GetRelAbs(long long)
@ stdcall GetRgnBox(long ptr) NtGdiGetRgnBox
@ stdcall GetROP2(long)
@ stdcall GetStockObject(long)
@ stdcall GetStretchBltMode(long)
@ stdcall GetSystemPaletteEntries(long long long ptr)
@ stdcall GetSystemPaletteUse(long) NtGdiGetSystemPaletteUse
@ stdcall GetTextAlign(long)
@ stdcall GetTextCharacterExtra(long)
@ stdcall GetTextCharset(long)
@ stdcall GetTextCharsetInfo(long ptr long) NtGdiGetTextCharsetInfo
@ stdcall GetTextColor(long)
@ stdcall GetTextExtentExPointA(long str long long ptr ptr ptr)
@ stdcall GetTextExtentExPointI(long ptr long long ptr ptr ptr)
@ stdcall GetTextExtentExPointW(long wstr long long ptr ptr ptr)
@ stdcall GetTextExtentExPointWPri(long wstr long long ptr ptr ptr)
@ stdcall GetTextExtentPoint32A(long str long ptr)
@ stdcall GetTextExtentPoint32W(long wstr long ptr)
@ stdcall GetTextExtentPointA(long str long ptr)
@ stdcall GetTextExtentPointI(long ptr long ptr)
@ stdcall GetTextExtentPointW(long wstr long ptr)
@ stdcall GetTextFaceA(long long ptr)
@ stdcall GetTextFaceAliasW(long long ptr)
@ stdcall GetTextFaceW(long long ptr)
@ stdcall GetTextMetricsA(long ptr)
@ stdcall GetTextMetricsW(long ptr)
@ stdcall GetViewportExtEx(long ptr)
@ stdcall GetViewportOrgEx(long ptr)
@ stdcall GetWindowExtEx(long ptr)
@ stdcall GetWindowOrgEx(long ptr)
@ stdcall GetWinMetaFileBits(long long ptr long long)
@ stdcall GetWorldTransform(long ptr)
@ stdcall IntersectClipRect(long long long long long)
@ stdcall InvertRgn(long long)
@ stdcall LineDDA(long long long long ptr long)
@ stdcall LineTo(long long long)
@ varargs LpkEditControl(ptr ptr)
@ stdcall LPtoDP(long ptr long)
@ stdcall MaskBlt(long long long long long long long long long long long long)
@ stdcall ModerncoreCreateICW(ptr ptr ptr ptr)
@ stdcall ModerncoreDeleteDC(ptr)
@ stdcall ModerncoreGdiInit()
@ stdcall ModifyWorldTransform(long ptr long)
@ stdcall MoveToEx(long long long ptr)
@ stdcall OffsetClipRgn(long long long)
@ stdcall OffsetRgn(long long long) NtGdiOffsetRgn
@ stdcall OffsetViewportOrgEx(long long long ptr)
@ stdcall OffsetWindowOrgEx(long long long ptr)
@ stdcall PaintRgn(long long)
@ stdcall PatBlt(long long long long long long)
@ stdcall PathToRegion(long) NtGdiPathToRegion
@ stdcall Pie(long long long long long long long long long)
@ stdcall PlayEnhMetaFile(long long ptr)
@ stdcall PlayEnhMetaFileRecord(long ptr ptr long)
@ stdcall PlayMetaFile(long long)
@ stdcall PlayMetaFileRecord(long ptr ptr long)
@ stdcall PlgBlt(long ptr long long long long long long long long)
@ stdcall PolyBezier(long ptr long)
@ stdcall PolyBezierTo(long ptr long)
@ stdcall PolyDraw(long ptr ptr long)
@ stdcall Polygon(long ptr long)
@ stdcall Polyline(long ptr long)
@ stdcall PolylineTo(long ptr long)
@ stdcall PolyPolygon(long ptr ptr long)
@ stdcall PolyPolyline(long ptr ptr long)
@ stdcall PolyTextOutA(long ptr long)
@ stdcall PolyTextOutW(long ptr long)
@ stdcall PtInRegion(long long long) NtGdiPtInRegion
@ stdcall PtVisible(long long long) NtGdiPtVisible
@ stdcall RealizePalette(long)
@ stdcall Rectangle(long long long long long)
@ stdcall RectInRegion(long ptr) NtGdiRectInRegion
@ stdcall RectVisible(long ptr) NtGdiRectVisible
@ stdcall RemoveFontMemResourceEx(ptr)
@ stdcall RemoveFontResourceA(str)
@ stdcall RemoveFontResourceExA(str long ptr)
@ stdcall RemoveFontResourceExW(wstr long ptr)
@ stdcall RemoveFontResourceW(wstr)
@ stdcall ResetDCA(long ptr)
@ stdcall ResetDCW(long ptr)
@ stdcall ResizePalette(long long) NtGdiResizePalette
@ stdcall RestoreDC(long long)
@ stdcall RoundRect(long long long long long long long)
@ stdcall SaveDC(long)
@ stdcall ScaleViewportExtEx(long long long long long ptr)
@ stdcall ScaleWindowExtEx(long long long long long ptr)
@ stdcall SelectBrushLocal(ptr ptr)
@ stdcall SelectClipPath(long long)
@ stdcall SelectClipRgn(long long)
@ stdcall SelectFontLocal(ptr ptr)
@ stdcall SelectObject(long long)
@ stdcall SelectPalette(long long long)
@ stdcall SetAbortProc(long ptr)
@ stdcall SetArcDirection(long long)
@ stdcall SetBitmapAttributes(long long) NtGdiSetBitmapAttributes
@ stdcall SetBitmapBits(long long ptr) NtGdiSetBitmapBits
@ stdcall SetBitmapDimensionEx(long long long ptr) NtGdiSetBitmapDimension
@ stdcall SetBkColor(long long)
@ stdcall SetBkMode(long long)
@ stdcall SetBoundsRect(long ptr long) NtGdiSetBoundsRect
@ stdcall SetBrushAttributes(long long) NtGdiSetBrushAttributes
@ stdcall SetBrushOrgEx(long long long ptr)
@ stdcall SetColorAdjustment(long ptr) NtGdiSetColorAdjustment
@ stdcall SetColorSpace(long long)
@ stdcall SetDCBrushColor(long long)
@ stdcall SetDCPenColor(long long)
@ stdcall SetDeviceGammaRamp(long ptr) NtGdiSetDeviceGammaRamp
@ stdcall SetDIBColorTable(long long long ptr)
@ stdcall SetDIBits(long long long long ptr ptr long)
@ stdcall SetDIBitsToDevice(long long long long long long long long long ptr ptr long)
@ stdcall SetEnhMetaFileBits(long ptr)
@ stdcall SetFontEnumeration(ptr)
@ stdcall SetGraphicsMode(long long)
@ stdcall SetICMMode(long long)
@ stdcall SetICMProfileA(long str)
@ stdcall SetICMProfileW(long wstr)
@ stdcall SetLayout(long long)
@ stdcall SetMagicColors(ptr long long) NtGdiSetMagicColors
@ stdcall SetMapMode(long long)
@ stdcall SetMapperFlags(long long)
@ stdcall SetMetaFileBitsEx(long ptr)
@ stdcall SetMetaRgn(long)
@ stdcall SetMiterLimit(long float ptr)
@ stdcall SetPaletteEntries(long long long ptr)
@ stdcall SetPixel(long long long long)
@ stdcall SetPixelFormat(long long ptr)
@ stdcall SetPixelV(long long long long)
@ stdcall SetPolyFillMode(long long)
@ stdcall SetRectRgn(long long long long long) NtGdiSetRectRgn
@ stdcall SetRelAbs(long long)
@ stdcall SetROP2(long long)
@ stdcall SetStretchBltMode(long long)
@ stdcall SetSystemPaletteUse(long long) NtGdiSetSystemPaletteUse
@ stdcall SetTextAlign(long long)
@ stdcall SetTextCharacterExtra(long long)
@ stdcall SetTextColor(long long)
@ stdcall SetTextJustification(long long long)
@ stdcall SetViewportExtEx(long long long ptr)
@ stdcall SetViewportOrgEx(long long long ptr)
@ stdcall SetWindowExtEx(long long long ptr)
@ stdcall SetWindowOrgEx(long long long ptr)
@ stdcall SetWinMetaFileBits(long ptr long ptr)
@ stdcall SetWorldTransform(long ptr)
@ stdcall StartDocA(long ptr)
@ stdcall StartDocW(long ptr)
@ stdcall StartFormPage(ptr)
@ stdcall StartPage(long)
@ stdcall StretchBlt(long long long long long long long long long long long)
@ stdcall StretchDIBits(long long long long long long long long long ptr ptr long long)
@ stdcall StrokeAndFillPath(long)
@ stdcall StrokePath(long)
@ stdcall SwapBuffers(long)
@ stdcall TextOutA(long long long str long)
@ stdcall TextOutW(long long long wstr long)
@ stdcall TranslateCharsetInfo(ptr ptr long)
@ stdcall UnrealizeObject(long) NtGdiUnrealizeObject
@ stdcall UpdateColors(long) NtGdiUpdateColors
@ stdcall UpdateICMRegKeyA(long str str long)
@ stdcall UpdateICMRegKeyW(long wstr wstr long)
@ stdcall WidenPath(long)
1000 stub @
1001 stub @
1002 stub @
1003 stub @
1004 stub @
1005 stub @
1006 stub @
1007 stub @
1008 stub @
1009 stub @
1010 stub @
1013 stub @
1014 stdcall DwmCreatedBitmapRemotingOutput() GdiNotImplemented0
1015 stub @
1016 stub @
@ stub ByeByeGDI
@ stub DeviceCapabilitiesEx
@ stdcall FontIsLinked(long) NtGdiFontIsLinked
@ stub FreeImageColorMatcher
@ stub GdiAssociateObject
@ stdcall GdiConvertBitmap(long)
@ stdcall GdiConvertBrush(long)
@ stdcall GdiConvertDC(long)
@ stdcall GdiConvertFont(long)
@ stdcall GdiConvertPalette(long)
@ stdcall GdiConvertRegion(long)
@ stdcall GdiConvertToDevmodeW(ptr)
@ stub GdiCreateLocalBitmap
@ stub GdiCreateLocalBrush
@ stub GdiCreateLocalFont
@ stub GdiCreateLocalPalette
@ stub GdiCreateLocalRegion
@ stub GdiDciBeginAccess
@ stub GdiDciCreateOffscreenSurface
@ stub GdiDciCreateOverlaySurface
@ stub GdiDciCreatePrimarySurface
@ stub GdiDciDestroySurface
@ stub GdiDciDrawSurface
@ stub GdiDciEndAccess
@ stub GdiDciEnumSurface
@ stub GdiDciInitialize
@ stub GdiDciSetClipList
@ stub GdiDciSetDestination
@ stdcall GdiDeleteLocalDC(long)
@ stub GdiDeleteLocalObject
@ stdcall GdiDescribePixelFormat(long long long ptr) NtGdiDescribePixelFormat
@ stdcall GdiDllInitialize(ptr long ptr)
@ stdcall GdiDrawStream(long long ptr) NtGdiDrawStream
@ stdcall GdiEntry13()
@ stdcall DrvQueryAdapterPopulationUniqueness()
@ stdcall GdiGetCharDimensions(long ptr ptr)
@ stdcall GdiGetCodePage(long)
@ stub GdiGetLocalBitmap
@ stdcall GdiGetLocalBrush(long)
@ stdcall GdiGetLocalDC(long)
@ stdcall GdiGetSpoolMessage(ptr long ptr long) NtGdiGetSpoolMessage
@ stdcall GdiInitSpool() NtGdiInitSpool
@ stdcall GdiInitializeLanguagePack(long)
@ stdcall GdiIsMetaFileDC(long)
@ stdcall GdiIsMetaPrintDC(long)
@ stdcall GdiIsPlayMetafileDC(long)
@ stdcall GdiRealizationInfo(long ptr)
@ stdcall GdiReleaseLocalDC(long)
@ stdcall GdiSetAttrs(long)
@ stdcall GdiSetPixelFormat(long long ptr)
@ stdcall GdiSwapBuffers(long) NtGdiSwapBuffers
@ stub GdiWinWatchClose
@ stub GdiWinWatchDidStatusChange
@ stub GdiWinWatchGetClipList
@ stub GdiWinWatchOpen
@ stdcall GetCharWidthInfo(ptr ptr) NtGdiGetCharWidthInfo
@ stub GetCharWidthWOW
@ stdcall GetFontFileData(long long int64 ptr long)
@ stdcall GetFontFileInfo(long long ptr long ptr) NtGdiGetFontFileInfo
@ stdcall GetFontRealizationInfo(long ptr) NtGdiGetRealizationInfo
@ stub GetFontResourceInfo
@ stdcall GetGlyphOutlineWow(long long long ptr long ptr ptr) GetGlyphOutlineA
@ stdcall GetTransform(long long ptr) NtGdiGetTransform
@ stub LoadImageColorMatcherA
@ stub LoadImageColorMatcherW
@ stdcall MirrorRgn(long long)
@ stdcall NamedEscape(long wstr long long ptr long ptr)
@ stdcall ScriptApplyDigitSubstitution(ptr ptr ptr)
@ stdcall ScriptApplyLogicalWidth(ptr long long ptr ptr ptr ptr ptr ptr)
@ stdcall ScriptBreak(ptr long ptr ptr)
@ stdcall ScriptCPtoX(long long long long ptr ptr ptr ptr ptr)
@ stdcall ScriptCacheGetHeight(ptr ptr ptr)
@ stdcall ScriptFreeCache(ptr)
@ stdcall ScriptGetCMap(ptr ptr ptr long long ptr)
@ stdcall ScriptGetFontAlternateGlyphs(long ptr ptr long long long long long ptr ptr)
@ stdcall ScriptGetFontFeatureTags(long ptr ptr long long long ptr ptr)
@ stdcall ScriptGetFontLanguageTags(long ptr ptr long long ptr ptr)
@ stdcall ScriptGetFontProperties(long ptr ptr)
@ stdcall ScriptGetFontScriptTags(long ptr ptr long ptr ptr)
@ stdcall ScriptGetGlyphABCWidth(ptr ptr long ptr)
@ stdcall ScriptGetLogicalWidths(ptr long long ptr ptr ptr ptr)
@ stdcall ScriptGetProperties(ptr ptr)
@ stdcall ScriptIsComplex(wstr long long)
@ stdcall ScriptItemize(wstr long long ptr ptr ptr ptr)
@ stdcall ScriptItemizeOpenType(wstr long long ptr ptr ptr ptr ptr)
@ stdcall ScriptJustify(ptr ptr long long long ptr)
@ stdcall ScriptLayout(long ptr ptr ptr)
@ stdcall ScriptPlace(ptr ptr ptr long ptr ptr ptr ptr ptr)
@ stdcall ScriptPlaceOpenType(ptr ptr ptr long long ptr ptr long wstr ptr ptr long ptr ptr long ptr ptr ptr)
@ stdcall ScriptRecordDigitSubstitution(long ptr)
@ stdcall ScriptShape(ptr ptr ptr long long ptr ptr ptr ptr ptr)
@ stdcall ScriptShapeOpenType(ptr ptr ptr long long ptr ptr long wstr long long ptr ptr ptr ptr ptr)
@ stdcall ScriptStringAnalyse(ptr ptr long long long long long ptr ptr ptr ptr ptr ptr)
@ stdcall ScriptStringCPtoX(ptr long long ptr)
@ stdcall ScriptStringFree(ptr)
@ stdcall ScriptStringGetLogicalWidths(ptr ptr)
@ stdcall ScriptStringGetOrder(ptr ptr)
@ stdcall ScriptStringOut(ptr long long long ptr long long long)
@ stdcall ScriptStringValidate(ptr)
@ stdcall ScriptStringXtoCP(ptr long ptr ptr)
@ stdcall ScriptString_pLogAttr(ptr)
@ stdcall ScriptString_pSize(ptr)
@ stdcall ScriptString_pcOutChars(ptr)
@ stdcall ScriptTextOut(ptr ptr long long long ptr ptr ptr long ptr long ptr ptr ptr)
@ stdcall ScriptXtoCP(long long long ptr ptr ptr ptr ptr ptr)
@ stdcall SetObjectOwner(long long)
@ stdcall SetVirtualResolution(long long long long long) NtGdiSetVirtualResolution
@ stdcall UpdateICMRegKey(long str str long) UpdateICMRegKeyA
@ extern pfnRealizePalette
@ extern pfnSelectPalette
@ stub pstackConnect
@ stdcall DwmHLSurfSetSignalOnDirty(ptr ptr ptr ptr ptr) GdiNotImplemented5
@ stdcall DwmHLsurfSetPresentFlags(ptr ptr) GdiNotImplemented2
@ stdcall DwmHLsurfSetUpdatedId(ptr ptr) GdiNotImplemented2
@ stdcall DwmGetSurfaceData(ptr ptr) GdiNotImplemented2
@ stdcall DwmQueryCompositionId() GdiNotImplemented0
@ stdcall DwmGetRedirectionStyle(ptr ptr) GdiNotImplemented2
@ stdcall DwmHLSurfGetDirtyRgn(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) GdiNotImplemented10
@ stdcall DwmGetDirtyRgn(ptr ptr ptr ptr ptr) GdiNotImplemented5
@ stdcall DwmHLSurfOpenCompositorRef(ptr) GdiNotImplemented1
@ stdcall DwmHLSurfCloseCompositorRef(ptr) GdiNotImplemented1
@ stdcall pldcGet(ptr) GdiNotImplemented1
@ stdcall DwmGenerateMoveData(ptr) GdiNotImplemented1
@ stdcall DrvQueryPrivateDisplayChangeUniqueness() GdiNotImplemented0
@ stdcall DrvQueryMonitorUniqueness() GdiNotImplemented0
@ stdcall AddFontResourceTracking(ptr ptr) GdiNotImplemented2
@ stdcall CreateDPIScaledDIBSection(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall CreateScaledCompatibleBitmap(ptr ptr ptr ptr)
@ stdcall CreateSessionMappedDIBSection(ptr ptr ptr ptr ptr) GdiNotImplemented5
@ stdcall DdEntry0(ptr ptr ptr ptr ptr ptr) GdiNotImplemented6
@ stdcall DdEntry10(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry11(ptr ptr ptr) GdiNotImplemented3
@ stdcall DdEntry12(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry13(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry14(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry15(ptr) GdiNotImplemented1
@ stdcall DdEntry16(ptr ptr ptr ptr ptr ptr ptr ptr) GdiNotImplemented8
@ stdcall DdEntry17(ptr ptr ptr ptr ptr ptr ptr ptr) GdiNotImplemented8
@ stdcall DdEntry18(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry19(ptr ptr ptr ptr ptr ptr) GdiNotImplemented6
@ stdcall DdEntry1(ptr ptr ptr ptr) GdiNotImplemented4
@ stdcall DdEntry20(ptr) GdiNotImplemented1
@ stdcall DdEntry21(ptr) GdiNotImplemented1
@ stdcall DdEntry22(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry23(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry24(ptr) GdiNotImplemented1
@ stdcall DdEntry25(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry26(ptr ptr ptr ptr ptr) GdiNotImplemented5
@ stdcall DdEntry27(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry28(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry29(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry2(ptr) GdiNotImplemented1
@ stdcall DdEntry30(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry31(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry32(ptr ptr ptr) GdiNotImplemented3
@ stdcall DdEntry33(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry34(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry35(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry36(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry37(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry38(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry39(ptr ptr ptr) GdiNotImplemented3
@ stdcall DdEntry3(ptr) GdiNotImplemented1
@ stdcall DdEntry40(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry41(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) GdiNotImplemented11
@ stdcall DdEntry42(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry43(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry44(ptr) GdiNotImplemented1
@ stdcall DdEntry45(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry46(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry47(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry48(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry49(ptr ptr ptr) GdiNotImplemented3
@ stdcall DdEntry4(ptr) GdiNotImplemented1
@ stdcall DdEntry50(ptr ptr ptr) GdiNotImplemented3
@ stdcall DdEntry51(ptr ptr ptr) GdiNotImplemented3
@ stdcall DdEntry52(ptr ptr) GdiStatusNotImplemented2
@ stdcall DdEntry53(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry54(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry55(ptr ptr ptr) GdiNotImplemented3
@ stdcall DdEntry56(ptr ptr) GdiNotImplemented2
@ stdcall DdEntry5(ptr ptr ptr ptr ptr ptr ptr) GdiNotImplemented7
@ stdcall DdEntry6(ptr) GdiNotImplemented1
@ stdcall DdEntry7(ptr ptr ptr) GdiNotImplemented3
@ stdcall DdEntry8(ptr ptr ptr) GdiNotImplemented3
@ stdcall DdEntry9(ptr ptr) GdiNotImplemented2
@ stdcall EngFindResource(ptr ptr ptr ptr)
@ stdcall EngFreeModule(ptr)
@ stdcall EngGetCurrentCodePage(ptr ptr)
@ stdcall EngGetDriverName(ptr) GdiNotImplemented1
@ stdcall EngGetPrinterDataFileName(ptr) GdiNotImplemented1
@ stdcall EngLoadModule(ptr)
@ stdcall EngMultiByteToWideChar(ptr ptr ptr ptr ptr)
@ stdcall EngQueryEMFInfo(ptr ptr) GdiNotImplemented2
@ stdcall EngQueryLocalTime(ptr)
@ stdcall EngWideCharToMultiByte(ptr ptr ptr ptr ptr)
@ stdcall GdiAddFontResourceW(ptr ptr ptr) AddFontResourceExW
@ stdcall GdiAddGlsBounds(ptr ptr) GdiNotImplemented2
@ stdcall GdiAddGlsRecord(ptr ptr ptr ptr) GdiNotImplemented4
@ stdcall GdiCleanCacheDC(ptr) GdiNotImplemented1
@ stdcall GdiConsoleTextOut(ptr ptr ptr ptr) GdiNotImplemented4
@ stdcall GdiConvertAndCheckDC(ptr) GdiNotImplemented1
@ stdcall GdiConvertBitmapV5(ptr ptr ptr ptr) GdiNotImplemented4
@ stdcall GdiConvertEnhMetaFile(ptr) GdiNotImplemented1
@ stdcall GdiConvertMetaFilePict(ptr) GdiNotImplemented1
@ stdcall GdiCreateLocalEnhMetaFile(ptr) GdiNotImplemented1
@ stdcall GdiCreateLocalMetaFilePict(ptr) GdiNotImplemented1
@ stdcall GdiCurrentProcessSplWow64() GdiNotImplemented0
@ stdcall GdiEntry10(ptr ptr) GdiNotImplemented2
@ stdcall GdiEntry11(ptr ptr) GdiNotImplemented2
@ stdcall GdiEntry12(ptr ptr) GdiNotImplemented2
@ stdcall GdiEntry14(ptr ptr ptr) GdiNotImplemented3
@ stdcall GdiEntry15(ptr ptr ptr) GdiNotImplemented3
@ stdcall GdiEntry16(ptr ptr ptr) GdiNotImplemented3
@ stdcall GdiEntry1(ptr ptr) GdiNotImplemented2
@ stdcall GdiEntry2(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) GdiNotImplemented11
@ stdcall GdiEntry3(ptr) GdiNotImplemented1
@ stdcall GdiEntry4(ptr ptr) GdiNotImplemented2
@ stdcall GdiEntry5(ptr) GdiNotImplemented1
@ stdcall GdiEntry6(ptr ptr) GdiNotImplemented2
@ stdcall GdiEntry7(ptr ptr) GdiNotImplemented2
@ stdcall GdiEntry8(ptr) GdiNotImplemented1
@ stdcall GdiEntry9(ptr ptr ptr ptr ptr ptr) GdiNotImplemented6
@ stdcall GdiFixUpHandle(ptr)
@ stdcall GdiGetBitmapBitsSize(ptr)
@ stdcall GdiGetLocalFont(ptr) GdiNotImplemented1
@ stdcall GdiGetVariationStoreDelta(ptr ptr ptr ptr ptr ptr) GdiNotImplemented6
@ stdcall GdiHandleBeingTracked(ptr) GdiNotImplemented1
@ stdcall GdiIsScreenDC(ptr)
@ stdcall GdiIsUMPDSandboxingEnabled() GdiNotImplemented0
@ stdcall GdiLoadType1Fonts() GdiNotImplemented0
@ stdcall GdiPrinterThunk(ptr ptr ptr ptr) GdiNotImplemented4
@ stdcall GdiProcessSetup() GdiNotImplemented0
@ stdcall GdiQueryTable() GdiNotImplemented0
@ stdcall GdiReleaseDC(ptr)
@ stdcall GdiSetLastError(ptr)
@ stdcall GdiSetServerAttr(ptr ptr) GdiNotImplemented2
@ stdcall GdiSupportsFontChangeEvent() GdiNotImplemented0
@ stdcall GdiTrackHCreate(ptr) GdiNotImplemented1
@ stdcall GdiTrackHDelete(ptr) GdiNotImplemented1
@ stdcall GdiValidateHandle(ptr)
@ stdcall GdipIsAssertEnabled(ptr) GdiNotImplemented1
@ stdcall GditGetCallerTLStorage() GdiNotImplemented0
@ stdcall GditPopCallerInfo() GdiNotImplemented0
@ stdcall GditPushCallerInfo(ptr) GdiNotImplemented1
@ stdcall GetCharABCWidthsFloatI(ptr ptr ptr ptr ptr)
@ stdcall GetCurrentDpiInfo(ptr ptr)
@ stdcall GetEUDCTimeStamp() GdiNotImplemented0
@ stdcall GetEUDCTimeStampExW(ptr) GdiNotImplemented1
@ stdcall GetHFONT(ptr)
@ stdcall GetStringBitmapA(ptr ptr ptr ptr ptr)
@ stdcall InternalDeleteDC(ptr) DeleteDC
@ stdcall InternalDeleteObject(ptr) GdiNotImplemented1
@ stdcall IsValidEnhMetaRecord(ptr ptr) GdiNotImplemented2
@ stdcall IsValidEnhMetaRecordOffExt(ptr ptr ptr ptr) GdiNotImplemented4
@ stdcall LpkGetEditControl()
@ stdcall LpkPresent() GdiNotImplemented0
@ stdcall LpkpInitializeEditControl(ptr ptr) GdiNotImplemented2
@ stdcall QueryFontAssocStatus() GdiNotImplemented0
@ stdcall RemoveFontResourceTracking(ptr ptr) GdiNotImplemented2
@ stdcall ScriptPositionSingleGlyph(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) ScriptPositionSingleGlyph
@ stdcall ScriptSubstituteSingleGlyph(ptr ptr ptr ptr ptr ptr ptr ptr ptr) ScriptSubstituteSingleGlyph
@ stdcall SetLayoutWidth(ptr ptr ptr)
@ stdcall UnloadNetworkFonts(ptr) GdiNotImplemented1
@ stdcall UspAllocCache(ptr ptr) GdiNotImplemented2
@ stdcall UspAllocTemp(ptr ptr) GdiNotImplemented2
@ stdcall UspFreeMem(ptr) GdiNotImplemented1
@ stdcall XLATEOBJ_piVector(ptr)
@ stdcall bCreateDCW(ptr ptr ptr ptr ptr ptr) GdiNotImplemented6
@ stdcall bDeleteLDC(ptr) GdiNotImplemented1
@ stdcall bInitSystemAndFontsDirectoriesW(ptr ptr) GdiNotImplemented2
@ stdcall bMakePathNameW(ptr ptr ptr ptr) GdiNotImplemented4
@ stdcall cGetTTFFromFOT(ptr ptr ptr ptr ptr ptr ptr) GdiNotImplemented7
@ stdcall CreateDCExW(ptr ptr ptr ptr ptr) GdiNotImplemented5
@ stdcall hGetPEBHandle(ptr ptr) GdiNotImplemented2
@ stdcall vSetPldc(ptr ptr) GdiNotImplemented2
