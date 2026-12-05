#define STANDALONE
#include <apitest.h>

extern void func_volume(void);

const struct test winetest_testlist[] =
{
    { "volume", func_volume },
    { 0, 0 }
};
