host_c_test(NAME netio.wfp_sid_length SOURCE t_wfp_sid_length.c COMPONENT netio)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/wfp_copy_size.h
             SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/netio/wfp/engine.c
             FUNCTIONS WfpValueSize WfpFilterCopySize)
host_c_test(NAME netio.wfp_copy_size SOURCE t_wfp_copy_size.c COMPONENT netio
            SOURCES ${CMAKE_CURRENT_BINARY_DIR}/wfp_copy_size.h
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
host_c_test(NAME netio.wfp_stream SOURCE t_wfp_stream.c COMPONENT netio)
host_c_test(NAME netio.wsk_datagram SOURCE t_wsk_datagram.c COMPONENT netio
            DEFINES _POSIX_C_SOURCE=200809L # without the BSD types of the host, which winsock2.h declares too
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdi.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdiconn.c)
host_c_test(NAME netio.wsk_order SOURCE t_wsk_order.c COMPONENT netio
            DEFINES _POSIX_C_SOURCE=200809L
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdi.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/tdihelpers/tdiconn.c)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/netio_listen_code.h
             SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/network/netio/netio.c
             BLOCKS "typedef struct _DEFERRED_REQUEST" "} DEFERRED_REQUEST"
                    "typedef struct _WSK_SOCKET_INTERNAL" "} WSK_SOCKET_INTERNAL"
                    "typedef struct _LISTEN_CONTEXT" "} LISTEN_CONTEXT"
             FUNCTIONS DereferenceListen QueueListening ListenEventWorker)
host_c_test(NAME netio.listen_completion_lifetime SOURCE t_listen_completion_lifetime.c COMPONENT netio
            DEFINES _POSIX_C_SOURCE=200809L
            SOURCES ${CMAKE_CURRENT_BINARY_DIR}/netio_listen_code.h
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
