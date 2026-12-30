#define STANDALONE
#include <apitest.h>

extern void func_EscapeFilter(void);
extern void func_PortNumber(void);
extern void func_SecurePort(void);

const struct test winetest_testlist[] =
{
    { "EscapeFilter", func_EscapeFilter },
    { "PortNumber", func_PortNumber },
    { "SecurePort", func_SecurePort },
    { 0, 0 }
};
