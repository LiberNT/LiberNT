
#define STANDALONE
#include <apitest.h>

extern void func_BatteriesPresent(void);
extern void func_EnergySaver(void);
extern void func_HibernateFileCleanup(void);
extern void func_HibernateUnsupported(void);
extern void func_PlatformRole(void);
extern void func_power(void);
extern void func_power_profile(void);
extern void func_PowerCfgTool(void);
extern void func_PowerNotification(void);
extern void func_PowerOverlay(void);
extern void func_PowerRequest(void);
extern void func_PowerScheme(void);
extern void func_SettingAttributes(void);
extern void func_SettingDefinition(void);
extern void func_SettingValueLevels(void);
extern void func_SystemPowerInformation(void);
extern void func_ThermalControl(void);
extern void func_ThermalEvent(void);

const struct test winetest_testlist[] =
{
    { "BatteriesPresent", func_BatteriesPresent },
    { "EnergySaver", func_EnergySaver },
    { "HibernateFileCleanup", func_HibernateFileCleanup },
    { "HibernateUnsupported", func_HibernateUnsupported },
    { "PlatformRole", func_PlatformRole },
    { "power", func_power },
    { "power_profile", func_power_profile },
    { "PowerCfgTool", func_PowerCfgTool },
    { "PowerNotification", func_PowerNotification },
    { "PowerOverlay", func_PowerOverlay },
    { "PowerRequest", func_PowerRequest },
    { "PowerScheme", func_PowerScheme },
    { "SettingAttributes", func_SettingAttributes },
    { "SettingDefinition", func_SettingDefinition },
    { "SettingValueLevels", func_SettingValueLevels },
    { "SystemPowerInformation", func_SystemPowerInformation },
    { "ThermalControl", func_ThermalControl },
    { "ThermalEvent", func_ThermalEvent },
    { 0, 0 }
};
