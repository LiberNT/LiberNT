#define STANDALONE
#include <apitest.h>

extern void func_Environment(void);
extern void func_VtScreen(void);

const struct test winetest_testlist[] =
{
    { "Environment", func_Environment },
    { "VtScreen", func_VtScreen },
    { 0, 0 }
};
