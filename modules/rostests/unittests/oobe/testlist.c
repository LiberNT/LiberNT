#define STANDALONE
#include <apitest.h>

extern void func_Choice(void);
extern void func_License(void);

const struct test winetest_testlist[] =
{
    { "Choice", func_Choice },
    { "License", func_License },
    { 0, 0 }
};
