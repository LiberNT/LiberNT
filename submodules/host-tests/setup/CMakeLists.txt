host_c_test(NAME setup.body_font SOURCE t_body_font.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.sound_scheme SOURCE t_sound_scheme.c COMPONENT syssetup DEFINES "SOURCE_ROOT=\"${REACTOS_HOST_SOURCE_ROOT}\"")
host_c_test(NAME setup.live_startup_sound SOURCE t_live_startup_sound.c COMPONENT winlogon)
host_c_test(NAME setup.retired_screen_saver SOURCE t_retired_screen_saver.c COMPONENT winlogon)
host_c_test(NAME setup.compositor_start SOURCE t_compositor_start.c COMPONENT winlogon)
host_c_test(NAME setup.volatile_appdata SOURCE t_volatile_appdata.c COMPONENT winlogon)
host_c_test(NAME setup.windows_license SOURCE t_windows_license.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.efi_drivers SOURCE t_efi_drivers.c COMPONENT setuplib_static)
host_c_test(NAME setup.component_list SOURCE t_component_list.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.dotnet_choice SOURCE t_dotnet_choice.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.publisher_terms SOURCE t_publisher_terms.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.component_requires SOURCE t_component_requires.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.live_boot_ok SOURCE t_live_boot_ok.c COMPONENT winlogon)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/live_setup_head.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/syssetup/install.c
    BLOCKS "#include \"precomp.h\"" "#include \"precomp.h\"")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/live_setup_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/syssetup/install.c
    FUNCTIONS InstallLiveCD)
host_c_test(NAME setup.live_setup_result SOURCE t_live_setup_result.c COMPONENT syssetup INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/live_setup_head.h ${CMAKE_CURRENT_BINARY_DIR}/live_setup_code.h)
host_c_test(NAME setup.system_profile_owner SOURCE t_system_profile_owner.c COMPONENT userenv)
host_c_test(NAME setup.legacy_admin_profile SOURCE t_legacy_admin_profile.c COMPONENT userenv)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/uninstall_oem.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/setupapi/misc.c
    FUNCTIONS SetupUninstallOEMInfW)
host_c_test(NAME setup.inf_detach SOURCE t_inf_detach.c COMPONENT setupapi INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/uninstall_oem.h)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/tip_sync_types.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/setup/libernt/oobe.c
    BLOCKS "#define OOBE_DEFAULT_HIVE" "#define OOBE_DEFAULT_HIVE"
           "#define ILOT_DEFPROFILE" "typedef BOOL (WINAPI *PFN_INSTALLLAYOUTORTIPUSERREG)"
           "typedef struct _CHOICE_LIST" "} CHOICE_LIST")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/tip_sync.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/setup/libernt/oobe.c
    FUNCTIONS EnsureDisplayLanguageInUserProfile ApplyInputPlanToHive ChoiceListContainsId SyncNewTipToHive SyncNewlyInstalledTips)
host_c_test(NAME setup.tip_sync SOURCE t_tip_sync.c COMPONENT oobe
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/tip_sync_types.h ${CMAKE_CURRENT_BINARY_DIR}/tip_sync.h)
