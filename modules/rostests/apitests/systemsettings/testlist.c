#define STANDALONE
#include <apitest.h>

extern void func_AddAccountMembership(void);
extern void func_RemoteDesktopPage(void);
extern void func_SettingsChoiceCommit(void);
extern void func_SettingsColdFocus(void);
extern void func_ThemeChoice(void);

const struct test winetest_testlist[] =
{
    { "AddAccountMembership", func_AddAccountMembership },
    { "RemoteDesktopPage", func_RemoteDesktopPage },
    { "SettingsChoiceCommit", func_SettingsChoiceCommit },
    { "SettingsColdFocus", func_SettingsColdFocus },
    { "ThemeChoice", func_ThemeChoice },
    { 0, 0 }
};
