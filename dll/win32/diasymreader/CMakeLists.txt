
spec2def(diasymreader.dll diasymreader.spec)
add_idl_headers(diasymreader_idlheader diasymreader.idl)

add_library(diasymreader MODULE
    main.c
    writer.c
    diasymreader.rc
    ${CMAKE_CURRENT_BINARY_DIR}/diasymreader.def)

set_source_files_properties(diasymreader.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/diasymreader.rgs)
set_module_type(diasymreader win32dll)
target_compile_definitions(diasymreader PRIVATE __WINESRC__)
set_wine_module(diasymreader)
add_dependencies(diasymreader diasymreader_idlheader)
target_link_libraries(diasymreader uuid wine wine_dll_register oldnames)
add_importlibs(diasymreader ole32 oleaut32 rpcrt4 msvcrt kernel32 ntdll)
add_cd_file(TARGET diasymreader DESTINATION reactos/system32 FOR all)
