
list(APPEND SOURCE
    main.cpp
    util.cpp
    page_system.cpp
    arrangectl.c
    arrangeacc.c
    scrollmotion.c
    scrollpage.c
    page_sound.cpp
    page_devices.cpp
    page_network.cpp
    networkview.cpp
    page_servers.cpp
    page_personal.cpp
    page_apps.cpp
    page_accounts.cpp
    page_language.cpp
    page_time.cpp
    page_misc.cpp
    pointer.cpp
    bootloader.cpp
    ${LIBERNT_SOURCE_DIR}/base/system/dwm/settings.c)

if(ENABLE_RDPSERVER)
    if(NOT RDPSERVER_FROM_SOURCE)
        include(${LIBERNT_SOURCE_DIR}/submodules/rdpserver-payload.cmake)
    endif()
    if(RDPSERVER_FROM_SOURCE OR RDPSERVER_PAYLOAD_ROOT)
        list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/base/services/rdpserver/openh264.c)
        set(_systemsettings_openh264 TRUE)
    endif()
endif()

file(GLOB systemsettings_rc_deps res/*.* lang/*.rc)
add_rc_deps(systemsettings.rc ${systemsettings_rc_deps})
add_executable(systemsettings ${SOURCE} systemsettings.rc)
target_include_directories(systemsettings PRIVATE ${LIBERNT_SOURCE_DIR}/subsystems/win/win32k)
set_target_properties(systemsettings PROPERTIES OUTPUT_NAME "SystemSettings")
set_property(TARGET systemsettings PROPERTY CXX_STANDARD 17)
set_property(TARGET systemsettings PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(systemsettings PRIVATE ${LIBERNT_SOURCE_DIR}/base/system/dwm)
target_include_directories(systemsettings PRIVATE ${LIBERNT_SOURCE_DIR}/base/services/smbc)
set_module_type(systemsettings win32gui UNICODE)
if(MSVC)
    set_target_cpp_properties(systemsettings WITH_EXCEPTIONS)
endif()
target_link_libraries(systemsettings shellframe win32ksys cppstl cpprt uuid)
if(_systemsettings_openh264)
    target_compile_definitions(systemsettings PRIVATE SYSTEMSETTINGS_OPENH264)
    target_include_directories(systemsettings PRIVATE ${LIBERNT_SOURCE_DIR}/base/services/rdpserver)
    target_link_libraries(systemsettings bzip2)
endif()
add_importlibs(systemsettings msi advapi32 user32 gdi32 gdiplus shell32 shlwapi comctl32 comdlg32 dwmapi uxtheme ole32 oleacc
               oleaut32 secur32 netapi32 samlib powrprof wlanapi iphlpapi ws2_32 wininet bluetoothapis bthprops setupapi cfgmgr32 winspool winmm mpr
               version bcrypt winhttp msvcrt kernel32 ntdll)
add_cd_file(TARGET systemsettings DESTINATION libernt/ImmersiveControlPanel FOR all)
