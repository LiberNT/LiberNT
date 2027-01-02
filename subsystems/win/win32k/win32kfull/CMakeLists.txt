
spec2def(win32kfull.sys win32kfull.spec ADD_IMPORTLIB)

add_library(win32kfull MODULE
    init.c
    logon.c
    callback.c
    absentcore.c
    sound.c
    caret.c
    class.c
    clipboard.c
    clipdata.c
    ddesec.c
    dragobj.c
    dwmint.c
    magnify.c
    menu.c
    menudrag.c
    defwnd.c
    deskobj.c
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
    power.c
    procset.c
    ptrtarget.c
    touch.c
    ptrinput.c
    touchinj.c
    coremsg.c
    restrict.c
    palmzone.c
    privsvc.c
    legacy.c
    delegate.c
    compwnd.c
    inputsvc.c
    shellwin.c
    visualid.c
    winaction.c
    wndquery.c
    thrdquery.c
    focus.c
    attach.c
    hook.c
    keyboard.c
    mouse.c
    mousesink.c
    rawinput.c
    rit.c
    remote.c
    rim.c
    sysreg.c
    syscursor.c
    hotkey.c
    syskeys.c
    taskswitch.c
    message.c
    marshal.c
    screen.c
    spi.c
    bootdisplay.c
    wallpaper.c
    window.c
    dce.c
    departed.c
    redirect.c
    compclock.c
    compose.c
    motion.c
    dxpub.c
    directflip.c
    dwmattr.c
    gpuout.c
    frameattr.c
    dwmread.c
    winread.c
    childframe.c
    overlay.c
    lntspi.c
    menutheme.c
    screenptr.c
    apihook.c
    paint.c
    winpos.c
    arrange.c
    winproc.c
    ownertree.c
    winevent.c
    shellwnd.c
    dpi.c
    dpivirt.c
    imc.c
    iam.c
    imehotkey.c
    interactive.c
    winattr.c
    hittest.c
    scroll.c
    scrollwnd.c
    wmcore.c
    gdi/bitmap.c
    gdi/blt.c
    gdi/bltcoords.c
    gdi/capture.c
    gdi/dc.c
    gdi/dcmemory.c
    gdi/dibinfo.c
    gdi/dibits.c
    gdi/dither.c
    gdi/draw.c
    gdi/emfbounds.c
    gdi/gdiobj.c
    gdi/icm.c
    gdi/kgdi.c
    gdi/layer.c
    gdi/palette.c
    gdi/path.c
    gdi/penregion.c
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
    font/glyphcache.c
    font/type1.c
    font/umfd.c
    font/vertical.c
    ${CMAKE_CURRENT_BINARY_DIR}/win32kfull.def)

target_compile_definitions(win32kfull PRIVATE _ENGINE_EXPORT_)
# The loops over pixels need the vectorizer in every build type
if(NOT MSVC)
    set(pixel_options -O2)
    # Checked accesses of a pixel loop keep it from being vectorized
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        list(APPEND pixel_options -fno-sanitize=local-bounds)
    endif()
    set_source_files_properties(eng/engstretch.c eng/engtext.c gdi/draw.c PROPERTIES COMPILE_OPTIONS "${pixel_options}")
endif()

set_module_type(win32kfull kernelmodedriver)
target_link_libraries(win32kfull ${PSEH_LIB} libcntpr)
add_importlibs(win32kfull win32kbase win32k hidparse ntoskrnl hal)
add_cd_file(TARGET win32kfull DESTINATION libernt/system32 FOR all)
