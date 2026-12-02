#define STANDALONE
#include <apitest.h>

extern void func_CrossSessionAtoms(void);
extern void func_DisconnectedSession(void);
extern void func_LogonEnds(void);
extern void func_NewSessionAdapter(void);
extern void func_StartSession(void);

const struct test winetest_testlist[] =
{
    { "CrossSessionAtoms", func_CrossSessionAtoms },
    { "DisconnectedSession", func_DisconnectedSession },
    { "LogonEnds", func_LogonEnds },
    { "NewSessionAdapter", func_NewSessionAdapter },
    { "StartSession", func_StartSession },
    { 0, 0 }
};
