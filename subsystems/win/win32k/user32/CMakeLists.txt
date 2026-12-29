
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/libpng)

include(${REACTOS_SOURCE_DIR}/sdk/cmake/wow64guest.cmake)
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
    property.c
    resource.c
    scroll.c
    static.c
    sysparams.c
    text.c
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
    svcshape.c
    apihook.c
    stubs.c)

add_library(user32 MODULE
    ${SOURCE}
    user32.rc
    ${CMAKE_CURRENT_BINARY_DIR}/user32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/user32.def)

set_module_type(user32 win32dll UNICODE ENTRYPOINT DllMain 12)
wow64_guest_transition(user32)
set_wine_module(user32)
target_compile_definitions(user32 PRIVATE __WINESRC__ _USER32_ _W32KCLIENT_)
target_link_libraries(user32 w32kclient wine uuid ${PSEH_LIB} oldnames)
add_delay_importlibs(user32 libpng imm32 combase)
add_dependencies(user32 wineheaders)
add_importlibs(user32 gdi32 sechost advapi32 kernelbase win32u msvcrt kernel32 ntdll)
add_cd_file(TARGET user32 DESTINATION reactos/system32 FOR all)
