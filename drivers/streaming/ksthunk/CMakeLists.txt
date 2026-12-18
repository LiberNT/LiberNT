list(APPEND SOURCE
    create.c
    event.c
    ksthunk.c
    property.c
    stream.c
    ksthunk.h)

add_library(ksthunk MODULE ${SOURCE} ksthunk.rc)
add_pch(ksthunk ksthunk.h SOURCE)
set_module_type(ksthunk kernelmodedriver)
target_link_libraries(ksthunk ${PSEH_LIB})
add_importlibs(ksthunk ntoskrnl hal)
add_cd_file(TARGET ksthunk DESTINATION reactos/system32/drivers FOR all)
