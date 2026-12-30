# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Application compatibility library tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(ApphelpInclude ${LIBERNT_HOST_SOURCE_ROOT}/dll/appcompat/apphelp)

host_c_test(NAME apphelp.query SOURCE t_query.c INCLUDES ${ApphelpInclude} DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_)
host_c_test(NAME apphelp.file_attributes SOURCE t_file_attributes.c INCLUDES ${ApphelpInclude} DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_)
host_c_test(NAME apphelp.database_file SOURCE t_database_file.c SOURCES ${ApphelpInclude}/sdbread.c INCLUDES ${ApphelpInclude} DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_)
host_c_test(NAME apphelp.shim_engine SOURCE t_shim_engine.c INCLUDES ${ApphelpInclude} ${LIBERNT_HOST_SOURCE_ROOT}/dll/appcompat/shims/shimlib DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_)
host_c_test(NAME apphelp.database_read SOURCE t_database_read.c INCLUDES ${ApphelpInclude} DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_)
host_c_test(NAME apphelp.run_check SOURCE t_run_check.c INCLUDES ${ApphelpInclude} DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_)
host_c_test(NAME apphelp.layers SOURCE t_layers.c INCLUDES ${ApphelpInclude} DEFINES UNICODE _UNICODE _WINSOCK2API_ _WINSOCKAPI_)
