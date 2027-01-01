#define STANDALONE
#include <apitest.h>

extern void func_LongNames(void);

const struct test winetest_testlist[] =
{
    { "LongNames", func_LongNames },
    { 0, 0 }
};
