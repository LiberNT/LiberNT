# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Base API server host tests
# COPYRIGHT:   Copyright 2027 LiberNT

host_c_test(NAME basesrv.vdm_process SOURCE t_vdm_process.c COMPONENT basesrv)
host_c_test(NAME basesrv.sound_sentry SOURCE t_sound_sentry.c COMPONENT basesrv)

set(BASESRV ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/basesrv/init.c)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/basesrv_acl_code.h SOURCE ${BASESRV} FUNCTIONS CreateBaseAcls)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/basesrv_init_code.inc SOURCE ${BASESRV}
    BLOCKS "    Status = CreateBaseAcls(" "    ASSERT(NT_SUCCESS(Status))")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/basesrv_server_code.inc SOURCE ${BASESRV}
    BLOCKS "    Status = BaseInitializeStaticServerData(" "    if (!NT_SUCCESS(Status)) return Status")
host_c_test(NAME basesrv.init_acl SOURCE t_init_acl.c
            SOURCES ${CMAKE_CURRENT_BINARY_DIR}/basesrv_acl_code.h ${CMAKE_CURRENT_BINARY_DIR}/basesrv_init_code.inc
                    ${CMAKE_CURRENT_BINARY_DIR}/basesrv_server_code.inc
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
