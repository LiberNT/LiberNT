#define STANDALONE
#include <apitest.h>

extern void func_LayoutId(void);

const struct test winetest_testlist[] =
{
    { "LayoutId", func_LayoutId },
    { 0, 0 }
};
