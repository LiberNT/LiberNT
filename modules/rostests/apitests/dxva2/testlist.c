#define STANDALONE
#include <wine/test.h>

extern void func_decodeframe(void);
extern void func_decoderservice(void);
extern void func_devicehandles(void);

const struct test winetest_testlist[] =
{
    { "decodeframe", func_decodeframe },
    { "decoderservice", func_decoderservice },
    { "devicehandles", func_devicehandles },

    { 0, 0 }
};
