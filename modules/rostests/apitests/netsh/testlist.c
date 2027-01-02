#define STANDALONE
#include <apitest.h>

extern void func_commandline(void);
extern void func_errors(void);
extern void func_interface(void);
extern void func_ipv4(void);
extern void func_wlan(void);

const struct test winetest_testlist[] =
{
    { "commandline", func_commandline },
    { "errors", func_errors },
    { "interface", func_interface },
    { "ipv4", func_ipv4 },
    { "wlan", func_wlan },
    { 0, 0 }
};
