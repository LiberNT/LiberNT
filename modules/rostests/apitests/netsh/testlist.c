#define STANDALONE
#include <apitest.h>

extern void func_advfirewall(void);
extern void func_advfirewall_logging(void);
extern void func_advfirewall_reset(void);
extern void func_commandline(void);
extern void func_interface(void);
extern void func_wlan(void);

const struct test winetest_testlist[] =
{
    { "advfirewall", func_advfirewall },
    { "advfirewall_logging", func_advfirewall_logging },
    { "advfirewall_reset", func_advfirewall_reset },
    { "commandline", func_commandline },
    { "interface", func_interface },
    { "wlan", func_wlan },
    { 0, 0 }
};
