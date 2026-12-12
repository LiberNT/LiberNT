
list(APPEND SOURCE
    AddAccountMembership.c
    DefaultAppPage.c
    ArrangeControl.c
    ArrangeLayout.c
    DisplayArrangement.c
    RemoteDesktopPage.c
    SettingsChoiceCommit.c
    SettingsColdFocus.c
    testlist.c
    ${REACTOS_SOURCE_DIR}/base/applications/systemsettings/arrangectl.c)

add_executable(systemsettings_apitest ${SOURCE})
target_link_libraries(systemsettings_apitest wine)
set_module_type(systemsettings_apitest win32cui)
add_importlibs(systemsettings_apitest advapi32 gdi32 ole32 oleaut32 user32 msvcrt kernel32 netapi32)
add_rostests_file(TARGET systemsettings_apitest)

add_executable(contrast_palette_probe contrast_palette_probe.c)
set_module_type(contrast_palette_probe win32cui)
add_importlibs(contrast_palette_probe user32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET contrast_palette_probe)
