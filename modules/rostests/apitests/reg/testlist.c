#define STANDALONE
#include <apitest.h>

extern void func_LoadUnload(void);

const struct test winetest_testlist[] =
{
    { "LoadUnload", func_LoadUnload },
    { 0, 0 }
};
