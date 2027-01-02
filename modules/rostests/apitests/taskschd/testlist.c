#define STANDALONE
#include <apitest.h>

extern void func_Arguments(void);
extern void func_Dispatch(void);
extern void func_ExecXmlEmpty(void);
extern void func_RunTask(void);
extern void func_Triggers(void);

const struct test winetest_testlist[] =
{
    { "Arguments", func_Arguments },
    { "Dispatch", func_Dispatch },
    { "ExecXmlEmpty", func_ExecXmlEmpty },
    { "RunTask", func_RunTask },
    { "Triggers", func_Triggers },
    { 0, 0 }
};
