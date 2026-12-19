#define STANDALONE
#include <apitest.h>

extern void func_recognition(void);
extern void func_services(void);
extern void func_transliteration(void);

const struct test winetest_testlist[] =
{
    { "recognition", func_recognition },
    { "services", func_services },
    { "transliteration", func_transliteration },
    { 0, 0 }
};
