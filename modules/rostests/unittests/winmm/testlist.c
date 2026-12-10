#define STANDALONE
#include <apitest.h>

extern void func_DefaultDevice(void);

const struct test winetest_testlist[] =
{
    { "DefaultDevice", func_DefaultDevice },
    { 0, 0 }
};
