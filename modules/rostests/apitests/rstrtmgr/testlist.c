#define STANDALONE
#include <wine/test.h>

extern void func_RmGetList(void);

const struct test winetest_testlist[] =
{
    { "RmGetList", func_RmGetList },

    { 0, 0 }
};
