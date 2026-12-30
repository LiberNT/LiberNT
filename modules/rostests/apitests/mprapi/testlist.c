#define STANDALONE
#include <apitest.h>

extern void func_InfoBlock(void);

const struct test winetest_testlist[] =
{
    { "InfoBlock", func_InfoBlock },
    { 0, 0 }
};
