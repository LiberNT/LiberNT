#define STANDALONE
#include <apitest.h>

extern void func_lnttheme(void);

const struct test winetest_testlist[] =
{
    { "lnttheme", func_lnttheme },
    { 0, 0 }
};
