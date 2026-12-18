#define STANDALONE
#include <apitest.h>

extern void func_ClientChannels(void);
extern void func_ClientCommandLine(void);
extern void func_ClientDefaults(void);
extern void func_ClientFile(void);
extern void func_ClientH264(void);

const struct test winetest_testlist[] =
{
    { "ClientChannels", func_ClientChannels },
    { "ClientCommandLine", func_ClientCommandLine },
    { "ClientDefaults", func_ClientDefaults },
    { "ClientFile", func_ClientFile },
    { "ClientH264", func_ClientH264 },
    { 0, 0 }
};
