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
host_extract(${CMAKE_CURRENT_BINARY_DIR}/install_format.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/setup/libernt/diskpage.c
    FUNCTIONS IsSystemPartitionEntry PlanSystemVolumeFormat DoFormatPartition ApplyInstallSelection)
foreach(profile IN ITEMS standard f2fs)
    add_executable(install_format_${profile} t_install_format.c ${CMAKE_CURRENT_BINARY_DIR}/install_format.h)
    target_include_directories(install_format_${profile} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME setup.install_format_${profile} COMMAND install_format_${profile})
endforeach()
target_compile_definitions(install_format_f2fs PRIVATE LIBERNT_DEFAULT_SYSTEM_FS="F2FS")

host_extract(${CMAKE_CURRENT_BINARY_DIR}/f2fs_provider.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/setup/lib/fsutil.c
    FUNCTIONS FormatF2fsProvider)
add_executable(setup_f2fs_provider t_f2fs_provider.c ${CMAKE_CURRENT_BINARY_DIR}/f2fs_provider.h)
target_include_directories(setup_f2fs_provider PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME setup.f2fs_provider COMMAND setup_f2fs_provider)


set(sm_init "${REACTOS_HOST_SOURCE_ROOT}/base/system/smss/sminit.c")
set(paging "${CMAKE_CURRENT_BINARY_DIR}/sm_paging.h")
set(partition "${CMAKE_CURRENT_BINARY_DIR}/sm_partition.h")
host_extract("${paging}" SOURCE "${sm_init}" FUNCTIONS SmpConfigureMemoryMgmt)
host_extract("${partition}" SOURCE "${sm_init}"
    BLOCKS "    /* Query the system partition */" "    /* Initialize the system partition string */")
add_executable(setup_sm_registry t_sm_registry.c "${paging}" "${partition}")
target_include_directories(setup_sm_registry PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME setup.sm_registry COMMAND setup_sm_registry)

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

set(update_check "${CMAKE_CURRENT_BINARY_DIR}/update_check.h")
host_extract("${update_check}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/base/setup/libernt/updagent.c"
    BLOCKS "typedef struct _UPDATE_INFO" "} UPDATE_INFO,"
    FUNCTIONS CheckForUpdate)
add_executable(setup_update_check t_update_check.c "${update_check}")
target_include_directories(setup_update_check PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME setup.update_check COMMAND setup_update_check)
