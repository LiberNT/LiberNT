#define STANDALONE
#include <apitest.h>

extern void func_CacheRequest(void);
extern void func_ClassFactory(void);

const struct test winetest_testlist[] =
{
    { "CacheRequest", func_CacheRequest },
    { "ClassFactory", func_ClassFactory },
    { 0, 0 }
};
