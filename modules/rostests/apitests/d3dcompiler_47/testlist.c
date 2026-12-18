#define STANDALONE
#include <apitest.h>

extern void func_Linker(void);

const struct test winetest_testlist[] =
{
    { "Linker", func_Linker },

    { 0, 0 }
};
