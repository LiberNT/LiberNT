spec2def(microsoft.internal.frameworkudk.system.dll microsoft.internal.frameworkudk.system.spec)

list(APPEND SOURCE
    graphics.c
    input.c
    main.c
    private.h
    tables.h)

add_library(frameworkudk_system MODULE
    ${SOURCE}
    microsoft.internal.frameworkudk.system.rc
    ${CMAKE_CURRENT_BINARY_DIR}/microsoft.internal.frameworkudk.system.def)

set_module_type(frameworkudk_system win32dll UNICODE)
target_link_libraries(frameworkudk_system uuid)
set_target_properties(frameworkudk_system PROPERTIES OUTPUT_NAME microsoft.internal.frameworkudk.system)
add_importlibs(frameworkudk_system combase ole32 dcomp user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET frameworkudk_system DESTINATION reactos/system32 FOR all)
