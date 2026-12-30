#define STANDALONE
#include <apitest.h>

extern void func_InstanceCalls(void);

const struct test winetest_testlist[] =
{
    { "InstanceCalls", func_InstanceCalls },
    { 0, 0 }
};
