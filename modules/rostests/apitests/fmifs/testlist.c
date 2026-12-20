#define STANDALONE
#include <apitest.h>

extern void func_FormatEx(void);

const struct test winetest_testlist[] =
{
    { "FormatEx", func_FormatEx },
    { 0, 0 }
};
