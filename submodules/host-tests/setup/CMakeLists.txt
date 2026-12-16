host_c_test(NAME setup.body_font SOURCE t_body_font.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.sound_scheme SOURCE t_sound_scheme.c COMPONENT syssetup DEFINES "SOURCE_ROOT=\"${REACTOS_HOST_SOURCE_ROOT}\"")
host_c_test(NAME setup.live_startup_sound SOURCE t_live_startup_sound.c COMPONENT winlogon)
host_c_test(NAME setup.windows_license SOURCE t_windows_license.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
