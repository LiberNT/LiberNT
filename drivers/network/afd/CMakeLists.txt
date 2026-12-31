
include_directories(
    BEFORE include
    ../tdihelpers/include
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/drivers)

list(APPEND SOURCE
    afd/accept.c
    afd/addresslist.c
    afd/bind.c
    afd/connect.c
    afd/connectdata.c
    afd/context.c
    afd/disconnect.c
    afd/dispatch.c
    afd/endpoint.c
    afd/events.c
    afd/info.c
    afd/listen.c
    afd/lock.c
    afd/owedsends.c
    afd/poll.c
    afd/rcvbuffers.c
    afd/rcvdgram.c
    afd/rcvqueue.c
    afd/rcvrequest.c
    afd/rcvstream.c
    afd/rcvurgent.c
    afd/requests.c
    afd/sendcontrol.c
    afd/senddgram.c
    afd/sendrequest.c
    afd/sendstream.c
    afd/sendwindow.c
    afd/superaccept.c
    afd/transmit.c
    afd/userbuffers.c
    afd/usermemory.c
    ../tdihelpers/tdi.c
    ../tdihelpers/tdiconn.c
    include/afd.h)

add_library(afd MODULE ${SOURCE} afd.rc)
target_link_libraries(afd ${PSEH_LIB})
set_module_type(afd kernelmodedriver)
add_importlibs(afd tdi netio ntoskrnl hal)
add_pch(afd include/afd.h SOURCE)
add_cd_file(TARGET afd DESTINATION libernt/system32/drivers FOR all)
add_registry_inf(afd_reg.inf)
