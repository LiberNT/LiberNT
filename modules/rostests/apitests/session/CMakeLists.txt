
include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys)
set(smss_dir "${LIBERNT_SOURCE_DIR}/base/system/smss")
set(extract "${LIBERNT_SOURCE_DIR}/submodules/host-tests/hostwdk/extract.cmake")
set(registry "${CMAKE_CURRENT_BINARY_DIR}/registry-value.h")
add_custom_command(OUTPUT "${registry}"
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${smss_dir}/sminit.c -DOUTPUT=${registry}
            -DFUNCTIONS=SmpSaveRegistryValue -P "${extract}"
    DEPENDS "${smss_dir}/sminit.c" "${extract}"
    VERBATIM)
add_executable(session_apitest LogonEnds.c LsmService.c RegistryValue.c SessionToken.c StartSession.c UserTokenHeld.c testlist.c "${registry}")
target_include_directories(session_apitest PRIVATE "${smss_dir}" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(session_apitest smlib)
set_module_type(session_apitest win32cui)
add_importlibs(session_apitest advapi32 cfgmgr32 secur32 user32 wtsapi32 kernel32 ntdll msvcrt)
add_rostests_file(TARGET session_apitest)

add_executable(session_child child.c)
set_module_type(session_child win32gui UNICODE)
add_importlibs(session_child user32 kernel32 msvcrt)
add_rostests_file(TARGET session_child)

set(port_label "${CMAKE_CURRENT_BINARY_DIR}/port-label.h")
set(smss_init "${LIBERNT_SOURCE_DIR}/base/system/smss/sminit.c")
set(port_extract "${LIBERNT_SOURCE_DIR}/submodules/host-tests/hostwdk/extract.cmake")
add_custom_command(OUTPUT "${port_label}"
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${smss_init} -DOUTPUT=${port_label}
            "-DBLOCKS=        SmpApiPortSecurityDescriptor = &SmpApiPortSDBody;        }"
            -P "${port_extract}"
    DEPENDS "${smss_init}" "${port_extract}"
    VERBATIM)
target_sources(session_apitest PRIVATE ApiPortLabel.c "${port_label}")
target_include_directories(session_apitest PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

set(active_name "${CMAKE_CURRENT_BINARY_DIR}/active-name.h")
set(boot_name "${CMAKE_CURRENT_BINARY_DIR}/boot-name.h")
add_custom_command(OUTPUT "${active_name}" "${boot_name}"
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${smss_init} -DOUTPUT=${active_name}
            -DFUNCTIONS=SmpCreateActiveComputerName -P "${extract}"
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${smss_init} -DOUTPUT=${boot_name}
            "-DBLOCKS=    NtInitializeRegistry(CM_BOOT_FLAG_SMSS);    Status = SmpCreateDynamicEnvironmentVariables()"
            -P "${extract}"
    DEPENDS "${smss_init}" "${extract}"
    VERBATIM)
target_sources(session_apitest PRIVATE ActiveComputerName.c "${active_name}" "${boot_name}")
