#define STANDALONE
#include <apitest.h>

extern void func_CmdKeyCommand(void);
extern void func_NetServiceCommand(void);
extern void func_NetStartCommand(void);
extern void func_NetStartWait(void);
extern void func_NetUseCommand(void);
extern void func_NetUserCommand(void);

const struct test winetest_testlist[] =
{
    { "CmdKeyCommand", func_CmdKeyCommand },
    { "NetServiceCommand", func_NetServiceCommand },
    { "NetStartCommand", func_NetStartCommand },
    { "NetStartWait", func_NetStartWait },
    { "NetUseCommand", func_NetUseCommand },
    { "NetUserCommand", func_NetUserCommand },
    { 0, 0 }
};
