
add_executable(dwrite_apitest BidiLevels.c ColrPaintTree.c CustomFontCollection.c FallbackAddMappings.c FontFallbackLocale.c FontListOrder.c FontNameLength.c FontSetMatchingFonts.c FontFallbackSource.c GdiInteropLifetime.c GlyphJustification.c GlyphRunSizes.c HasVariations.c LayoutChanges.c LocaleLength.c RenderingModeTransform.c SystemFontFallback.c TrailingWhitespace.c testlist.c)
set_module_type(dwrite_apitest win32cui)
add_importlibs(dwrite_apitest dwrite user32 msvcrt kernel32)
add_rostests_file(TARGET dwrite_apitest)
target_sources(dwrite_apitest PRIVATE FontAxisMetadata.c)
