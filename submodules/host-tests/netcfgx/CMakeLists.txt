# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Test how the TCP/IP settings replace the default route
# COPYRIGHT:   Copyright 2026 LiberNT

set(route "${CMAKE_CURRENT_BINARY_DIR}/replace-default-route.h")
host_extract("${route}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/netcfgx/tcpipconf_notify.c"
    FUNCTIONS ReadRoutes ReplaceDefaultRoute)
add_executable(netcfgx_default_route default_route.c "${route}")
target_include_directories(netcfgx_default_route PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME netcfgx.default_route COMMAND netcfgx_default_route)

set(component "${CMAKE_CURRENT_BINARY_DIR}/apply-component.h")
host_extract("${component}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/netcfgx/tcpipconf_notify.c"
    FUNCTIONS INetCfgComponentControl_fnApplyPnpChanges)
set(apply "${CMAKE_CURRENT_BINARY_DIR}/apply-changes.h")
host_extract("${apply}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/netcfgx/netcfg_iface.c"
    FUNCTIONS ApplyOrCancelChanges INetCfg_fnApply)
add_executable(netcfgx_apply apply.c "${component}" "${apply}")
target_include_directories(netcfgx_apply PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME netcfgx.apply COMMAND netcfgx_apply)
