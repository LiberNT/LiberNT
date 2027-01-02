#define STANDALONE
#include <apitest.h>

extern void func_CustomChannel(void);
extern void func_NamedPipe(void);
extern void func_StreamReader(void);

const struct test winetest_testlist[] =
{
    { "CustomChannel", func_CustomChannel },
    { "NamedPipe", func_NamedPipe },
    { "StreamReader", func_StreamReader },
    { 0, 0 }
};
