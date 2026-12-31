#define STANDALONE
#include <apitest.h>

extern void func_CertificateTable(void);
extern void func_EnumerateLoadedModules64(void);

const struct test winetest_testlist[] =
{
    { "CertificateTable", func_CertificateTable },
    { "EnumerateLoadedModules64", func_EnumerateLoadedModules64 },
    { 0, 0 }
};
