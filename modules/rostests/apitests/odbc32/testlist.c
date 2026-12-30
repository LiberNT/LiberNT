#define STANDALONE
#include <apitest.h>

extern void func_AnsiNames(void);

const struct test winetest_testlist[] =
{
    { "AnsiNames", func_AnsiNames },
    { 0, 0 }
};
