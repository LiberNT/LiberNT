#define STANDALONE
#include <apitest.h>

extern void func_EscapeFilter(void);
extern void func_PortNumber(void);

const struct test winetest_testlist[] =
{
    { "EscapeFilter", func_EscapeFilter },
    { "PortNumber", func_PortNumber },
    { 0, 0 }
};
