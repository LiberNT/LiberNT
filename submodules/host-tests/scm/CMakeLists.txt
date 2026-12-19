# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Service control manager host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(SCM_RCP_SERVER ${REACTOS_HOST_SOURCE_ROOT}/base/system/services/rpcserver.c)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/scm_canon_code.h SOURCE ${SCM_RCP_SERVER} FUNCTIONS ScmCanonDriverImagePath)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/scm_convert_code.inc SOURCE ${SCM_RCP_SERVER}
    BLOCKS "        dwError = ScmCanonDriverImagePath(dwStartType," "            goto done;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/scm_cleanup_code.inc SOURCE ${SCM_RCP_SERVER}
    BLOCKS "    if (lpImagePath != NULL)" "        HeapFree(GetProcessHeap(), 0, lpImagePath);")
host_c_test(NAME scm.service_path SOURCE t_service_path.c
            SOURCES ${CMAKE_CURRENT_BINARY_DIR}/scm_canon_code.h ${CMAKE_CURRENT_BINARY_DIR}/scm_convert_code.inc
                    ${CMAKE_CURRENT_BINARY_DIR}/scm_cleanup_code.inc
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
