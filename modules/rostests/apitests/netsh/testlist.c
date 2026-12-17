#define STANDALONE
#include <apitest.h>

extern void func_commandline(void);
extern void func_ifmonstrings(void);
extern void func_wlan(void);

const struct test winetest_testlist[] =
{
    { "commandline", func_commandline },
    { "ifmonstrings", func_ifmonstrings },
    { "wlan", func_wlan },
    { 0, 0 }
};
