
list(APPEND SOURCE
    DeleteLoops.c
    ${REACTOS_SOURCE_DIR}/dll/cpl/input/layout_list.c
    layout_or_tip.c
    tip_profile.c
    testlist.c)

add_executable(input_apitest ${SOURCE})
target_link_libraries(input_apitest wine uuid)
target_include_directories(input_apitest PRIVATE
    ${REACTOS_SOURCE_DIR}/dll/cpl/input)
set_module_type(input_apitest win32cui)
add_importlibs(input_apitest ole32 oleaut32 advapi32 user32 msvcrt kernel32)
add_rostests_file(TARGET input_apitest)
