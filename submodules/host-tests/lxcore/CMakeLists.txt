# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Linux subsystem device list tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME lxcore.pci_functions SOURCE t_pci_functions.c COMPONENT lxcore)
host_c_test(NAME lxcore.sync SOURCE t_sync.c COMPONENT lxcore)
host_c_test(NAME lxcore.interop SOURCE t_interop.c COMPONENT lxcore)

set(lxcore_dir "${LIBERNT_HOST_SOURCE_ROOT}/subsystems/linux/lxcore")
host_c_test(NAME lxcore.lock_order SOURCE t_lock_order.c COMPONENT lxcore
    SOURCES ${lxcore_dir}/process.c ${lxcore_dir}/cred.c ${lxcore_dir}/ns.c ${lxcore_dir}/file.c ${lxcore_dir}/sys.c)
set(lxcore_files_sources ${lxcore_dir}/process.c ${lxcore_dir}/cred.c ${lxcore_dir}/ns.c ${lxcore_dir}/drvfs.c ${lxcore_dir}/file.c ${lxcore_dir}/fs.c)
host_c_test(NAME lxcore.lookup SOURCE t_lookup.c COMPONENT lxcore SOURCES ${lxcore_files_sources})
host_c_test(NAME lxcore.search SOURCE t_search.c COMPONENT lxcore SOURCES ${lxcore_files_sources})
host_c_test(NAME lxcore.key_namespace SOURCE t_key_namespace.c COMPONENT lxcore
    SOURCES ${lxcore_dir}/process.c ${lxcore_dir}/cred.c ${lxcore_dir}/file.c)
host_c_test(NAME lxcore.unix_bind SOURCE t_unix_bind.c COMPONENT lxcore LIBS pthread
    SOURCES ${lxcore_dir}/process.c ${lxcore_dir}/cred.c ${lxcore_dir}/ns.c ${lxcore_dir}/file.c ${lxcore_dir}/poll.c)
host_c_test(NAME lxcore.unix_receive SOURCE t_unix_receive.c COMPONENT lxcore
    OPTIONS -fsanitize=address -fno-omit-frame-pointer -ftrivial-auto-var-init=pattern LIBS -fsanitize=address pthread
    SOURCES ${lxcore_dir}/process.c ${lxcore_dir}/cred.c ${lxcore_dir}/ns.c ${lxcore_dir}/file.c ${lxcore_dir}/poll.c)
host_c_test(NAME lxcore.unix_limits SOURCE t_unix_limits.c COMPONENT lxcore
    OPTIONS -fsanitize=address -fno-omit-frame-pointer -ftrivial-auto-var-init=pattern LIBS -fsanitize=address pthread
    SOURCES ${lxcore_dir}/process.c ${lxcore_dir}/cred.c ${lxcore_dir}/ns.c ${lxcore_dir}/file.c ${lxcore_dir}/poll.c)
host_c_test(NAME lxcore.inet_limits SOURCE t_inet_limits.c COMPONENT lxcore
    OPTIONS "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/hostsockets.h" -fsanitize=address -fno-omit-frame-pointer
        -ftrivial-auto-var-init=pattern
    LIBS -fsanitize=address pthread
    SOURCES ${lxcore_dir}/process.c ${lxcore_dir}/cred.c ${lxcore_dir}/ns.c ${lxcore_dir}/file.c ${lxcore_dir}/poll.c
        ${lxcore_dir}/fs.c ${lxcore_dir}/socket.c ${lxcore_dir}/netlink.c)
host_c_test(NAME lxcore.inet_shutdown SOURCE t_inet_shutdown.c COMPONENT lxcore
    OPTIONS "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/hostsockets.h" -fsanitize=address -fno-omit-frame-pointer
        -ftrivial-auto-var-init=pattern
    LIBS -fsanitize=address pthread
    SOURCES ${lxcore_dir}/process.c ${lxcore_dir}/cred.c ${lxcore_dir}/ns.c ${lxcore_dir}/file.c ${lxcore_dir}/poll.c
        ${lxcore_dir}/fs.c ${lxcore_dir}/socket.c ${lxcore_dir}/netlink.c)
