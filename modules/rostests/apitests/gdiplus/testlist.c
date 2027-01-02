#define STANDALONE
#include <apitest.h>

extern void func_AntialiasPixelOffset(void);
extern void func_BitmapScale(void);
extern void func_ClearTypeText(void);
extern void func_EncoderParameters(void);
extern void func_FontFamilyName(void);
extern void func_LongText(void);
extern void func_MetafileRecordCount(void);
extern void func_SourceCopyLines(void);

const struct test winetest_testlist[] =
{
    { "AntialiasPixelOffset", func_AntialiasPixelOffset },
    { "BitmapScale", func_BitmapScale },
    { "ClearTypeText", func_ClearTypeText },
    { "EncoderParameters", func_EncoderParameters },
    { "FontFamilyName", func_FontFamilyName },
    { "LongText", func_LongText },
    { "MetafileRecordCount", func_MetafileRecordCount },
    { "SourceCopyLines", func_SourceCopyLines },
    { 0, 0 }
};
