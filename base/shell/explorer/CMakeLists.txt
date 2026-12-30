PROJECT(SHELL)

if(DBG)
    add_definitions(-D_DEBUG=1) # CORE-17505
endif()

list(APPEND SOURCE
    appbar.cpp
    host/autostart.cpp
    host/desktophost.cpp
    host/main.cpp
    host/services.cpp
    host/taskbarprefs.cpp
    kickoff.cpp
    plasmaaudio.cpp
    plasmabluetooth.cpp
    plasmaclock.cpp
    plasmanetwork.cpp
    plasmanotify.cpp
    plasmapower.cpp
    plasmamedia.cpp
    plasmastyle.cpp
    plasmatoast.cpp
    plasmatray.cpp
    quicklinks.cpp
    startbutton.cpp
    taskicon.cpp
    startmnu2.cpp
    startmnusearch.cpp
    startmnusearchengine.cpp
    syspager.cpp
    taskband.cpp
    taskbarpin.cpp
    taskswnd.cpp
    tbsite.cpp
    trayclock.cpp
    traydeskbtn.cpp
    trayflyouts.cpp
    trayntfy.cpp
    traywnd.cpp
    util.cpp
    precomp.h)

file(GLOB explorer_rc_deps res/*.*)
add_rc_deps(explorer.rc ${explorer_rc_deps}
    ${LIBERNT_SOURCE_DIR}/media/graphics/start-button/default.png
    ${LIBERNT_SOURCE_DIR}/media/graphics/start-button/hover.png
    ${LIBERNT_SOURCE_DIR}/media/graphics/start-button/pressed.png
    ${LIBERNT_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_1.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_2.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_3.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_4.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_x.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_warn.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/netshell/res/tray/wired.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_0.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_1.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_2.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_3.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_mute.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/stobject/resources/tray/classic/speaker.ico
    ${LIBERNT_SOURCE_DIR}/dll/shellext/stobject/resources/tray/classic/speaker_mute.ico)
add_executable(explorer ${SOURCE} explorer.rc)
target_link_libraries(explorer shellframe win32ksys uuid wine cpprt atl_classes)
set_module_type(explorer win32gui UNICODE)
add_importlibs(explorer setupapi advapi32 gdi32 gdiplus user32 comctl32 ole32 oleaut32 shell32 explorerframe shlwapi shdocvw version uxtheme dwmapi winmm iphlpapi powrprof msvcrt kernel32 ntdll)
add_delay_importlibs(explorer msi)
add_pch(explorer precomp.h SOURCE)
add_cd_file(TARGET explorer DESTINATION libernt FOR all)
