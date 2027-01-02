#define STANDALONE
#define wine_dbgstr_an winetest_dbgstr_an
#define wine_dbgstr_wn winetest_dbgstr_wn
#include <apitest.h>

extern void func_DefaultDevice(void);

const struct test winetest_testlist[] =
{
    { "DefaultDevice", func_DefaultDevice },
    { 0, 0 }
};
