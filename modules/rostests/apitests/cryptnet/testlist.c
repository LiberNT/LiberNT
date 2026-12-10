#define STANDALONE
#include <apitest.h>

extern void func_UrlRetrieval(void);

const struct test winetest_testlist[] =
{
    { "UrlRetrieval", func_UrlRetrieval },
    { 0, 0 }
};
