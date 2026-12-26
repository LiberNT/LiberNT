#define STANDALONE
#include <apitest.h>

extern void func_ConnectionManager(void);
extern void func_NcIsValidConnectionName(void);

const struct test winetest_testlist[] =
{
    { "ConnectionManager", func_ConnectionManager },
    { "NcIsValidConnectionName", func_NcIsValidConnectionName },
    { 0, 0 }
};
