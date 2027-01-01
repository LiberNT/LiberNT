#define STANDALONE
#include <apitest.h>

extern void func_contracts(void);
extern void func_gestures(void);
extern void func_inertia(void);
extern void func_torture(void);

const struct test winetest_testlist[] =
{
    { "contracts", func_contracts },
    { "gestures", func_gestures },
    { "inertia", func_inertia },
    { "torture", func_torture },
    { 0, 0 }
};
