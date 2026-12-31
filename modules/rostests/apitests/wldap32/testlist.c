#define STANDALONE
#include <apitest.h>

extern void func_EscapeFilter(void);

const struct test winetest_testlist[] =
{
    { "EscapeFilter", func_EscapeFilter },
    { 0, 0 }
};
