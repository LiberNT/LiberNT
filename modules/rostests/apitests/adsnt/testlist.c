#define STANDALONE
#include <apitest.h>

extern void func_WinNTComputer(void);
extern void func_WinNTGroup(void);
extern void func_WinNTGroupCreate(void);
extern void func_WinNTMembers(void);
extern void func_WinNTMoniker(void);
extern void func_WinNTNamespace(void);

const struct test winetest_testlist[] =
{
    { "WinNTComputer", func_WinNTComputer },
    { "WinNTGroup", func_WinNTGroup },
    { "WinNTGroupCreate", func_WinNTGroupCreate },
    { "WinNTMembers", func_WinNTMembers },
    { "WinNTMoniker", func_WinNTMoniker },
    { "WinNTNamespace", func_WinNTNamespace },
    { 0, 0 }
};
