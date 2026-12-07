#define STANDALONE
#include <apitest.h>

extern void func_EncoderParameters(void);

const struct test winetest_testlist[] =
{
    { "EncoderParameters", func_EncoderParameters },
    { 0, 0 }
};
