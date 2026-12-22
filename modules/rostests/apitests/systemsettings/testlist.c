#define STANDALONE
#include <apitest.h>

extern void func_AddAccountMembership(void);
extern void func_DefaultAppPage(void);
extern void func_DefaultFileChoice(void);
extern void func_BackgroundGallery(void);
extern void func_BootloaderPage(void);
extern void func_ChoiceWheel(void);
extern void func_ContentScrollBar(void);
extern void func_InputPrompt(void);
extern void func_InstalledApps(void);
extern void func_InstalledAppIcon(void);
extern void func_InstalledAppLink(void);
extern void func_AppWatch(void);
extern void func_LanguagePage(void);
extern void func_ArrangeControl(void);
extern void func_ArrangeLayout(void);
extern void func_DisplayArrangement(void);
extern void func_EaseOfAccessLink(void);
extern void func_PageScroll(void);
extern void func_RemoteDesktopPage(void);
extern void func_ScrollMotion(void);
extern void func_ServersPage(void);
extern void func_SettingsCaption(void);
extern void func_ThemeRepaint(void);
extern void func_SettingsBroadcast(void);
extern void func_SettingsChoiceCommit(void);
extern void func_SettingsChrome(void);
extern void func_SettingsColdFocus(void);
extern void func_SettingsCrumbs(void);
extern void func_SettingsGlassBand(void);
extern void func_SettingsGlassText(void);
extern void func_SettingsDefaultBand(void);
extern void func_SettingsEarzuText(void);
extern void func_SettingsEnterKey(void);
extern void func_SettingsHero(void);
extern void func_SettingsControls(void);
extern void func_SettingsNavSelection(void);
extern void func_SettingsNavText(void);
extern void func_SettingsNetwork(void);
extern void func_SettingsRows(void);
extern void func_SettingsShadow(void);
extern void func_ThemeChoice(void);
extern void func_ThemeParts(void);
extern void func_ThemePick(void);
extern void func_ThemeSysColors(void);
extern void func_ThemeAccent(void);
extern void func_SystemPage(void);

const struct test winetest_testlist[] =
{
    { "AddAccountMembership", func_AddAccountMembership },
    { "DefaultAppPage", func_DefaultAppPage },
    { "DefaultFileChoice", func_DefaultFileChoice },
    { "BackgroundGallery", func_BackgroundGallery },
    { "BootloaderPage", func_BootloaderPage },
    { "ChoiceWheel", func_ChoiceWheel },
    { "ContentScrollBar", func_ContentScrollBar },
    { "InputPrompt", func_InputPrompt },
    { "InstalledApps", func_InstalledApps },
    { "InstalledAppIcon", func_InstalledAppIcon },
    { "InstalledAppLink", func_InstalledAppLink },
    { "AppWatch", func_AppWatch },
    { "LanguagePage", func_LanguagePage },
    { "ArrangeControl", func_ArrangeControl },
    { "ArrangeLayout", func_ArrangeLayout },
    { "DisplayArrangement", func_DisplayArrangement },
    { "EaseOfAccessLink", func_EaseOfAccessLink },
    { "PageScroll", func_PageScroll },
    { "RemoteDesktopPage", func_RemoteDesktopPage },
    { "ScrollMotion", func_ScrollMotion },
    { "ServersPage", func_ServersPage },
    { "SettingsCaption", func_SettingsCaption },
    { "ThemeRepaint", func_ThemeRepaint },
    { "SettingsBroadcast", func_SettingsBroadcast },
    { "SettingsChoiceCommit", func_SettingsChoiceCommit },
    { "SettingsChrome", func_SettingsChrome },
    { "SettingsColdFocus", func_SettingsColdFocus },
    { "SettingsCrumbs", func_SettingsCrumbs },
    { "SettingsGlassBand", func_SettingsGlassBand },
    { "SettingsGlassText", func_SettingsGlassText },
    { "SettingsDefaultBand", func_SettingsDefaultBand },
    { "SettingsEarzuText", func_SettingsEarzuText },
    { "SettingsEnterKey", func_SettingsEnterKey },
    { "SettingsHero", func_SettingsHero },
    { "SettingsControls", func_SettingsControls },
    { "SettingsNavSelection", func_SettingsNavSelection },
    { "SettingsNavText", func_SettingsNavText },
    { "SettingsNetwork", func_SettingsNetwork },
    { "SettingsRows", func_SettingsRows },
    { "SettingsShadow", func_SettingsShadow },
    { "ThemeChoice", func_ThemeChoice },
    { "ThemeParts", func_ThemeParts },
    { "ThemePick", func_ThemePick },
    { "ThemeSysColors", func_ThemeSysColors },
    { "ThemeAccent", func_ThemeAccent },
    { "SystemPage", func_SystemPage },
    { 0, 0 }
};
