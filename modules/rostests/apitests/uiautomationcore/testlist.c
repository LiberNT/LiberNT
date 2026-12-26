#define STANDALONE
#include <apitest.h>

extern void func_CacheRequest(void);
extern void func_EventIds(void);

const struct test winetest_testlist[] =
{
    { "CacheRequest", func_CacheRequest },
    { "EventIds", func_EventIds },
    { 0, 0 }
};
