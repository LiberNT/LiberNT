
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/setup/libernt
    ${REACTOS_SOURCE_DIR}/base/setup/lib)

list(APPEND SOURCE
    ${REACTOS_SOURCE_DIR}/base/setup/libernt/license.c
    License.c
    testlist.c)

add_rc_deps(oobe_unittest.rc ${REACTOS_SOURCE_DIR}/base/setup/libernt/oobe.rc)
add_executable(oobe_unittest ${SOURCE} oobe_unittest.rc)
target_compile_definitions(oobe_unittest PRIVATE UNICODE _UNICODE)
set_module_type(oobe_unittest win32cui)
add_importlibs(oobe_unittest user32 comctl32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET oobe_unittest)
