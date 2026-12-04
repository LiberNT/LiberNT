#define STANDALONE
#include <apitest.h>

extern void func_complete(void);

const struct test winetest_testlist[] =
{
    { "complete", func_complete },
    { 0, 0 }
};
