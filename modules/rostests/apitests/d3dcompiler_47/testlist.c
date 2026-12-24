#define STANDALONE
#include <apitest.h>

extern void func_DistanceRegisters(void);
extern void func_InputDeclarations(void);
extern void func_Linker(void);
extern void func_MinimumPrecision(void);
extern void func_ResourceArrays(void);
extern void func_ShaderModel2(void);

const struct test winetest_testlist[] =
{
    { "DistanceRegisters", func_DistanceRegisters },
    { "InputDeclarations", func_InputDeclarations },
    { "Linker", func_Linker },
    { "MinimumPrecision", func_MinimumPrecision },
    { "ResourceArrays", func_ResourceArrays },
    { "ShaderModel2", func_ShaderModel2 },

    { 0, 0 }
};
