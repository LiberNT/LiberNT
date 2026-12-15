
list(APPEND SOURCE
    Arguments.cpp
    Attributes.cpp
    DXCoreCreateAdapterFactory.cpp
    DisplayOnly.cpp
    Exports.c
    OwnEntries.c
    Rules.cpp
    testlist.c)

add_executable(dxcore_apitest ${SOURCE})
target_link_libraries(dxcore_apitest cpprt uuid)
set_module_type(dxcore_apitest win32cui)
add_importlibs(dxcore_apitest dxcore user32 gdi32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET dxcore_apitest)
