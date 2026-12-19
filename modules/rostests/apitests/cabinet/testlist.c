#define STANDALONE
#include <apitest.h>

extern void func_DamagedCabinets(void);

const struct test winetest_testlist[] =
{
    { "DamagedCabinets", func_DamagedCabinets },
    { 0, 0 }
};
