#define STANDALONE
#include <apitest.h>

extern void func_DriverLoad(void);
extern void func_ImaAdpcm(void);
extern void func_MsAdpcm(void);

const struct test winetest_testlist[] =
{
    { "DriverLoad", func_DriverLoad },
    { "ImaAdpcm", func_ImaAdpcm },
    { "MsAdpcm", func_MsAdpcm },
    { 0, 0 }
};
