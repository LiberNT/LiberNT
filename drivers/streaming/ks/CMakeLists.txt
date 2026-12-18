
add_definitions(-D_KSDDK_)
spec2def(ks.sys ks.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    allocator.c
    automation.c
    bag.c
    busenum.c
    cachedata.c
    clock.c
    com.c
    create.c
    device.c
    dispatch.c
    event.c
    factory.c
    filter.c
    guid.c
    header.c
    interface.c
    irpqueue.c
    method.c
    object.c
    pin.c
    process.c
    property.c
    queue.c
    registry.c
    request.c
    requester.c
    security.c
    streamio.c
    topology.c
    worker.c
    ks.rc
    avstream.h
    ksp.h)

list(APPEND PCH_SKIP_SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/ks_stubs.c)

add_library(ks MODULE
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/ks.def)

set_module_type(ks kernelmodedriver ENTRYPOINT 0)
target_link_libraries(ks libcntpr ${PSEH_LIB})
add_importlibs(ks ntoskrnl hal)
add_cd_file(TARGET ks DESTINATION reactos/system32/drivers FOR all)
