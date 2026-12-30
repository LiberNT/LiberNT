#define STANDALONE
#include <apitest.h>

extern void func_Contracts(void);
extern void func_CorBindToRuntimeEx(void);
extern void func_Mono(void);
extern void func_Runtime(void);

const struct test winetest_testlist[] =
{
    { "Contracts", func_Contracts },
    { "CorBindToRuntimeEx", func_CorBindToRuntimeEx },
    { "Mono", func_Mono },
    { "Runtime", func_Runtime },
    { 0, 0 }
};
