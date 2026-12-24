
spec2def(liberpy.dll liberpy.spec)

list(APPEND SOURCE
    core.c
    dict.c
    reg.cpp
    tip.cpp
    ui.c
    liberpy.h
    liberpy_guids.h
    tip.h)

add_library(liberpy MODULE
    ${SOURCE}
    liberpy.rc
    ${CMAKE_CURRENT_BINARY_DIR}/liberpy.def)

set_module_type(liberpy win32dll UNICODE)
target_link_libraries(liberpy uuid cpprt)
add_importlibs(liberpy advapi32 user32 gdi32 ole32 oleaut32 msvcrt kernel32 ntdll)
add_cd_file(TARGET liberpy DESTINATION reactos/system32 FOR all)
include(full.cmake)
