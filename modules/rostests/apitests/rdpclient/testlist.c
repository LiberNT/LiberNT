#define STANDALONE
#include <apitest.h>

extern void func_ClientChannels(void);

const struct test winetest_testlist[] =
{
    { "ClientChannels", func_ClientChannels },
    { 0, 0 }
};
