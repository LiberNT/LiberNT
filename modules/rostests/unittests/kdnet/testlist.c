#define STANDALONE
#include <apitest.h>

extern void func_RemoteKey(void);

const struct test winetest_testlist[] =
{
    { "RemoteKey", func_RemoteKey },
    { 0, 0 }
};
