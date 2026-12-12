#define STANDALONE
#include <apitest.h>

extern void func_TdhEventMap(void);
extern void func_TdhProperty(void);

const struct test winetest_testlist[] =
{
    { "TdhEventMap", func_TdhEventMap },
    { "TdhProperty", func_TdhProperty },
    { 0, 0 }
};
