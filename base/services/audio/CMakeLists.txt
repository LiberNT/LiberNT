
spec2def(audiosrv.dll audiosrv.spec)
spec2def(audioendpointbuilder.dll audioendpointbuilder.spec)

add_library(audiosrv MODULE
    audioservice.c
    audiosrv.c
    audiosrv.rc
    ${CMAKE_CURRENT_BINARY_DIR}/audiosrv.def)

add_library(audioendpointbuilder MODULE
    audioservice.c
    endpointbuilder.c
    listen.c
    audioendpointbuilder.rc
    ${CMAKE_CURRENT_BINARY_DIR}/audioendpointbuilder.def)

target_link_libraries(audioendpointbuilder uuid)

foreach(service audiosrv audioendpointbuilder)
    set_module_type(${service} win32dll UNICODE)
    add_cd_file(TARGET ${service} DESTINATION reactos/system32 FOR all)
endforeach()

add_importlibs(audiosrv advapi32 msvcrt kernel32 ntdll)
add_importlibs(audioendpointbuilder ole32 advapi32 msvcrt kernel32 ntdll)

add_executable(audiodg audiodg.c)
set_module_type(audiodg win32cui UNICODE)
add_importlibs(audiodg ole32 msvcrt kernel32 ntdll)
add_cd_file(TARGET audiodg DESTINATION reactos/system32 FOR all)
