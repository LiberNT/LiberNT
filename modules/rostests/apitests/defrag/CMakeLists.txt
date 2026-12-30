
include_directories(${REACTOS_SOURCE_DIR}/sdk/lib/defrag)

add_executable(defrag_apitest command.c optimize.c volume.c testlist.c)
target_compile_definitions(defrag_apitest PRIVATE UNICODE _UNICODE)
target_link_libraries(defrag_apitest uuid)
set_module_type(defrag_apitest win32cui)
add_importlibs(defrag_apitest advapi32 msvcrt kernel32)
add_rostests_file(TARGET defrag_apitest)
