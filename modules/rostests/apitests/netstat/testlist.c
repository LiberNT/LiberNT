#define STANDALONE
#include <apitest.h>

extern void func_EthernetStatistics(void);

const struct test winetest_testlist[] =
{
    { "EthernetStatistics", func_EthernetStatistics },
    { 0, 0 }
};
