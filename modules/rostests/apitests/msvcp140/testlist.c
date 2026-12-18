#define STANDALONE
#include <apitest.h>

extern void func_LocaleIds(void);

const struct test winetest_testlist[] =
{
    { "LocaleIds", func_LocaleIds },
    { 0, 0 }
};
