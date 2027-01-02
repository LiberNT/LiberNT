
list(APPEND SOURCE
    BufferedPaintClip.c
    BufferedPaintFailure.c
    BufferedPaintMirrored.c
    BufferedPaintMono.c
    BufferedPaintParams.c
    BufferedPaintSetAlpha.c
    ButtonTheme.c
    CaptionGlyphs.c
    ClientCaptionBorder.c
    ClientCaptionButtons.c
    ClassList.c
    CloseThemeData.c
    CompositedText.c
    ColorPreference.c
    CurrentThemeName.c
    DarkModeSubApp.c
    DrawThemeParentBackground.c
    DrawThemeParentBackgroundEx.c
    FrameMica.c
    GetThemeBackgroundRegion.c
    GetThemeMargins.c
    GetThemeParseErrorInfo.c
    MenuTheme.c
    NonClientBorder.c
    MirroredCaption.c
    NonClientCaption.c
    NonClientFrameEdge.c
    NonClientHitTest.c
    PanningFeedback.c
    PreferredAppMode.c
    ScrollBarParent.c
    SettingsBorderPaint.c
    SetWindowTheme.c
    StatusBarTheme.c
    SystemStyleColors.c
    TabPageParts.c
    TextScaling.c
    ThemeAnimations.c
    ThemeChangeRedraw.c
    ThemeDpi.c
    IsThemeBackgroundPartiallyTransparent.c
    ThemeParts.c
    SetThemeAppProperties.c
    ThemeReload.c
    ThemeRendering.c
    ThemeShellTransition.c
    ThemeSysSize.c
    ../include/msgtrace.c
    WindowDcPixels.c
    testlist.c)

add_executable(uxtheme_apitest ${SOURCE})
target_link_libraries(uxtheme_apitest wine uuid ${PSEH_LIB})
set_module_type(uxtheme_apitest win32cui)
add_importlibs(uxtheme_apitest uxtheme dwmapi comctl32 shell32 ole32 winmm user32 gdi32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET uxtheme_apitest)
