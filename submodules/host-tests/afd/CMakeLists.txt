# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Socket driver host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

set(Afd ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/afd/afd)
set(TdiHelpers ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tdihelpers)

# The complete driver on a transport that the test plays
set(AfdDriver ${Afd}/accept.c ${Afd}/addresslist.c ${Afd}/bind.c ${Afd}/connect.c ${Afd}/connectdata.c ${Afd}/context.c ${Afd}/disconnect.c
              ${Afd}/dispatch.c ${Afd}/endpoint.c ${Afd}/events.c ${Afd}/info.c ${Afd}/listen.c ${Afd}/lock.c ${Afd}/owedsends.c
              ${Afd}/poll.c ${Afd}/rcvbuffers.c ${Afd}/rcvdgram.c ${Afd}/rcvqueue.c ${Afd}/rcvrequest.c ${Afd}/rcvstream.c
              ${Afd}/rcvurgent.c ${Afd}/requests.c
              ${Afd}/sendcontrol.c ${Afd}/senddgram.c ${Afd}/sendrequest.c ${Afd}/sendstream.c ${Afd}/sendwindow.c ${Afd}/superaccept.c
              ${Afd}/transmit.c ${Afd}/userbuffers.c ${Afd}/usermemory.c ${TdiHelpers}/tdi.c ${TdiHelpers}/tdiconn.c)

host_c_test(NAME afd.receive SOURCE t_receive.c COMPONENT afd
            SOURCES socket.c capture.c stream.c ending.c urgent.c datagram.c shutdown.c closing.c driver.c polling.c
                    sending.c accepting.c ${AfdDriver}
            OPTIONS "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/names.h"
                    -fsanitize=address,undefined -fno-omit-frame-pointer
            LIBS -fsanitize=address,undefined)

host_c_test(NAME afd.info SOURCE info.c COMPONENT afd
            SOURCES socket.c ${AfdDriver}
            OPTIONS "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/names.h"
                    -fsanitize=address,undefined -fno-omit-frame-pointer
            LIBS -fsanitize=address,undefined -Wl,--wrap=IoBuildDeviceIoControlRequest)

host_c_test(NAME afd.connect SOURCE t_connect.c COMPONENT afd
            SOURCES socket.c binding.c context.c connecting.c connectex.c connectbytes.c ${AfdDriver}
            OPTIONS "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/names.h"
                    -fsanitize=address,undefined -fno-omit-frame-pointer
            LIBS -fsanitize=address,undefined)
