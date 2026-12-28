#define STANDALONE
#include <apitest.h>

extern void func_DriverLoad(void);
extern void func_ImaAdpcm(void);

const struct test winetest_testlist[] =
{
    { "DriverLoad", func_DriverLoad },
    { "ImaAdpcm", func_ImaAdpcm },
    { 0, 0 }
};
