#define STANDALONE
#include <apitest.h>

extern void func_InstallComponent(void);

const struct test winetest_testlist[] =
{
    { "InstallComponent", func_InstallComponent },
    { 0, 0 }
};
