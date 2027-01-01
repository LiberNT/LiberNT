
spec2def(twinapi.dll twinapi.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    inputpane.c
    twinapi_main.c
    virtualdesktop.c
    precomp.h
    ${CMAKE_CURRENT_BINARY_DIR}/twinapi.def)

add_library(twinapi MODULE ${SOURCE})
set_module_type(twinapi win32dll ENTRYPOINT DllMain 12)
target_link_libraries(twinapi uuid)
add_importlibs(twinapi user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET twinapi DESTINATION libernt/system32 FOR all)
