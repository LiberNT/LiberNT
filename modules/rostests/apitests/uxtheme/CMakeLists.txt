
list(APPEND SOURCE
    ButtonTheme.c
    CaptionGlyphs.c
    ClassList.c
    CloseThemeData.c
    CaptionTracking.c
    DesktopStyle.c
    ColorPreference.c
    DrawThemeParentBackground.c
    DrawThemeParentBackgroundEx.c
    GetThemeParseErrorInfo.c
    MenuTheme.c
    NonClientBorder.c
    NonClientCaption.c
    NonClientFrameEdge.c
    NonClientHitTest.c
    PanningFeedback.c
    PreferredAppMode.c
    SettingsBorderPaint.c
    SetWindowTheme.c
    StatusBarTheme.c
    TabPageParts.c
    TextScaling.c
    ThemeChangeRedraw.c
    ThemeDpi.c
    ThemeParts.c
    SetThemeAppProperties.c
    ThemeRendering.c
    ThemeShellTransition.c
    ThemeSysSize.c
    ../include/msgtrace.c
    testlist.c)

add_executable(uxtheme_apitest ${SOURCE})
target_link_libraries(uxtheme_apitest wine ${PSEH_LIB})
set_module_type(uxtheme_apitest win32cui)
add_importlibs(uxtheme_apitest uxtheme dwmapi comctl32 user32 gdi32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET uxtheme_apitest)
