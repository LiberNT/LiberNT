#define STANDALONE
#include <apitest.h>

extern void func_mixer(void);

const struct test winetest_testlist[] =
{
    { "mixer", func_mixer },
    { 0, 0 }
};
