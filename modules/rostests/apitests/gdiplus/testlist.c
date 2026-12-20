#define STANDALONE
#include <apitest.h>

extern void func_AntialiasPixelOffset(void);
extern void func_EncoderParameters(void);
extern void func_FontFamilyName(void);
extern void func_SourceCopyLines(void);

const struct test winetest_testlist[] =
{
    { "AntialiasPixelOffset", func_AntialiasPixelOffset },
    { "EncoderParameters", func_EncoderParameters },
    { "FontFamilyName", func_FontFamilyName },
    { "SourceCopyLines", func_SourceCopyLines },
    { 0, 0 }
};
