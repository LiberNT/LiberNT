#define STANDALONE
#include <apitest.h>

extern void func_Animation(void);

const struct test winetest_testlist[] =
{
    { "Animation", func_Animation },
    { 0, 0 }
};
