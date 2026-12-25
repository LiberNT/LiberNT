
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/setup/libernt
    ${REACTOS_SOURCE_DIR}/base/setup/lib)

list(APPEND SOURCE
    ${REACTOS_SOURCE_DIR}/base/setup/libernt/applang.c
    ${REACTOS_SOURCE_DIR}/base/setup/libernt/apps.c
    ${REACTOS_SOURCE_DIR}/base/setup/libernt/license.c
    ${REACTOS_SOURCE_DIR}/base/setup/libernt/monocontracts.c
    Choice.c
    InstallResult.c
    License.c
    MonoInstall.c
    MonoContracts.c
    testlist.c)

add_rc_deps(oobe_unittest.rc ${REACTOS_SOURCE_DIR}/base/setup/libernt/oobe.rc)
add_executable(oobe_unittest ${SOURCE} oobe_unittest.rc)
target_compile_definitions(oobe_unittest PRIVATE UNICODE _UNICODE)
set_module_type(oobe_unittest win32cui)
target_link_libraries(oobe_unittest uuid pkgqueue)
add_importlibs(oobe_unittest advapi32 gdi32 user32 comctl32 setupapi ole32 msi wintrust crypt32 bcrypt version msvcrt kernel32 ntdll)
add_rostests_file(TARGET oobe_unittest)
