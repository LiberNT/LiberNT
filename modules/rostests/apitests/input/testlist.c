#define STANDALONE
#include <apitest.h>

extern void func_layout_or_tip(void);
extern void func_tip_profile(void);
extern void func_InstalledLayouts(void);
extern void func_DeleteLoops(void);

const struct test winetest_testlist[] =
{
    { "layout_or_tip", func_layout_or_tip },
    { "tip_profile", func_tip_profile },
    { "InstalledLayouts", func_InstalledLayouts },
    { "DeleteLoops", func_DeleteLoops },
    { 0, 0 }
};
