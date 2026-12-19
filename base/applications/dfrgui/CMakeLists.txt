
include_directories(${REACTOS_SOURCE_DIR}/sdk/lib/defrag)

add_rc_deps(dfrgui.rc
    ${CMAKE_CURRENT_SOURCE_DIR}/dfrgui.exe.manifest
    ${REACTOS_SOURCE_DIR}/dll/win32/shell32/res/icons/167.ico)
add_executable(dfrgui dfrgui.c schedule.c dfrgui.rc)
set_module_type(dfrgui win32gui UNICODE)
target_link_libraries(dfrgui defraglib uuid)
add_importlibs(dfrgui advapi32 comctl32 shell32 ole32 gdi32 user32 msvcrt kernel32)
add_cd_file(TARGET dfrgui DESTINATION reactos/system32 FOR all)
