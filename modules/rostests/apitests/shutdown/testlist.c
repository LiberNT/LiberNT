#define STANDALONE
#include <apitest.h>

extern void func_PowerOff(void);

const struct test winetest_testlist[] =
{
    { "PowerOff", func_PowerOff },
    { 0, 0 }
};
