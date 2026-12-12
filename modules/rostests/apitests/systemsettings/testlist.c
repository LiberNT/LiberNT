#define STANDALONE
#include <apitest.h>

extern void func_AddAccountMembership(void);
extern void func_DefaultAppPage(void);
extern void func_ArrangeControl(void);
extern void func_ArrangeLayout(void);
extern void func_DisplayArrangement(void);
extern void func_RemoteDesktopPage(void);
extern void func_SettingsChoiceCommit(void);
extern void func_SettingsColdFocus(void);

const struct test winetest_testlist[] =
{
    { "AddAccountMembership", func_AddAccountMembership },
    { "DefaultAppPage", func_DefaultAppPage },
    { "ArrangeControl", func_ArrangeControl },
    { "ArrangeLayout", func_ArrangeLayout },
    { "DisplayArrangement", func_DisplayArrangement },
    { "RemoteDesktopPage", func_RemoteDesktopPage },
    { "SettingsChoiceCommit", func_SettingsChoiceCommit },
    { "SettingsColdFocus", func_SettingsColdFocus },
    { 0, 0 }
};
