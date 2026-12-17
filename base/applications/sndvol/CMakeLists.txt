
add_rc_deps(sndvol.rc
    ${CMAKE_CURRENT_SOURCE_DIR}/sndvol.exe.manifest
    ${CMAKE_CURRENT_SOURCE_DIR}/res/sndvol.ico
    ${REACTOS_SOURCE_DIR}/dll/cpl/mmsys/resources/speaker.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_2.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_mute.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_2_light.ico
    ${REACTOS_SOURCE_DIR}/dll/shellext/stobject/resources/tray/speaker_mute_light.ico)
add_executable(sndvol sndvol.c sessions.c sndvol.rc)
set_module_type(sndvol win32gui UNICODE)
set_target_properties(sndvol PROPERTIES OUTPUT_NAME "SndVol")
target_link_libraries(sndvol uuid)
add_importlibs(sndvol comctl32 shell32 shlwapi ole32 version gdi32 user32 msvcrt kernel32)
add_cd_file(TARGET sndvol DESTINATION reactos/system32 FOR all)
