
spec2def(drmk.sys drmk.spec ADD_IMPORTLIB)

add_library(drmk MODULE
    drmk.c
    drmk.rc
    ${CMAKE_CURRENT_BINARY_DIR}/drmk_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/drmk.def)

set_module_type(drmk kernelmodedriver ENTRYPOINT 0)
target_link_libraries(drmk libcntpr)
add_importlibs(drmk ntoskrnl hal)
add_cd_file(TARGET drmk DESTINATION reactos/system32/drivers FOR all)
