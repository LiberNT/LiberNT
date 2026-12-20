
spec2def(win32kfull.sys win32kfull.spec ADD_IMPORTLIB)

add_library(win32kfull MODULE
    init.c
    logon.c
    callback.c
    absentcore.c
    absentsvc.c
    caret.c
    class.c
    clipboard.c
    ddesec.c
    menu.c
    defwnd.c
    nonclient.c
    cursor.c
    fgboost.c
    guires.c
    msgfilter.c
    blockreason.c
    ghost.c
    ctlinfo.c
    popuppos.c
    autorot.c
    tooltip.c
    feedback.c
    pointer.c
    procset.c
    ptrtarget.c
    touch.c
    touchinj.c
    coremsg.c
    restrict.c
    winaction.c
    wndquery.c
    thrdquery.c
    focus.c
    attach.c
    hook.c
    keyboard.c
    mouse.c
    rawinput.c
    rit.c
    syscursor.c
    hotkey.c
    message.c
    screen.c
    spi.c
    window.c
    dce.c
    paint.c
    winpos.c
    winevent.c
    shellwnd.c
    dpi.c
    imc.c
    imehotkey.c
    winattr.c
    hittest.c
    scroll.c
    scrollwnd.c
    wmcore.c
    gdi/bitmap.c
    gdi/blt.c
    gdi/bltcoords.c
    gdi/dc.c
    gdi/dcmemory.c
    gdi/dibinfo.c
    gdi/dibits.c
    gdi/draw.c
    gdi/gdiobj.c
    gdi/icm.c
    gdi/kgdi.c
    gdi/palette.c
    gdi/path.c
    gdi/print.c
    gdi/shapes.c
    gdi/xform.c
    eng/engline.c
    eng/engpointer.c
    eng/engstretch.c
    eng/engtext.c
    eng/umpdsvc.c
    font/font.c
    font/fontdc.c
    font/fontnls.c
    font/fontsvc.c
    font/fonttext.c
    font/umfd.c
    font/vertical.c
    ${CMAKE_CURRENT_BINARY_DIR}/win32kfull.def)

set_module_type(win32kfull kernelmodedriver)
target_link_libraries(win32kfull libcntpr)
add_importlibs(win32kfull win32kbase ntoskrnl hal)
add_cd_file(TARGET win32kfull DESTINATION reactos/system32 FOR all)
