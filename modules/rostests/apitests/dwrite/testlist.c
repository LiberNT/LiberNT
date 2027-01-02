#define STANDALONE
#include <apitest.h>

extern void func_BidiLevels(void);
extern void func_ColrPaintTree(void);
extern void func_CustomFontCollection(void);
extern void func_FallbackAddMappings(void);
extern void func_FamilySubstitute(void);
extern void func_FontAxisMetadata(void);
extern void func_FontFallbackLocale(void);
extern void func_FontFallbackSource(void);
extern void func_FontFamilySubstitution(void);
extern void func_FontListOrder(void);
extern void func_FontNameLength(void);
extern void func_FontSetMatchingFonts(void);
extern void func_GlyphJustification(void);
extern void func_GlyphRunGdiClearType(void);
extern void func_GlyphRunSizes(void);
extern void func_HasVariations(void);
extern void func_LayoutChanges(void);
extern void func_LocaleLength(void);
extern void func_RenderingModeTransform(void);
extern void func_SystemFontFallback(void);
extern void func_SystemFontList(void);
extern void func_TrailingWhitespace(void);

const struct test winetest_testlist[] =
{
    { "BidiLevels", func_BidiLevels },
    { "ColrPaintTree", func_ColrPaintTree },
    { "CustomFontCollection", func_CustomFontCollection },
    { "FallbackAddMappings", func_FallbackAddMappings },
    { "FamilySubstitute", func_FamilySubstitute },
    { "FontAxisMetadata", func_FontAxisMetadata },
    { "FontFallbackLocale", func_FontFallbackLocale },
    { "FontFallbackSource", func_FontFallbackSource },
    { "FontFamilySubstitution", func_FontFamilySubstitution },
    { "FontListOrder", func_FontListOrder },
    { "FontNameLength", func_FontNameLength },
    { "FontSetMatchingFonts", func_FontSetMatchingFonts },
    { "GlyphJustification", func_GlyphJustification },
    { "GlyphRunGdiClearType", func_GlyphRunGdiClearType },
    { "GlyphRunSizes", func_GlyphRunSizes },
    { "HasVariations", func_HasVariations },
    { "LayoutChanges", func_LayoutChanges },
    { "LocaleLength", func_LocaleLength },
    { "RenderingModeTransform", func_RenderingModeTransform },
    { "SystemFontFallback", func_SystemFontFallback },
    { "SystemFontList", func_SystemFontList },
    { "TrailingWhitespace", func_TrailingWhitespace },

    { 0, 0 }
};
