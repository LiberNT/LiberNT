#define STANDALONE
#include <apitest.h>

extern void func_NoService(void);

const struct test winetest_testlist[] =
{
    { "NoService", func_NoService },
    { 0, 0 }
};
