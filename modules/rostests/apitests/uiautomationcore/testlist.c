#define STANDALONE
#include <apitest.h>

extern void func_CacheRequest(void);

const struct test winetest_testlist[] =
{
    { "CacheRequest", func_CacheRequest },
    { 0, 0 }
};
