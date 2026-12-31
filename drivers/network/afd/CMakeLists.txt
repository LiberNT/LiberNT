
include_directories(
    BEFORE include
    ../tdihelpers/include
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/drivers)

list(APPEND SOURCE
    afd/bind.c
    afd/connect.c
    afd/context.c
    afd/info.c
    afd/listen.c
    afd/lock.c
    afd/main.c
    afd/rcvdgram.c
    afd/rcvqueue.c
    afd/rcvrequest.c
    afd/rcvstream.c
    afd/rcvurgent.c
    afd/select.c
    afd/sendwindow.c
    afd/transmit.c
    ../tdihelpers/tdi.c
    ../tdihelpers/tdiconn.c
    afd/write.c
    include/afd.h)

add_library(afd MODULE ${SOURCE} afd.rc)
target_link_libraries(afd ${PSEH_LIB})
set_module_type(afd kernelmodedriver)
add_importlibs(afd tdi netio ntoskrnl hal)
add_pch(afd include/afd.h SOURCE)
add_cd_file(TARGET afd DESTINATION libernt/system32/drivers FOR all)
add_registry_inf(afd_reg.inf)
