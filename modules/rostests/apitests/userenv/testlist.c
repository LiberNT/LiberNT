
#define STANDALONE
#include <apitest.h>

extern void func_CreateEnvironmentBlock(void);
extern void func_CriticalPolicySection(void);
extern void func_DeleteProfile(void);
extern void func_DeleteProfileDeep(void);
extern void func_GetProfileDirs(void);
extern void func_LoadUserProfile(void);
extern void func_Ordinals(void);
extern void func_ProfileCreation(void);
extern void func_SystemProfileLocalLow(void);
extern void func_UserPath(void);

const struct test winetest_testlist[] =
{
    { "CreateEnvironmentBlock", func_CreateEnvironmentBlock },
    { "CriticalPolicySection", func_CriticalPolicySection },
    { "DeleteProfile", func_DeleteProfile },
    { "DeleteProfileDeep", func_DeleteProfileDeep },
    { "GetProfileDirs", func_GetProfileDirs },
    { "LoadUserProfile", func_LoadUserProfile },
    { "Ordinals", func_Ordinals },
    { "ProfileCreation", func_ProfileCreation },
    { "SystemProfileLocalLow", func_SystemProfileLocalLow },
    { "UserPath", func_UserPath },
    { 0, 0 }
};
