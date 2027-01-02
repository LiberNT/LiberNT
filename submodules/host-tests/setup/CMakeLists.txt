host_c_test(NAME setup.body_font SOURCE t_body_font.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.sound_scheme SOURCE t_sound_scheme.c COMPONENT syssetup DEFINES "SOURCE_ROOT=\"${LIBERNT_HOST_SOURCE_ROOT}\"")
host_c_test(NAME setup.live_startup_sound SOURCE t_live_startup_sound.c COMPONENT winlogon)
host_c_test(NAME setup.retired_screen_saver SOURCE t_retired_screen_saver.c COMPONENT winlogon)
host_c_test(NAME setup.compositor_start SOURCE t_compositor_start.c COMPONENT winlogon)
host_c_test(NAME setup.volatile_appdata SOURCE t_volatile_appdata.c COMPONENT winlogon)
host_c_test(NAME setup.windows_license SOURCE t_windows_license.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.efi_drivers SOURCE t_efi_drivers.c COMPONENT setuplib_static)
host_c_test(NAME setup.unicode_codepage SOURCE t_unicode_codepage.c COMPONENT setuplib_static
    DEFINES LANGUAGE_EN_US LANGUAGE_RU_RU LANGUAGE_HY_AM LANGUAGE_KA_GE LANGUAGE_BN_IN LANGUAGE_TA_IN LANGUAGE_KOK_IN)
host_c_test(NAME setup.component_list SOURCE t_component_list.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.dotnet_choice SOURCE t_dotnet_choice.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.publisher_terms SOURCE t_publisher_terms.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.component_requires SOURCE t_component_requires.c COMPONENT oobe INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include)
host_c_test(NAME setup.live_boot_ok SOURCE t_live_boot_ok.c COMPONENT winlogon)

host_c_test(NAME setup.sm_registry SOURCE t_sm_registry.c COMPONENT smss)
host_c_test(NAME setup.live_setup_result SOURCE t_live_setup_result.c COMPONENT syssetup)
host_c_test(NAME setup.system_profile_owner SOURCE t_system_profile_owner.c COMPONENT userenv)
host_c_test(NAME setup.legacy_admin_profile SOURCE t_legacy_admin_profile.c COMPONENT userenv)
host_c_test(NAME setup.inf_detach SOURCE t_inf_detach.c COMPONENT setupapi)

host_c_test(NAME setup.boot_storage SOURCE t_boot_storage.c COMPONENT libernt)

host_c_test(NAME setup.tip_sync SOURCE t_tip_sync.c COMPONENT oobe)
host_c_test(NAME setup.update_check SOURCE t_update_check.c COMPONENT lntupdate)
host_c_test(NAME setup.update_copy SOURCE t_update_copy.c COMPONENT lntupdate)

add_library(setup_driver_generator OBJECT driver_generator.c)
target_compile_definitions(setup_driver_generator PRIVATE INFLIB_HOST TARGET_amd64 _CRT_SECURE_NO_WARNINGS __NO_CTYPE_INLINES __LIBERNT__)
target_include_directories(setup_driver_generator PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/tools/mkdrvdb
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/inflib ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/host)
target_compile_options(setup_driver_generator PRIVATE -std=gnu99 -fshort-wchar -w)
host_c_test(NAME setup.driver_finish SOURCE t_driver_finish.c COMPONENT setupapi
    LIBS setup_driver_generator mkhive_inflib mkhive_unicode)

add_executable(setup_inf_buffer t_inf_buffer.c)
target_compile_definitions(setup_inf_buffer PRIVATE INFLIB_HOST TARGET_amd64 _CRT_SECURE_NO_WARNINGS __NO_CTYPE_INLINES __LIBERNT__)
target_include_directories(setup_inf_buffer PRIVATE ${LIBERNT_HOST_SOURCE_ROOT} ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/inflib
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/host)
target_compile_options(setup_inf_buffer PRIVATE -g -std=gnu99 -fshort-wchar -w -fsanitize=address -fno-omit-frame-pointer)
target_link_libraries(setup_inf_buffer PRIVATE mkhive_inflib mkhive_unicode -fsanitize=address)
add_test(NAME setup.inf_buffer COMMAND setup_inf_buffer)
