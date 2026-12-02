#define STANDALONE
#include <apitest.h>

extern void func_DisconnectedSession(void);
extern void func_NewSessionAdapter(void);
extern void func_StartSession(void);

const struct test winetest_testlist[] =
{
    { "DisconnectedSession", func_DisconnectedSession },
    { "NewSessionAdapter", func_NewSessionAdapter },
    { "StartSession", func_StartSession },
    { 0, 0 }
};
