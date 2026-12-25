#define STANDALONE
#include <apitest.h>

extern void func_NetStartCommand(void);
extern void func_NetUserCommand(void);

const struct test winetest_testlist[] =
{
    { "NetStartCommand", func_NetStartCommand },
    { "NetUserCommand", func_NetUserCommand },
    { 0, 0 }
};
