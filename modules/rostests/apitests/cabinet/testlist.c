#define STANDALONE
#include <apitest.h>

extern void func_CabinetNames(void);
extern void func_DamagedCabinets(void);

const struct test winetest_testlist[] =
{
    { "CabinetNames", func_CabinetNames },
    { "DamagedCabinets", func_DamagedCabinets },
    { 0, 0 }
};
