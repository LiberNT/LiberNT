
spec2def(mfh264enc.dll mfh264enc.spec)

list(APPEND SOURCE
    h264enc.c
    h264tab.c
    main.c
    transform.c)

add_library(mfh264enc MODULE ${SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/mfh264enc.def)
set_module_type(mfh264enc win32dll)
if(NOT MSVC)
    set_source_files_properties(h264enc.c PROPERTIES COMPILE_OPTIONS "-O3")
endif()
target_link_libraries(mfh264enc mfuuid wmcodecdspuuid uuid)
add_importlibs(mfh264enc mfplat ole32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET mfh264enc DESTINATION libernt/system32 FOR all)
