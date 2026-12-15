#define STANDALONE
#include <apitest.h>

extern void func_HotUnplug(void);
extern void func_NodeConnectionInfo(void);

const struct test winetest_testlist[] =
{
    { "HotUnplug", func_HotUnplug },
    { "NodeConnectionInfo", func_NodeConnectionInfo },
    { 0, 0 }
};
