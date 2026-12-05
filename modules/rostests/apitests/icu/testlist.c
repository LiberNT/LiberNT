#define STANDALONE
#include <apitest.h>

extern void func_converter(void);
extern void func_converter_metadata(void);
extern void func_forward(void);
extern void func_ustring(void);

const struct test winetest_testlist[] =
{
    { "converter", func_converter },
    { "converter_metadata", func_converter_metadata },
    { "forward", func_forward },
    { "ustring", func_ustring },
    { 0, 0 }
};
