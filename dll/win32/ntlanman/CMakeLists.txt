
spec2def(ntlanman.dll ntlanman.spec)

list(APPEND SOURCE
    ntlanman.c
    ntlanman.rc
    ${REACTOS_SOURCE_DIR}/base/services/smbc/smbc_servers.c   # INTEGRATION (lanes B + E): the known servers as GLOBALNET entries
    ${CMAKE_CURRENT_BINARY_DIR}/ntlanman_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/ntlanman.def)

add_library(ntlanman MODULE ${SOURCE})
set_module_type(ntlanman win32dll UNICODE)
target_compile_definitions(ntlanman PRIVATE SMB_INTEGRATE_LANE_E)
target_include_directories(ntlanman PRIVATE ${REACTOS_SOURCE_DIR}/base/services/smbc)
target_link_libraries(ntlanman wine)
add_importlibs(ntlanman advapi32 netapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET ntlanman DESTINATION reactos/system32 FOR all)
