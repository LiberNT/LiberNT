
spec2def(win32kbase.sys win32kbase.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    callouts.c
    connect.c
    deskheap.c
    gdihandle.c
    init.c
    input.c
    job.c
    kbdlayout.c
    region.c
    sysparams.c
    monitor.c
    dispdev.c
    displayout.c
    power.c
    dispconfig.c
    usrhandle.c
    threadlock.c
    winsta.c
    activation.c
    dcomp/dcomposition.c
    dcomp/inputsink.c
    eng/engblt.c
    eng/engclip.c
    eng/engmem.c
    eng/engpal.c
    eng/engpath.c
    eng/engsurf.c
    eng/engsys.c
    eng/ldev.c
    eng/pdev.c
    dxgk/d3dkmt_stubs.c
    dxgk/dxgk_handover.c
    dxgk/dxgkeng.c
    dxgk/mpo.c
    dxgk/ntgdi_dxg.c
    dxgk/ntgdi_services.c
    dxgk/wddm_bridge.c)

add_library(win32kbase MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/win32kbase.def)

target_include_directories(win32kbase PRIVATE
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/drivers)
target_compile_definitions(win32kbase PRIVATE
    LIBERNT_WDDM_TARGET_LEVEL=${LIBERNT_WDDM_TARGET_LEVEL})

# The loops over pixels need the vectorizer in every build type
if(NOT MSVC)
    set(pixel_options -O2)
    # Checked accesses of a pixel loop keep it from being vectorized
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        list(APPEND pixel_options -fno-sanitize=local-bounds)
    endif()
    set_source_files_properties(eng/engblt.c eng/engpal.c eng/engsurf.c PROPERTIES COMPILE_OPTIONS "${pixel_options}")
endif()

set_module_type(win32kbase kernelmodedriver)
target_link_libraries(win32kbase ${PSEH_LIB} libcntpr)
add_importlibs(win32kbase win32k watchdog ntoskrnl hal)
add_dependencies(win32kbase bugcodes xdk)
add_cd_file(TARGET win32kbase DESTINATION libernt/system32 FOR all)
add_registry_inf(win32kbase_reg.inf)
