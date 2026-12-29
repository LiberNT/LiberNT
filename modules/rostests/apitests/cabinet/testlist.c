#define STANDALONE
#include <apitest.h>

extern void func_Compression(void);
extern void func_DamagedCabinets(void);

const struct test winetest_testlist[] =
{
    { "Compression", func_Compression },
    { "DamagedCabinets", func_DamagedCabinets },
    { 0, 0 }
};
