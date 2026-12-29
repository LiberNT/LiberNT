#define STANDALONE
#include <apitest.h>

extern void func_DecoderStream(void);
extern void func_ImageSizes(void);

const struct test winetest_testlist[] =
{
    { "DecoderStream", func_DecoderStream },
    { "ImageSizes", func_ImageSizes },
    { 0, 0 }
};
