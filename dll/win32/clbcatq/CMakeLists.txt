
spec2def(clbcatq.dll clbcatq.spec)

list(APPEND SOURCE
    main.c
    precomp.h
    ${CMAKE_CURRENT_BINARY_DIR}/clbcatq_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/clbcatq.def)

add_library(clbcatq MODULE ${SOURCE})
set_module_type(clbcatq win32dll)
target_link_libraries(clbcatq wine)
add_importlibs(clbcatq msvcrt kernel32 ntdll)
add_cd_file(TARGET clbcatq DESTINATION reactos/system32 FOR all)
set_wine_module(clbcatq)
