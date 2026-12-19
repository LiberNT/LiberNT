#define STANDALONE
#include <apitest.h>

extern void func_GuardRect(void);
extern void func_TextInput(void);

const struct test winetest_testlist[] =
{
    { "GuardRect", func_GuardRect },
    { "TextInput", func_TextInput },

    { 0, 0 }
};
