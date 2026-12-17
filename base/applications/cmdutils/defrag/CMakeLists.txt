
include_directories(${REACTOS_SOURCE_DIR}/sdk/lib/cmdtool ${REACTOS_SOURCE_DIR}/sdk/lib/defrag)

add_executable(defrag defrag.c defrag.rc)
set_module_type(defrag win32cui UNICODE)
target_link_libraries(defrag cmdtool defraglib)
add_importlibs(defrag advapi32 user32 msvcrt kernel32)
add_cd_file(TARGET defrag DESTINATION reactos/system32 FOR all)
