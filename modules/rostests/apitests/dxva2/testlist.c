#define STANDALONE
#include <wine/test.h>

extern void func_decodeframe(void);
extern void func_decoderservice(void);

const struct test winetest_testlist[] =
{
    { "decodeframe", func_decodeframe },
    { "decoderservice", func_decoderservice },

    { 0, 0 }
};
