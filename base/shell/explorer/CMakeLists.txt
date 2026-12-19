PROJECT(SHELL)

if(DBG)
    add_definitions(-D_DEBUG=1) # CORE-17505
endif()

list(APPEND SOURCE
    appbar.cpp
    desktop.cpp
    explorer.cpp
    kickoff.cpp
    notifyiconscust.cpp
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
    rshell.cpp
    settings.cpp
    shellservice.cpp
    startbutton.cpp
    taskicon.cpp
    startctxmnu.cpp
    startmnu.cpp
    startmnu2.cpp
    startmnucust.cpp
    startmnusite.cpp
    startup.cpp
    syspager.cpp
    taskband.cpp
    taskbarpin.cpp
    taskswnd.cpp
    tbsite.cpp
    trayclock.cpp
    traydeskbtn.cpp
    trayflyouts.cpp
    trayntfy.cpp
    trayprop.cpp
    traywnd.cpp
    util.cpp
    precomp.h)

file(GLOB explorer_rc_deps res/*.*)
add_rc_deps(explorer.rc ${explorer_rc_deps}
    ${REACTOS_SOURCE_DIR}/media/graphics/start-button/default.png
    ${REACTOS_SOURCE_DIR}/media/graphics/start-button/hover.png
    ${REACTOS_SOURCE_DIR}/media/graphics/start-button/pressed.png
    ${REACTOS_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_1.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_2.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_3.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_4.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_x.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/netshell/res/tray/wifi_warn.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/netshell/res/tray/wired.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_0.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_1.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_2.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_3.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_mute.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/classic/speaker.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/classic/speaker_mute.ico)
add_executable(explorer ${SOURCE} explorer.rc)
target_link_libraries(explorer shellframe win32ksys uuid wine cpprt atl_classes)
set_module_type(explorer win32gui UNICODE)
add_importlibs(explorer setupapi advapi32 gdi32 gdiplus user32 comctl32 ole32 oleaut32 shell32 explorerframe shlwapi shdocvw version uxtheme dwmapi winmm iphlpapi powrprof msvcrt kernel32 ntdll)
add_pch(explorer precomp.h SOURCE)
add_cd_file(TARGET explorer DESTINATION reactos FOR all)
