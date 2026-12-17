
file(GLOB sndvol_rc_deps res/*.*)
add_rc_deps(sndvol.rc ${sndvol_rc_deps})
add_executable(sndvol sndvol.cpp sndvol.rc)
set_target_properties(sndvol PROPERTIES OUTPUT_NAME "SndVol")
set_module_type(sndvol win32gui UNICODE)
target_link_libraries(sndvol shellframe cppstl cpprt uuid)
add_importlibs(sndvol advapi32 comctl32 dwmapi gdi32 gdiplus ole32 shell32 shlwapi user32 uxtheme msvcrt kernel32 ntdll)
add_cd_file(TARGET sndvol DESTINATION reactos/system32 FOR all)
