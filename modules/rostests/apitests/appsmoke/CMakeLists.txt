

add_executable(appsmoke_apitest
    DwmSettingsRussian.c
    SettingsSidebarReselect.cpp
    claude_code.c
    d3dkmt.c
    display.c
    graphics.cpp
    opencl.c
    process.c
    shell.c
    sockets.c
    suite.c
    system.c
    taskdialog.c
    testlist.c)

target_include_directories(appsmoke_apitest PRIVATE
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/applications)
set_module_type(appsmoke_apitest win32cui)
target_link_libraries(appsmoke_apitest uuid cpprt atl_classes)
add_importlibs(appsmoke_apitest user32 gdi32 ws2_32 shell32 shlwapi comdlg32 ole32 oleaut32 advapi32 userenv msvcrt kernel32 ntdll)
add_rostests_file(TARGET appsmoke_apitest)
