#define STANDALONE
#include <apitest.h>

extern void func_DisplayProfile(void);
extern void func_InstallProfileName(void);
extern void func_PerUserProfiles(void);
extern void func_ProfileSize(void);
extern void func_WcsEnumProfiles(void);

const struct test winetest_testlist[] =
{
    { "DisplayProfile", func_DisplayProfile },
    { "InstallProfileName", func_InstallProfileName },
    { "PerUserProfiles", func_PerUserProfiles },
    { "ProfileSize", func_ProfileSize },
    { "WcsEnumProfiles", func_WcsEnumProfiles },
    { 0, 0 }
};
