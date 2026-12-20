#define STANDALONE
#include <apitest.h>

extern void func_launcher(void);

const struct test winetest_testlist[] =
{
    { "launcher", func_launcher },
    { 0, 0 }
};
