
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/sdk/lib/drivers/sound/mmixer)

add_executable(mmixer_unittest Topology.c testlist.c)
set_module_type(mmixer_unittest win32cui)
target_link_libraries(mmixer_unittest mmixer)
add_importlibs(mmixer_unittest ksuser winmm msvcrt kernel32 ntdll)
add_rostests_file(TARGET mmixer_unittest)
