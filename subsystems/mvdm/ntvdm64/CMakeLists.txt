
include_directories(
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/fast486
    ${REACTOS_SOURCE_DIR}/sdk/lib/x86jit
    ${REACTOS_SOURCE_DIR}/subsystems/mvdm/wow16to64)

add_executable(ntvdm64 ntvdm64.c dpmi_xms.c)
set_module_type(ntvdm64 win32cui)
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_definitions(ntvdm64 PRIVATE NTVDM64_SELFTEST=1)
endif()
target_link_libraries(ntvdm64 x86jit fast486)
add_importlibs(ntvdm64 wow16to64 msvcrt kernel32 ntdll)
add_cd_file(TARGET ntvdm64 DESTINATION reactos/system32 FOR all)
