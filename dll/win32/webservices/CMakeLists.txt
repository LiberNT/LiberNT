spec2def(webservices.dll webservices.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    channel.c
    custom.c
    error.c
    heap.c
    listener.c
    msg.c
    pipe.c
    proxy.c
    reader.c
    string.c
    url.c
    writer.c
    webservices_private.h)

add_library(webservices MODULE
    ${SOURCE}
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/webservices.def
    ${CMAKE_CURRENT_BINARY_DIR}/webservices_stubs.c)

set_module_type(webservices win32dll)
target_compile_definitions(webservices PRIVATE __WINESRC__)
if(NOT MSVC)
    target_compile_definitions(webservices PRIVATE isinf=__builtin_isinf)
endif()
target_link_libraries(webservices wine)
add_importlibs(webservices winhttp rpcrt4 bcrypt user32 ws2_32 msvcrt ucrtbase kernel32 ntdll)
add_cd_file(TARGET webservices DESTINATION libernt/system32 FOR all)
set_wine_module_FIXME(webservices)
