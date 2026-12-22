#define STANDALONE
#include <apitest.h>

extern void func_CmdLinePrompt(void);
extern void func_CredPack(void);
extern void func_LogonWindow(void);
extern void func_PromptWindows(void);
extern void func_ShowPassword(void);

const struct test winetest_testlist[] =
{
    { "CmdLinePrompt", func_CmdLinePrompt },
    { "CredPack", func_CredPack },
    { "LogonWindow", func_LogonWindow },
    { "PromptWindows", func_PromptWindows },
    { "ShowPassword", func_ShowPassword },
    { 0, 0 }
};
