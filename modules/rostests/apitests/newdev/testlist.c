#define STANDALONE
#include <apitest.h>

extern void func_InstallDriverRestart(void);
extern void func_protocol(void);
extern void func_UninstallDriver(void);
extern void func_UpdateDriver(void);
extern void func_UpdateDriverRanking(void);
extern void func_TpmIntelIdMatching(void);

const struct test winetest_testlist[] =
{
    { "InstallDriverRestart", func_InstallDriverRestart },
    { "protocol", func_protocol },
    { "UninstallDriver", func_UninstallDriver },
    { "UpdateDriver", func_UpdateDriver },
    { "UpdateDriverRanking", func_UpdateDriverRanking },
    { "TpmIntelIdMatching", func_TpmIntelIdMatching },
    { 0, 0 }
};
