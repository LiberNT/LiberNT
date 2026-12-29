
set(CAPTURE_DIR ${REACTOS_SOURCE_DIR}/base/applications/capture)

include_directories(${CAPTURE_DIR})

add_executable(capture_apitest
    drawing.cpp
    editing.cpp
    film.cpp
    launch.cpp
    recording.cpp
    testlist.c
    ${CAPTURE_DIR}/edit.cpp
    ${CAPTURE_DIR}/film.cpp
    ${CAPTURE_DIR}/gfx.cpp
    ${CAPTURE_DIR}/record.cpp
    ${CAPTURE_DIR}/render.cpp
    ${CAPTURE_DIR}/ui.cpp)
set_module_type(capture_apitest win32cui)
target_link_libraries(capture_apitest plutovg cppstl cpprt uuid mfuuid)
add_importlibs(capture_apitest mfplat mfreadwrite advapi32 user32 gdi32 shell32 ole32 dwmapi uxtheme winmm msvcrt kernel32 ntdll)
add_rostests_file(TARGET capture_apitest)
