#define STANDALONE
#include <apitest.h>

extern void func_CmdLinePrompt(void);
extern void func_LogonWindow(void);
extern void func_ShowPassword(void);

const struct test winetest_testlist[] =
{
    { "CmdLinePrompt", func_CmdLinePrompt },
    { "LogonWindow", func_LogonWindow },
    { "ShowPassword", func_ShowPassword },
    { 0, 0 }
};
