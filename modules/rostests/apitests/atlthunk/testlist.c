#define STANDALONE
#include <apitest.h>

extern void func_AtlThunk(void);

const struct test winetest_testlist[] =
{
    { "AtlThunk", func_AtlThunk },
    { 0, 0 }
};
