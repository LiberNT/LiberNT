
project(mspaint)

include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs/zlib)

list(APPEND SOURCE
    codec.cpp
    cutout.cpp
    document.cpp
    effectdialog.cpp
    effects.cpp
    filters.cpp
    image.cpp
    layerfile.cpp
    layout.cpp
    main.cpp
    memory.cpp
    painter.cpp
    psd.cpp
    recovery.cpp
    repair.cpp
    stroke.cpp
    studio.cpp
    tools.cpp
    view.cpp
    wire.cpp)

add_self_test(SOURCE
    apitests/editing.cpp
    apitests/effects.cpp
    apitests/engine.cpp
    apitests/launch.cpp
    apitests/pictures.cpp
    apitests/recovery.cpp
    apitests/studio.cpp)

file(GLOB mspaint_rc_deps img/*.* res/*.* res/icons/*.*)
add_rc_deps(mspaint.rc ${mspaint_rc_deps})
add_executable(mspaint ${SOURCE} mspaint.rc)
set_module_type(mspaint win32gui UNICODE)
target_link_libraries(mspaint plutovg zlib cpprt uuid)
add_importlibs(mspaint advapi32 user32 gdi32 gdiplus shlwapi shell32 ole32 comctl32 comdlg32 dwmapi uxtheme msvcrt kernel32 ntdll)
add_cd_file(TARGET mspaint DESTINATION libernt/system32 FOR all)
