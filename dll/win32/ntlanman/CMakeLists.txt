
spec2def(ntlanman.dll ntlanman.spec)

list(APPEND SOURCE
    ntlanman.c
    ntlanman.rc
    ${REACTOS_SOURCE_DIR}/base/services/smbc/smbc_servers.c   # INTEGRATION (lanes B + E): the known servers as GLOBALNET entries
    ${CMAKE_CURRENT_BINARY_DIR}/ntlanman_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/ntlanman.def)

add_library(ntlanman MODULE ${SOURCE})
set_module_type(ntlanman win32dll UNICODE)
target_compile_definitions(ntlanman PRIVATE SMB_INTEGRATE_LANE_E SMB_INTEGRATE_LANE_C)
target_include_directories(ntlanman PRIVATE ${REACTOS_SOURCE_DIR}/base/services/smbc)
# INTEGRATION (lanes B + C): a typed account of WNetAddConnection goes into the engine's credential
# store; creds.c's store part only (SMBC_CREDS_STORE_ONLY)
set_source_files_properties(${REACTOS_SOURCE_DIR}/base/services/smbc/creds.c PROPERTIES COMPILE_DEFINITIONS SMBC_CREDS_STORE_ONLY)
target_sources(ntlanman PRIVATE ${REACTOS_SOURCE_DIR}/base/services/smbc/creds.c)
target_link_libraries(ntlanman wine)
add_importlibs(ntlanman advapi32 crypt32 netapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET ntlanman DESTINATION reactos/system32 FOR all)
