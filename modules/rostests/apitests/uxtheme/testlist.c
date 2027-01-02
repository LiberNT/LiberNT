
#define STANDALONE
#include <apitest.h>

extern void func_BufferedPaintClip(void);
extern void func_BufferedPaintFailure(void);
extern void func_BufferedPaintMirrored(void);
extern void func_BufferedPaintMono(void);
extern void func_BufferedPaintParams(void);
extern void func_BufferedPaintSetAlpha(void);
extern void func_ButtonTheme(void);
extern void func_CaptionGlyphs(void);
extern void func_ClassList(void);
extern void func_CaptionTitle(void);
extern void func_ClientCaptionButtons(void);
extern void func_ClientCaptionBorder(void);
extern void func_ThemeAnimations(void);
extern void func_ThemeChangePlates(void);
extern void func_ThemeChangeOrder(void);
extern void func_MirroredCaption(void);
extern void func_CloseThemeData(void);
extern void func_CompositedText(void);
extern void func_ColorPreference(void);
extern void func_CurrentThemeName(void);
extern void func_DarkModeSubApp(void);
extern void func_DrawThemeParentBackground(void);
extern void func_DrawThemeParentBackgroundEx(void);
extern void func_DwmCaptionButton(void);
extern void func_FrameMica(void);
extern void func_GetThemeBackgroundRegion(void);
extern void func_GetThemeMargins(void);
extern void func_GetThemeParseErrorInfo(void);
extern void func_CustomCaptionInset(void);
extern void func_MenuTheme(void);
extern void func_MenuPopup(void);
extern void func_NonClientActivate(void);
extern void func_NonClientBorder(void);
extern void func_NonClientCaption(void);
extern void func_ToolWindowCaption(void);
extern void func_ScreenCaption(void);
extern void func_NonClientFrameEdge(void);
extern void func_NonClientContentBackdrop(void);
extern void func_NonClientHitTest(void);
extern void func_ContextHelpCaption(void);
extern void func_PreferredAppMode(void);
extern void func_ScrollBarParent(void);
extern void func_SettingsBorderPaint(void);
extern void func_SettingsFrameSteady(void);
extern void func_TaskManagerFrameOptIn(void);
extern void func_SetThemeAppProperties(void);
extern void func_SetWindowTheme(void);
extern void func_StatusBarTheme(void);
extern void func_SystemStyleColors(void);
extern void func_TabPageParts(void);
extern void func_TextScaling(void);
extern void func_ThemeChangeRedraw(void);
extern void func_ThemeDpi(void);
extern void func_IsThemeBackgroundPartiallyTransparent(void);
extern void func_ThemeParts(void);
extern void func_ThemeReload(void);
extern void func_ThemeRendering(void);
extern void func_ThemeShellTransition(void);
extern void func_ThemeSysSize(void);

extern void func_PanningFeedback(void);
extern void func_WindowDcPixels(void);
const struct test winetest_testlist[] =
{
    { "BufferedPaintClip", func_BufferedPaintClip },
    { "BufferedPaintFailure", func_BufferedPaintFailure },
    { "BufferedPaintMirrored", func_BufferedPaintMirrored },
    { "BufferedPaintMono", func_BufferedPaintMono },
    { "BufferedPaintParams", func_BufferedPaintParams },
    { "BufferedPaintSetAlpha", func_BufferedPaintSetAlpha },
    { "ButtonTheme", func_ButtonTheme },
    { "CaptionGlyphs", func_CaptionGlyphs },
    { "ClassList", func_ClassList },
    { "CaptionTitle", func_CaptionTitle },
    { "ClientCaptionButtons", func_ClientCaptionButtons },
    { "ClientCaptionBorder", func_ClientCaptionBorder },
    { "ThemeAnimations", func_ThemeAnimations },
    { "ThemeChangePlates", func_ThemeChangePlates },
    { "ThemeChangeOrder", func_ThemeChangeOrder },
    { "MirroredCaption", func_MirroredCaption },
    { "CloseThemeData", func_CloseThemeData },
    { "CompositedText", func_CompositedText },
    { "ColorPreference", func_ColorPreference },
    { "CurrentThemeName", func_CurrentThemeName },
    { "DarkModeSubApp", func_DarkModeSubApp },
    { "FrameMica", func_FrameMica },
    { "DrawThemeParentBackground", func_DrawThemeParentBackground },
    { "DrawThemeParentBackgroundEx", func_DrawThemeParentBackgroundEx },
    { "DwmCaptionButton", func_DwmCaptionButton },
    { "GetThemeBackgroundRegion", func_GetThemeBackgroundRegion },
    { "GetThemeMargins", func_GetThemeMargins },
    { "GetThemeParseErrorInfo", func_GetThemeParseErrorInfo },
    { "CustomCaptionInset", func_CustomCaptionInset },
    { "MenuTheme", func_MenuTheme },
    { "MenuPopup", func_MenuPopup },
    { "NonClientActivate", func_NonClientActivate },
    { "NonClientBorder", func_NonClientBorder },
    { "NonClientCaption", func_NonClientCaption },
    { "ToolWindowCaption", func_ToolWindowCaption },
    { "ScreenCaption", func_ScreenCaption },
    { "NonClientFrameEdge", func_NonClientFrameEdge },
    { "NonClientContentBackdrop", func_NonClientContentBackdrop },
    { "NonClientHitTest", func_NonClientHitTest },
    { "ContextHelpCaption", func_ContextHelpCaption },
    { "PreferredAppMode", func_PreferredAppMode },
    { "ScrollBarParent", func_ScrollBarParent },
    { "SettingsBorderPaint", func_SettingsBorderPaint },
    { "SettingsFrameSteady", func_SettingsFrameSteady },
    { "TaskManagerFrameOptIn", func_TaskManagerFrameOptIn },
    { "SetWindowTheme", func_SetWindowTheme },
    { "StatusBarTheme", func_StatusBarTheme },
    { "SystemStyleColors", func_SystemStyleColors },
    { "TabPageParts", func_TabPageParts },
    { "TextScaling",    func_TextScaling },
    { "ThemeChangeRedraw", func_ThemeChangeRedraw },
    { "SetThemeAppProperties", func_SetThemeAppProperties },
    { "ThemeDpi", func_ThemeDpi },
    { "IsThemeBackgroundPartiallyTransparent", func_IsThemeBackgroundPartiallyTransparent },
    { "ThemeParts", func_ThemeParts },
    { "ThemeReload", func_ThemeReload },
    { "ThemeRendering", func_ThemeRendering },
    { "ThemeShellTransition", func_ThemeShellTransition },
    { "ThemeSysSize", func_ThemeSysSize },
    { "PanningFeedback", func_PanningFeedback },
    { "WindowDcPixels", func_WindowDcPixels },
    { 0, 0 }
};
