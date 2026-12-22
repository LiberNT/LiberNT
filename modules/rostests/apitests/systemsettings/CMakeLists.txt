
list(APPEND SOURCE
    AddAccountMembership.c
    Backdrop.c
    DefaultAppPage.c
    DefaultFileChoice.cpp
    BackgroundGallery.c
    BootloaderPage.c
    ContentScrollBar.c
    InputPrompt.c
    InstalledApps.c
    InstalledAppIcon.cpp
    ArrangeControl.c
    ArrangeLayout.c
    DisplayArrangement.c
    EaseOfAccessLink.c
    PageScroll.c
    RemoteDesktopPage.c
    ScrollMotion.c
    ServersPage.c
    SettingsBroadcast.c
    SettingsChoiceCommit.c
    SettingsChrome.c
    SettingsColdFocus.c
    SettingsEarzuText.c
    SettingsEnterKey.c
    SettingsGlassBand.c
    SettingsControls.c
    SettingsNavText.c
    SettingsRows.c
    SettingsShadow.cpp
    SystemPage.c
    SystemPagePower.c
    ThemeChoice.c
    ThemeParts.c
    ThemePick.c
    testlist.c
    ${REACTOS_SOURCE_DIR}/base/applications/systemsettings/arrangectl.c
    ${REACTOS_SOURCE_DIR}/base/applications/systemsettings/arrangeacc.c)

add_executable(systemsettings_apitest ${SOURCE})
target_include_directories(systemsettings_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/shell/shellframe
                           ${REACTOS_SOURCE_DIR}/base/applications
                           ${REACTOS_SOURCE_DIR}/base/applications/systemsettings
                           ${REACTOS_SOURCE_DIR}/subsystems/win/win32k)
target_link_libraries(systemsettings_apitest wine uuid cppstl cpprt)
set_module_type(systemsettings_apitest win32cui)
add_importlibs(systemsettings_apitest msi mpr advapi32 ole32 oleacc oleaut32 user32 gdi32 comctl32 shell32 shlwapi powrprof uxtheme dwmapi msvcrt kernel32 netapi32)
add_rostests_file(TARGET systemsettings_apitest)

add_executable(contrast_palette_probe contrast_palette_probe.c)
set_module_type(contrast_palette_probe win32cui)
add_importlibs(contrast_palette_probe user32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET contrast_palette_probe)
