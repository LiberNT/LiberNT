
add_executable(dwrite_apitest BidiLevels.c ColrPaintTree.c CustomFontCollection.c FallbackAddMappings.c FamilySubstitute.c FontFamilySubstitution.c FontFallbackLocale.c FontListOrder.c FontNameLength.c FontSetMatchingFonts.c FontFallbackSource.c GlyphJustification.c GlyphRunSizes.c HasVariations.c LayoutChanges.c LocaleLength.c RenderingModeTransform.c SystemFontFallback.c SystemFontList.c TrailingWhitespace.c testlist.c)
set_module_type(dwrite_apitest win32cui)
add_importlibs(dwrite_apitest dwrite gdi32 user32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET dwrite_apitest)
target_sources(dwrite_apitest PRIVATE FontAxisMetadata.c)
