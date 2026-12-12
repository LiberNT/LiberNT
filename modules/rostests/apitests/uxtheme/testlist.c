
#define STANDALONE
#include <apitest.h>

extern void func_ButtonTheme(void);
extern void func_CaptionGlyphs(void);
extern void func_ClassList(void);
extern void func_CloseThemeData(void);
extern void func_CaptionTracking(void);
extern void func_DesktopStyle(void);
extern void func_ColorPreference(void);
extern void func_DrawThemeParentBackground(void);
extern void func_DrawThemeParentBackgroundEx(void);
extern void func_DwmCaptionButton(void);
extern void func_GetThemeParseErrorInfo(void);
extern void func_CustomCaptionInset(void);
extern void func_MenuTheme(void);
extern void func_NonClientActivate(void);
extern void func_NonClientBorder(void);
extern void func_NonClientCaption(void);
extern void func_ToolWindowCaption(void);
extern void func_NonClientFrameEdge(void);
extern void func_NonClientContentBackdrop(void);
extern void func_NonClientHitTest(void);
extern void func_ContextHelpCaption(void);
extern void func_PreferredAppMode(void);
extern void func_SettingsBorderPaint(void);
extern void func_SettingsFrameSteady(void);
extern void func_TaskManagerFrameOptIn(void);
extern void func_SetThemeAppProperties(void);
extern void func_SetWindowTheme(void);
extern void func_WindowThemeAttribute(void);
extern void func_StatusBarTheme(void);
extern void func_TabPageParts(void);
extern void func_TextScaling(void);
extern void func_ThemeChangeRedraw(void);
extern void func_ThemeDpi(void);
extern void func_ThemeParts(void);
extern void func_ThemeRendering(void);
extern void func_ThemeShellTransition(void);
extern void func_ThemeSysSize(void);

extern void func_PanningFeedback(void);
const struct test winetest_testlist[] =
{
    { "ButtonTheme", func_ButtonTheme },
    { "CaptionGlyphs", func_CaptionGlyphs },
    { "ClassList", func_ClassList },
    { "CloseThemeData", func_CloseThemeData },
    { "CaptionTracking", func_CaptionTracking },
    { "DesktopStyle", func_DesktopStyle },
    { "ColorPreference", func_ColorPreference },
    { "DrawThemeParentBackground", func_DrawThemeParentBackground },
    { "DrawThemeParentBackgroundEx", func_DrawThemeParentBackgroundEx },
    { "DwmCaptionButton", func_DwmCaptionButton },
    { "GetThemeParseErrorInfo", func_GetThemeParseErrorInfo },
    { "CustomCaptionInset", func_CustomCaptionInset },
    { "MenuTheme", func_MenuTheme },
    { "NonClientActivate", func_NonClientActivate },
    { "NonClientBorder", func_NonClientBorder },
    { "NonClientCaption", func_NonClientCaption },
    { "ToolWindowCaption", func_ToolWindowCaption },
    { "NonClientFrameEdge", func_NonClientFrameEdge },
    { "NonClientContentBackdrop", func_NonClientContentBackdrop },
    { "NonClientHitTest", func_NonClientHitTest },
    { "ContextHelpCaption", func_ContextHelpCaption },
    { "PreferredAppMode", func_PreferredAppMode },
    { "SettingsBorderPaint", func_SettingsBorderPaint },
    { "SettingsFrameSteady", func_SettingsFrameSteady },
    { "TaskManagerFrameOptIn", func_TaskManagerFrameOptIn },
    { "SetWindowTheme", func_SetWindowTheme },
    { "WindowThemeAttribute", func_WindowThemeAttribute },
    { "StatusBarTheme", func_StatusBarTheme },
    { "TabPageParts", func_TabPageParts },
    { "TextScaling",    func_TextScaling },
    { "ThemeChangeRedraw", func_ThemeChangeRedraw },
    { "SetThemeAppProperties", func_SetThemeAppProperties },
    { "ThemeDpi", func_ThemeDpi },
    { "ThemeParts", func_ThemeParts },
    { "ThemeRendering", func_ThemeRendering },
    { "ThemeShellTransition", func_ThemeShellTransition },
    { "ThemeSysSize", func_ThemeSysSize },
    { "PanningFeedback", func_PanningFeedback },
    { 0, 0 }
};
