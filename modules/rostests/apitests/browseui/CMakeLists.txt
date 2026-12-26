
include_directories(
    includes)

list(APPEND SOURCE
    ITaskbarList.cpp
    ACListISF.cpp
    IACLCustomMRU.cpp
    IACLHistory.cpp
    IAutoComplete.cpp
    SHEnumClassesOfCategories.cpp
    SHExplorerParseCmdLine.c
    SlowAddress.cpp
    testlist.c)

add_executable(browseui_apitest ${SOURCE})

target_link_libraries(browseui_apitest uuid cpprt atl_classes)
set_target_cpp_properties(browseui_apitest WITH_EXCEPTIONS WITH_RTTI)
set_module_type(browseui_apitest win32cui)
add_importlibs(browseui_apitest advapi32 shell32 ole32 shlwapi comctl32 ws2_32 msvcrt user32 kernel32 ntdll)
add_rostests_file(TARGET browseui_apitest)
