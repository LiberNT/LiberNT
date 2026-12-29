#define STANDALONE
#include <apitest.h>

extern void func_ResourceManager(void);
extern void func_SecurityEventSource(void);

const struct test winetest_testlist[] =
{
    { "ResourceManager", func_ResourceManager },
    { "SecurityEventSource", func_SecurityEventSource },
    { 0, 0 }
};
