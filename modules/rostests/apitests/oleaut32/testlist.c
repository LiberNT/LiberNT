#define STANDALONE
#include <apitest.h>

extern void func_usrmarshal64(void);

const struct test winetest_testlist[] =
{
    { "usrmarshal64", func_usrmarshal64 },
    { 0, 0 }
};
