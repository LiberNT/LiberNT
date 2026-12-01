#define STANDALONE
#include <apitest.h>

extern void func_PMPSession(void);

const struct test winetest_testlist[] =
{
    { "PMPSession", func_PMPSession },
    { 0, 0 }
};
