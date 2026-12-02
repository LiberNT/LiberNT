#define STANDALONE
#include <apitest.h>

extern void func_DecoderStream(void);

const struct test winetest_testlist[] =
{
    { "DecoderStream", func_DecoderStream },
    { 0, 0 }
};
