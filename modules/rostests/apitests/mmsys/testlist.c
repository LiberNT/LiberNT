#define STANDALONE
#include <apitest.h>

extern void func_SoundPanel(void);

const struct test winetest_testlist[] =
{
    { "SoundPanel", func_SoundPanel },
    { 0, 0 }
};
