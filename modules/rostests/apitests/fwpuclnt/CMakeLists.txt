
list(APPEND SOURCE
    ale.c
    DriverOrder.c
    FilterGet.c
    ProviderContext.c
    ProviderGet.c
    log.c
    mpssvc.c
    netevent.c
    notify.c
    wfmodel.c)

list(APPEND PCH_SKIP_SOURCE
    testlist.c)

add_executable(fwpuclnt_apitest
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    $<TARGET_OBJECTS:mpssvc_policy>
    $<TARGET_OBJECTS:wf_model>)

target_include_directories(fwpuclnt_apitest PRIVATE ${LIBERNT_SOURCE_DIR}/base/services/mpssvc
    ${LIBERNT_SOURCE_DIR}/base/applications/mscutils/wf)
target_link_libraries(fwpuclnt_apitest wine uuid ${PSEH_LIB})
set_module_type(fwpuclnt_apitest win32cui)
add_importlibs(fwpuclnt_apitest fwpuclnt iphlpapi ole32 oleaut32 ws2_32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET fwpuclnt_apitest)
