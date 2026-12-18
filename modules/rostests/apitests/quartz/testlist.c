#define STANDALONE
#include <apitest.h>

extern void func_FilterGraphPosition(void);

const struct test winetest_testlist[] =
{
    { "FilterGraphPosition", func_FilterGraphPosition },
    { 0, 0 }
};
