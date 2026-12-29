host_c_test(NAME setup.body_font SOURCE t_body_font.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.sound_scheme SOURCE t_sound_scheme.c COMPONENT syssetup DEFINES "SOURCE_ROOT=\"${REACTOS_HOST_SOURCE_ROOT}\"")
host_c_test(NAME setup.live_startup_sound SOURCE t_live_startup_sound.c COMPONENT winlogon)
host_c_test(NAME setup.retired_screen_saver SOURCE t_retired_screen_saver.c COMPONENT winlogon)
host_c_test(NAME setup.volatile_appdata SOURCE t_volatile_appdata.c COMPONENT winlogon)
host_c_test(NAME setup.windows_license SOURCE t_windows_license.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.efi_drivers SOURCE t_efi_drivers.c COMPONENT setuplib_static)
host_c_test(NAME setup.unicode_codepage SOURCE t_unicode_codepage.c COMPONENT setuplib_static
    DEFINES LANGUAGE_EN_US LANGUAGE_RU_RU LANGUAGE_HY_AM LANGUAGE_KA_GE LANGUAGE_BN_IN LANGUAGE_TA_IN LANGUAGE_KOK_IN)
host_c_test(NAME setup.component_list SOURCE t_component_list.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.dotnet_choice SOURCE t_dotnet_choice.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.live_boot_ok SOURCE t_live_boot_ok.c COMPONENT winlogon)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/live_setup_head.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/syssetup/install.c
    BLOCKS "#include \"precomp.h\"" "#include \"precomp.h\"")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/live_setup_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/syssetup/install.c
    FUNCTIONS InstallLiveCD)
host_c_test(NAME setup.live_setup_result SOURCE t_live_setup_result.c COMPONENT syssetup INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/live_setup_head.h ${CMAKE_CURRENT_BINARY_DIR}/live_setup_code.h)
host_c_test(NAME setup.system_profile_owner SOURCE t_system_profile_owner.c COMPONENT userenv)
host_c_test(NAME setup.legacy_admin_profile SOURCE t_legacy_admin_profile.c COMPONENT userenv)
