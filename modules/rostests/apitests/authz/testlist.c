#define STANDALONE
#include <apitest.h>

extern void func_ResourceManager(void);

const struct test winetest_testlist[] =
{
    { "ResourceManager", func_ResourceManager },
    { 0, 0 }
};
