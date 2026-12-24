#define STANDALONE
#include <wine/test.h>

extern void func_LowDepthModes(void);

const struct test winetest_testlist[] =
{
    { "LowDepthModes", func_LowDepthModes },

    { 0, 0 }
};
