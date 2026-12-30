add_rc_deps(cleanmgr.rc
    ${CMAKE_CURRENT_SOURCE_DIR}/cleanmgr.exe.manifest
    ${CMAKE_CURRENT_SOURCE_DIR}/cleanmgr.ico)
add_executable(cleanmgr cleanmgr.c handlers.c window.c cleanmgr.rc)
set_module_type(cleanmgr win32gui UNICODE)
target_link_libraries(cleanmgr uuid)
add_importlibs(cleanmgr advapi32 comctl32 shell32 shlwapi oleaut32 ole32 gdi32 user32 msvcrt kernel32)
add_cd_file(TARGET cleanmgr DESTINATION libernt/system32 FOR all)
