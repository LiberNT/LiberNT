host_c_test(NAME setup.body_font SOURCE t_body_font.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.sound_scheme SOURCE t_sound_scheme.c COMPONENT syssetup DEFINES "SOURCE_ROOT=\"${LIBERNT_HOST_SOURCE_ROOT}\"")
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

set(sm_init "${LIBERNT_HOST_SOURCE_ROOT}/base/system/smss/sminit.c")
set(paging "${CMAKE_CURRENT_BINARY_DIR}/sm_paging.h")
set(partition "${CMAKE_CURRENT_BINARY_DIR}/sm_partition.h")
host_extract("${paging}" SOURCE "${sm_init}" FUNCTIONS SmpConfigureMemoryMgmt)
host_extract("${partition}" SOURCE "${sm_init}"
    BLOCKS "    /* Query the system partition */" "    /* Initialize the system partition string */")
add_executable(setup_sm_registry t_sm_registry.c "${paging}" "${partition}")
target_include_directories(setup_sm_registry PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME setup.sm_registry COMMAND setup_sm_registry)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/live_setup_head.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/syssetup/install.c
    BLOCKS "#include \"precomp.h\"" "#include \"precomp.h\"")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/live_setup_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/syssetup/install.c
    FUNCTIONS InstallLiveCD)
host_c_test(NAME setup.live_setup_result SOURCE t_live_setup_result.c COMPONENT syssetup INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/live_setup_head.h ${CMAKE_CURRENT_BINARY_DIR}/live_setup_code.h)
host_c_test(NAME setup.system_profile_owner SOURCE t_system_profile_owner.c COMPONENT userenv)
host_c_test(NAME setup.legacy_admin_profile SOURCE t_legacy_admin_profile.c COMPONENT userenv)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/uninstall_oem.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/setupapi/misc.c
    FUNCTIONS SetupUninstallOEMInfW)
host_c_test(NAME setup.inf_detach SOURCE t_inf_detach.c COMPONENT setupapi INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/uninstall_oem.h)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/configure_installed_system.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/base/setup/libernt/libernt.c FUNCTIONS ConfigureInstalledSystem)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/boot_storage.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/base/setup/libernt/bootstorage.c
    FUNCTIONS CopyDriverKey CopyDriverId CopyDriverIds ValidateBootDriverInf ValidateBootDriverFilters
    CopyBootDriverPackage GetTargetDriverImage MatchesBootDisk MatchDiskInterface ReadDeviceService
    ReadServiceInf FindBootDiskDriver InstallBootDiskDriver)
add_executable(setup_boot_storage t_boot_storage.c
    ${CMAKE_CURRENT_BINARY_DIR}/configure_installed_system.h ${CMAKE_CURRENT_BINARY_DIR}/boot_storage.h)
target_include_directories(setup_boot_storage PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME setup.boot_storage COMMAND setup_boot_storage)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/tip_sync_types.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/base/setup/libernt/oobe.c
    BLOCKS "#define OOBE_DEFAULT_HIVE" "#define OOBE_DEFAULT_HIVE"
           "#define ILOT_DEFPROFILE" "typedef BOOL (WINAPI *PFN_INSTALLLAYOUTORTIPUSERREG)"
           "typedef struct _CHOICE_LIST" "} CHOICE_LIST")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/tip_sync.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/base/setup/libernt/oobe.c
    FUNCTIONS EnsureDisplayLanguageInUserProfile ApplyInputPlanToHive ChoiceListContainsId SyncNewTipToHive SyncNewlyInstalledTips)
host_c_test(NAME setup.tip_sync SOURCE t_tip_sync.c COMPONENT oobe
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/tip_sync_types.h ${CMAKE_CURRENT_BINARY_DIR}/tip_sync.h)

set(update_check "${CMAKE_CURRENT_BINARY_DIR}/update_check.h")
host_extract("${update_check}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/base/setup/libernt/updagent.c"
    BLOCKS "typedef struct _UPDATE_INFO" "} UPDATE_INFO,"
    FUNCTIONS CheckForUpdate)
add_executable(setup_update_check t_update_check.c "${update_check}")
target_include_directories(setup_update_check PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME setup.update_check COMMAND setup_update_check)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/update_copy.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/base/setup/libernt/updagent.c
    FUNCTIONS CopyStagedImage StageUpdate)
add_executable(setup_update_copy t_update_copy.c ${CMAKE_CURRENT_BINARY_DIR}/update_copy.h)
target_compile_definitions(setup_update_copy PRIVATE _GNU_SOURCE)
target_include_directories(setup_update_copy PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME setup.update_copy COMMAND setup_update_copy)

set(driver_generator "${LIBERNT_HOST_SOURCE_ROOT}/sdk/tools/mkdrvdb/mkdrvdb.c")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/finish_classes.h SOURCE ${driver_generator}
    BLOCKS "#define NET_CLASS_GUID" "#define MAX_SET_INFS" FUNCTIONS Equal)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/finish_inbox.h SOURCE ${driver_generator}
    BLOCKS "    ClassGuid = LineField" "    PutDword(Key, \"ConfigFlags\"")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/finish_package.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/setupapi/driver.c
    BLOCKS "    DriverDatabaseSetDword(Configuration, L\"ConfigFlags\"" "    Included[0] = UNICODE_NULL")
host_c_test(NAME setup.driver_finish SOURCE t_driver_finish.c COMPONENT setupapi INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/finish_classes.h ${CMAKE_CURRENT_BINARY_DIR}/finish_inbox.h
            ${CMAKE_CURRENT_BINARY_DIR}/finish_package.h)
host_c_test(NAME setup.mini_setup_live SOURCE t_mini_setup_live.c COMPONENT winlogon)
host_c_test(NAME setup.setup_done_live SOURCE t_setup_done_live.c COMPONENT winlogon)
