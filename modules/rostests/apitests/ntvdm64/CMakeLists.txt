# SPDX-License-Identifier: LGPL-2.1-or-later

include_directories(
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/fast486
    ${REACTOS_SOURCE_DIR}/sdk/lib/x86jit
    ${REACTOS_SOURCE_DIR}/subsystems/mvdm/wow16to64)

add_executable(ntvdm64_apitest
    ntvdm64_apitest.c
    testlist.c)

set_module_type(ntvdm64_apitest win32cui)
target_link_libraries(ntvdm64_apitest x86jit fast486)
add_importlibs(ntvdm64_apitest wow16to64 msvcrt kernel32 user32 ntdll)
add_rostests_file(TARGET ntvdm64_apitest)
