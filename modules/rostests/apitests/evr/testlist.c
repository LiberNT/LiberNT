#define STANDALONE
#include <apitest.h>

extern void func_FilterRenderService(void);

const struct test winetest_testlist[] =
{
    { "FilterRenderService", func_FilterRenderService },
    { 0, 0 }
};
