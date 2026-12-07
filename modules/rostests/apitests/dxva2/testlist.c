#define STANDALONE
#include <wine/test.h>

extern void func_decoderservice(void);

const struct test winetest_testlist[] =
{
    { "decoderservice", func_decoderservice },

    { 0, 0 }
};
