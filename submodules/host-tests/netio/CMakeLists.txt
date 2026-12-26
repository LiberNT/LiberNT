host_c_test(NAME netio.wfp_sid_length SOURCE t_wfp_sid_length.c COMPONENT netio)
host_c_test(NAME netio.wfp_stream SOURCE t_wfp_stream.c COMPONENT netio)
host_c_test(NAME netio.wsk_datagram SOURCE t_wsk_datagram.c COMPONENT netio
            DEFINES _POSIX_C_SOURCE=200809L # without the BSD types of the host, which winsock2.h declares too
            SOURCES ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdi.c
                    ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdiconn.c)
