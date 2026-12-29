
set(MSPAINT_DIR ${REACTOS_SOURCE_DIR}/base/applications/mspaint)

include_directories(${MSPAINT_DIR} ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/zlib)

add_executable(mspaint_apitest
    editing.cpp
    effects.cpp
    engine.cpp
    launch.cpp
    memory.cpp
    pictures.cpp
    recovery.cpp
    studio.cpp
    testlist.c
    ${MSPAINT_DIR}/codec.cpp
    ${MSPAINT_DIR}/document.cpp
    ${MSPAINT_DIR}/effects.cpp
    ${MSPAINT_DIR}/filters.cpp
    ${MSPAINT_DIR}/image.cpp
    ${MSPAINT_DIR}/layerfile.cpp
    ${MSPAINT_DIR}/layout.cpp
    ${MSPAINT_DIR}/painter.cpp
    ${MSPAINT_DIR}/psd.cpp
    ${MSPAINT_DIR}/recovery.cpp
    ${MSPAINT_DIR}/stroke.cpp
    ${MSPAINT_DIR}/studio.cpp
    ${MSPAINT_DIR}/tools.cpp
    ${MSPAINT_DIR}/view.cpp)
set_module_type(mspaint_apitest win32cui)
target_link_libraries(mspaint_apitest plutovg zlib cpprt uuid)
add_importlibs(mspaint_apitest advapi32 user32 gdi32 gdiplus shlwapi ole32 msvcrt kernel32)
add_rostests_file(TARGET mspaint_apitest)
