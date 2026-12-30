
project(capture)

list(APPEND SOURCE
    command.cpp
    document.cpp
    edit.cpp
    film.cpp
    flyout.cpp
    gfx.cpp
    main.cpp
    record.cpp
    render.cpp
    studio.cpp
    ui.cpp
    viewer.cpp)

add_self_test(SOURCE
    apitests/command.cpp
    apitests/drawing.cpp
    apitests/editing.cpp
    apitests/film.cpp
    apitests/launch.cpp
    apitests/recording.cpp
    apitests/studio.cpp)

file(GLOB capture_rc_deps res/*.* res/icons/*.*)
add_rc_deps(capture.rc ${capture_rc_deps})
add_executable(capture ${SOURCE} capture.rc)
set_module_type(capture win32gui UNICODE)
target_link_libraries(capture plutovg cppstl cpprt uuid mfuuid)
add_importlibs(capture mfplat mfreadwrite advapi32 user32 gdi32 shell32 shlwapi ole32 comctl32 comdlg32 dwmapi uxtheme winmm msvcrt kernel32 ntdll)
add_cd_file(TARGET capture DESTINATION libernt/system32 FOR all)
