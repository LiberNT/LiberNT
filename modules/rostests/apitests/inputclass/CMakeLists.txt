
foreach(PORT refusekbd refusemou)
    add_library(inputclass_${PORT} MODULE refuseport.c)
    set_target_properties(inputclass_${PORT} PROPERTIES OUTPUT_NAME ${PORT})
    set_module_type(inputclass_${PORT} kernelmodedriver)
    add_importlibs(inputclass_${PORT} ntoskrnl)
    add_rostests_file(TARGET inputclass_${PORT})
endforeach()

list(APPEND SOURCE
    RefusedConnect.c
    testlist.c)

add_executable(inputclass_apitest ${SOURCE})
set_module_type(inputclass_apitest win32cui)
add_importlibs(inputclass_apitest advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET inputclass_apitest)
