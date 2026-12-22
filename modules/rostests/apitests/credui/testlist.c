#define STANDALONE
#include <apitest.h>

extern void func_CmdLinePrompt(void);
extern void func_ShowPassword(void);

const struct test winetest_testlist[] =
{
    { "CmdLinePrompt", func_CmdLinePrompt },
    { "ShowPassword", func_ShowPassword },
    { 0, 0 }
};
