
add_rc_deps(scrnsave.rc ${CMAKE_CURRENT_SOURCE_DIR}/res/scrnsave.ico)
add_executable(blanksaver scrnsave.c scrnsave.rc)
set_module_type(blanksaver win32gui UNICODE)
set_target_properties(blanksaver PROPERTIES OUTPUT_NAME "scrnsave" SUFFIX ".scr")
add_importlibs(blanksaver comctl32 user32 gdi32 msvcrt kernel32)
add_cd_file(TARGET blanksaver DESTINATION reactos/system32 FOR all)
