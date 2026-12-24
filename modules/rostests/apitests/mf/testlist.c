#define STANDALONE
#include <apitest.h>

extern void func_DecoderClasses(void);
extern void func_DecoderEnum(void);
extern void func_DecoderSurfaces(void);
extern void func_PMPSession(void);
extern void func_WmaDecoder(void);

const struct test winetest_testlist[] =
{
    { "DecoderClasses", func_DecoderClasses },
    { "DecoderEnum", func_DecoderEnum },
    { "DecoderSurfaces", func_DecoderSurfaces },
    { "PMPSession", func_PMPSession },
    { "WmaDecoder", func_WmaDecoder },
    { 0, 0 }
};
