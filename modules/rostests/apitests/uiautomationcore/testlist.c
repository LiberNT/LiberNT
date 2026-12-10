#define STANDALONE
#include <apitest.h>

extern void func_StringProperties(void);
extern void func_CacheRequest(void);

const struct test winetest_testlist[] =
{
    { "StringProperties", func_StringProperties },
    { "CacheRequest", func_CacheRequest },
    { 0, 0 }
};
