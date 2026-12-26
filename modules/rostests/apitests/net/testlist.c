#define STANDALONE
#include <apitest.h>

extern void func_NetStartCommand(void);
extern void func_NetStartWait(void);
extern void func_NetUserCommand(void);

const struct test winetest_testlist[] =
{
    { "NetStartCommand", func_NetStartCommand },
    { "NetStartWait", func_NetStartWait },
    { "NetUserCommand", func_NetUserCommand },
    { 0, 0 }
};
