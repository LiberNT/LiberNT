host_c_test(NAME netio.wfp_sid_length SOURCE t_wfp_sid_length.c COMPONENT netio)
host_c_test(NAME netio.wfp_stream SOURCE t_wfp_stream.c COMPONENT netio)
host_c_test(NAME netio.wsk_datagram SOURCE t_wsk_datagram.c COMPONENT netio
            DEFINES _POSIX_C_SOURCE=200809L # without the BSD types of the host, which winsock2.h declares too
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdi.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdiconn.c)
host_c_test(NAME netio.wsk_order SOURCE t_wsk_order.c COMPONENT netio
            DEFINES _POSIX_C_SOURCE=200809L
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdi.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdiconn.c)

host_c_test(NAME netio.listen_completion_lifetime SOURCE t_listen_completion_lifetime.c COMPONENT netio
            DEFINES _POSIX_C_SOURCE=200809L
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
