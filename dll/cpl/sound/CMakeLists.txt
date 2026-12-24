
spec2def(mmsys.cpl mmsys.spec)

list(APPEND SOURCE
    device.cpp
    devices.cpp
    effects.cpp
    listen.cpp
    panel.cpp
    scheme.cpp
    speakers.cpp
    store.cpp)

file(GLOB sound_rc_deps res/*.*)
add_rc_deps(sound.rc ${sound_rc_deps})
add_library(mmsys MODULE ${SOURCE} sound.rc ${CMAKE_CURRENT_BINARY_DIR}/mmsys.def)
set_module_type(mmsys cpl UNICODE)
target_link_libraries(mmsys shellframe cppstl cpprt uuid)
add_importlibs(mmsys advapi32 comctl32 comdlg32 dwmapi gdi32 gdiplus ole32 setupapi shell32 shlwapi user32 uxtheme winmm msvcrt kernel32 ntdll)
add_cd_file(TARGET mmsys DESTINATION reactos/system32 FOR all)
