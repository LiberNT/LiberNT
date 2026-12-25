
spec2def(wofutil.dll wofutil.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    wofutil.c
    ${CMAKE_CURRENT_BINARY_DIR}/wofutil.def)

add_library(wofutil MODULE ${SOURCE})
set_module_type(wofutil win32dll ENTRYPOINT 0)
add_importlibs(wofutil kernel32 ntdll)
add_cd_file(TARGET wofutil DESTINATION reactos/system32 FOR all)
