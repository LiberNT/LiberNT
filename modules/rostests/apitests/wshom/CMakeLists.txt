
add_idl_headers(wshom_apitest_idlheaders ../../../../dll/win32/wshom.ocx/wshom.idl)

list(APPEND SOURCE
    WshShellExec.c
    WshShellRegDelete.c
    testlist.c)

add_executable(wshom_apitest ${SOURCE})
set_module_type(wshom_apitest win32cui)
add_importlibs(wshom_apitest oleaut32 ole32 advapi32 msvcrt kernel32)
add_dependencies(wshom_apitest stdole2 wshom_apitest_idlheaders)
add_rostests_file(TARGET wshom_apitest)
