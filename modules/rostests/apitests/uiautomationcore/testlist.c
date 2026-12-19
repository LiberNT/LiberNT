#define STANDALONE
#include <apitest.h>

extern void func_CacheRequest(void);
extern void func_RuntimeId(void);

const struct test winetest_testlist[] =
{
    { "CacheRequest", func_CacheRequest },
    { "RuntimeId", func_RuntimeId },
    { 0, 0 }
};
