#define STANDALONE
#include <apitest.h>

extern void func_SizedList(void);
extern void func_WaveRTPin(void);

const struct test winetest_testlist[] =
{
    { "SizedList", func_SizedList },
    { "WaveRTPin", func_WaveRTPin },

    { 0, 0 }
};
