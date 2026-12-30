#define STANDALONE
#include <apitest.h>

extern void func_CmdLinePrompt(void);

const struct test winetest_testlist[] =
{
    { "CmdLinePrompt", func_CmdLinePrompt },
    { 0, 0 }
};
