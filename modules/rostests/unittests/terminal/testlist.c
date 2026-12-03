#define STANDALONE
#include <apitest.h>

extern void func_Environment(void);
extern void func_VtScreen(void);
extern void func_TerminalProfiles(void);

const struct test winetest_testlist[] =
{
    { "Environment", func_Environment },
    { "VtScreen", func_VtScreen },
    { "TerminalProfiles", func_TerminalProfiles },
    { 0, 0 }
};
