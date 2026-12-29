#define STANDALONE
#include <apitest.h>

extern void func_DomainBind(void);
extern void func_EscapeFilter(void);
extern void func_SecurityOptions(void);

const struct test winetest_testlist[] =
{
    { "DomainBind", func_DomainBind },
    { "EscapeFilter", func_EscapeFilter },
    { "SecurityOptions", func_SecurityOptions },
    { 0, 0 }
};
