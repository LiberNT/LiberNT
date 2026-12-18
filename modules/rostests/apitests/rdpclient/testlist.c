#define STANDALONE
#include <apitest.h>

extern void func_ClientChannels(void);
extern void func_ClientDefaults(void);
extern void func_ClientH264(void);

const struct test winetest_testlist[] =
{
    { "ClientChannels", func_ClientChannels },
    { "ClientDefaults", func_ClientDefaults },
    { "ClientH264", func_ClientH264 },
    { 0, 0 }
};
