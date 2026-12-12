#define STANDALONE
#include <apitest.h>

extern void func_SaveAs(void);

const struct test winetest_testlist[] =
{
    { "SaveAs", func_SaveAs },
    { 0, 0 }
};
