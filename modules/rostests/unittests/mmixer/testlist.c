#define STANDALONE
#include <apitest.h>

extern void func_Topology(void);

const struct test winetest_testlist[] =
{
    { "Topology", func_Topology },

    { 0, 0 }
};
