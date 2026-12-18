#define STANDALONE
#include <apitest.h>

extern void func_file(void);
extern void func_volume(void);

const struct test winetest_testlist[] =
{
    { "file", func_file },
    { "volume", func_volume },
    { 0, 0 }
};
