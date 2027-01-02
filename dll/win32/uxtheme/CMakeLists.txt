
add_definitions(-D__WINESRC__ -D_UXTHEME_)
include_directories(${LIBERNT_SOURCE_DIR}/subsystems/win/win32k/include)

spec2def(uxtheme.dll uxtheme.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    animation.c
    buffer.c
    captionarea.c
    defaultstyle.c
    dialog.c
    draw.c
    errinfo.c
    main.c
    metric.c
    ncscrollbar.c
    nonclient.c
    panning.c
    property.c
    reactos.c
    resource.h
    scrollbar.c
    stylemap.c
    system.c
    themefile.c
    themehooks.c
    uxini.c
    uxthemep.h
    widgets.c
    window.c
    ${CMAKE_CURRENT_BINARY_DIR}/uxtheme_stubs.c)

file(GLOB uxtheme_rc_deps ${CMAKE_CURRENT_SOURCE_DIR}/lang/*.rc)
add_rc_deps(uxtheme.rc ${uxtheme_rc_deps})

add_library(uxtheme MODULE
    ${SOURCE}
    rsrc.rc
    uxtheme.rc
    ${CMAKE_CURRENT_BINARY_DIR}/uxtheme.def)

set_module_type(uxtheme win32dll)
target_link_libraries(uxtheme shellframe cpprt wine dwmkclient ${PSEH_LIB})
add_delay_importlibs(uxtheme msimg32 dwmapi)
add_importlibs(uxtheme user32 advapi32 gdiplus gdi32 win32u shlwapi msvcrt kernel32 ntdll)
add_cd_file(TARGET uxtheme DESTINATION libernt/system32 FOR all)
