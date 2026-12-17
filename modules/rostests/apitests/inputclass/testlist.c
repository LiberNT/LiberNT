#define STANDALONE
#include <apitest.h>

extern void func_KbdclassRefusedConnect(void);
extern void func_MouclassRefusedConnect(void);

const struct test winetest_testlist[] =
{
    { "KbdclassRefusedConnect", func_KbdclassRefusedConnect },
    { "MouclassRefusedConnect", func_MouclassRefusedConnect },
    { 0, 0 }
};
