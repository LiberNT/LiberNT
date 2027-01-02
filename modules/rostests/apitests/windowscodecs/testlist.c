#define STANDALONE
#include <apitest.h>

extern void func_DecoderStream(void);
extern void func_ImageSizes(void);
extern void func_Interpolation(void);
extern void func_LargePalette(void);

const struct test winetest_testlist[] =
{
    { "DecoderStream", func_DecoderStream },
    { "ImageSizes", func_ImageSizes },
    { "Interpolation", func_Interpolation },
    { "LargePalette", func_LargePalette },
    { 0, 0 }
};
