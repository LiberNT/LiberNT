#define STANDALONE
#include <apitest.h>

extern void func_Iso(void);
extern void func_ShellMount(void);
extern void func_VolumeBroadcast(void);

const struct test winetest_testlist[] =
{
    { "Iso", func_Iso },
    { "ShellMount", func_ShellMount },
    { "VolumeBroadcast", func_VolumeBroadcast },
    { 0, 0 }
};
