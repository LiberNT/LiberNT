
list(APPEND SOURCE
    CabinetNames.c
    CabinetParentNames.c
    Compression.c
    DamagedCabinets.c
    testlist.c)

add_executable(cabinet_apitest ${SOURCE})
set_module_type(cabinet_apitest win32cui)
add_importlibs(cabinet_apitest cabinet setupapi msvcrt kernel32 ntdll)
add_rostests_file(TARGET cabinet_apitest)
