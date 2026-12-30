#define STANDALONE
#include <apitest.h>

extern void func_BitCasts(void);
extern void func_ConditionalValues(void);
extern void func_DistanceRegisters(void);
extern void func_InputDeclarations(void);
extern void func_Linker(void);
extern void func_Loops(void);
extern void func_MinimumPrecision(void);
extern void func_ResourceArrays(void);
extern void func_RootSignatures(void);
extern void func_ShaderParts(void);

const struct test winetest_testlist[] =
{
    { "BitCasts", func_BitCasts },
    { "ConditionalValues", func_ConditionalValues },
    { "DistanceRegisters", func_DistanceRegisters },
    { "InputDeclarations", func_InputDeclarations },
    { "Linker", func_Linker },
    { "Loops", func_Loops },
    { "MinimumPrecision", func_MinimumPrecision },
    { "ResourceArrays", func_ResourceArrays },
    { "RootSignatures", func_RootSignatures },
    { "ShaderParts", func_ShaderParts },

    { 0, 0 }
};
