#define STANDALONE
#include <apitest.h>

extern void func_ClientChannels(void);
extern void func_ClientDefaults(void);

const struct test winetest_testlist[] =
{
    { "ClientChannels", func_ClientChannels },
    { "ClientDefaults", func_ClientDefaults },
    { 0, 0 }
};
