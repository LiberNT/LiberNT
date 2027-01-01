
include_directories(
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs/libpng
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys)

include(${LIBERNT_SOURCE_DIR}/sdk/cmake/wow64guest.cmake)
wow64_guest_spec(USER32_SPEC user32.spec)
spec2def(user32.dll ${USER32_SPEC} ADD_IMPORTLIB)

list(APPEND SOURCE
    button.c
    class.c
    clipboard.c
    combo.c
    cursoricon.c
    dde_client.c
    dde_misc.c
    dde_server.c
    defdlg.c
    defwnd.c
    desktop.c
    dialog.c
    edit.c
    exticon.c
    hook.c
    icontitle.c
    input.c
    listbox.c
    lstr.c
    mdi.c
    menu.c
    message.c
    misc.c
    msgbox.c
    nonclient.c
    ownwindow.c
    property.c
    resource.c
    scroll.c
    static.c
    sysparams.c
    text.c
    touchprox.c
    uitools.c
    user_main.c
    wallpaper.c
    win.c
    winhelp.c
    winproc.c
    winstation.c
    wsprintf.c
    console.c
    lntexports.c
    privexports.c
    svcshape.c
    apihook.c
    lightcolors.c
    stubs.c)

if(ARCH STREQUAL "amd64")
    add_asm_files(user32_asm callwndproc_amd64.S)
endif()

# The CSR messages need the NDK headers, which do not mix with Wine's
add_library(user32_shutdown OBJECT shutdown.c)
add_dependencies(user32_shutdown psdk)

add_library(user32 MODULE
    $<TARGET_OBJECTS:user32_shutdown>
    ${SOURCE}
    ${user32_asm}
    user32.rc
    ${CMAKE_CURRENT_BINARY_DIR}/user32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/user32.def)

find_program(CURRES_PYTHON_EXECUTABLE NAMES python3 python REQUIRED NO_CMAKE_FIND_ROOT_PATH)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cursors.in)
file(STRINGS cursors.in _user32_cursor_lines REGEX "CURSOR")
set(_user32_cursor_files "")
foreach(_user32_cursor_line IN LISTS _user32_cursor_lines)
    if(_user32_cursor_line MATCHES "\"([^\"]+)\"")
        list(APPEND _user32_cursor_files ${CMAKE_CURRENT_SOURCE_DIR}/${CMAKE_MATCH_1})
    endif()
endforeach()
list(REMOVE_DUPLICATES _user32_cursor_files)
set(_user32_cursors_res "")
set(_user32_curres_args "")
if(MSVC)
    # rc.exe takes no resource of a predefined type from a file, so the linker gets them compiled
    set(_user32_cursors_res ${CMAKE_CURRENT_BINARY_DIR}/user32_cursors.res)
    set(_user32_curres_args ${_user32_cursors_res} ${LIBERNT_SOURCE_DIR}/sdk/include/psdk/winuser.rh)
endif()
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/user32_cursors.rc ${_user32_cursors_res}
    COMMAND ${CURRES_PYTHON_EXECUTABLE} ${LIBERNT_SOURCE_DIR}/sdk/tools/curres.py ${CMAKE_CURRENT_SOURCE_DIR}/cursors.in ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/user32_cursors.rc
        ${_user32_curres_args}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cursors.in ${LIBERNT_SOURCE_DIR}/sdk/tools/curres.py ${LIBERNT_SOURCE_DIR}/sdk/include/psdk/winuser.rh ${_user32_cursor_files}
    VERBATIM)
set_source_files_properties(user32.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/user32_cursors.rc)
if(MSVC)
    set_source_files_properties(${_user32_cursors_res} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    target_sources(user32 PRIVATE ${_user32_cursors_res})
endif()

set_module_type(user32 win32dll UNICODE ENTRYPOINT DllMain 12)
wow64_guest_transition(user32)
set_wine_module(user32)
get_target_property(shutdown_includes user32_shutdown INCLUDE_DIRECTORIES)
list(FILTER shutdown_includes EXCLUDE REGEX "/include/wine$")
set_target_properties(user32_shutdown PROPERTIES INCLUDE_DIRECTORIES "${shutdown_includes}")
target_compile_definitions(user32 PRIVATE __WINESRC__ _USER32_ _W32KCLIENT_)
target_link_libraries(user32 w32kclient wine uuid ${PSEH_LIB} oldnames)
add_delay_importlibs(user32 libpng imm32 combase cfgmgr32)
add_dependencies(user32 wineheaders)
add_importlibs(user32 gdi32 sechost advapi32 kernelbase win32u msvcrt kernel32 ntdll)
add_cd_file(TARGET user32 DESTINATION libernt/system32 FOR all)
