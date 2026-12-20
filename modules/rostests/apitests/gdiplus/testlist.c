#define STANDALONE
#include <apitest.h>

extern void func_AntialiasPixelOffset(void);
extern void func_EncoderParameters(void);
extern void func_FontFamilyName(void);

const struct test winetest_testlist[] =
{
    { "AntialiasPixelOffset", func_AntialiasPixelOffset },
    { "EncoderParameters", func_EncoderParameters },
    { "FontFamilyName", func_FontFamilyName },
    { 0, 0 }
};
