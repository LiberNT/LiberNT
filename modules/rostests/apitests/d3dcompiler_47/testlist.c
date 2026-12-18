#define STANDALONE
#include <apitest.h>

extern void func_Linker(void);
extern void func_ResourceArrays(void);

const struct test winetest_testlist[] =
{
    { "Linker", func_Linker },
    { "ResourceArrays", func_ResourceArrays },

    { 0, 0 }
};
