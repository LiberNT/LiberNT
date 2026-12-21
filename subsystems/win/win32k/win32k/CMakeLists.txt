
spec2def(win32k.sys win32k.spec ADD_IMPORTLIB)

add_library(win32k MODULE
    main.c
    session.c
    ${CMAKE_CURRENT_BINARY_DIR}/win32k.def)

set_module_type(win32k kernelmodedriver)
target_link_libraries(win32k libcntpr)
add_importlibs(win32k win32kfull win32kbase ntoskrnl hal)
add_cd_file(TARGET win32k DESTINATION reactos/system32 FOR all)
