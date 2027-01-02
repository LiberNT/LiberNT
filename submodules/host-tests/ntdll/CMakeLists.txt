# PROJECT:     ReactOS host-native tests
# FILE:        submodules/host-tests/ntdll/CMakeLists.txt
# PURPOSE:     NTDLL host-test build configuration
#
# SPDX-FileCopyrightText: 2026 Ahmed ARIF
# SPDX-License-Identifier: GPL-3.0-only

host_c_test(NAME ntdll_cfg SOURCE t_cfg.c COMPONENT ntdll ARCH arm64 OPTIONS -O2 LIBS pthread TIMEOUT 20)
host_c_test(NAME ntdll_cfg_asan SOURCE t_cfg.c COMPONENT ntdll ARCH arm64 OPTIONS -O1 -fsanitize=address,undefined
    -fno-omit-frame-pointer LIBS -fsanitize=address,undefined pthread TIMEOUT 20)
host_c_test(NAME ntdll_cfg_tsan SOURCE t_cfg.c COMPONENT ntdll ARCH arm64 OPTIONS -O1 -fsanitize=thread
    LIBS -fsanitize=thread pthread TIMEOUT 20)

host_c_test(NAME ntdll.arguments SOURCE arguments.c COMPONENT ntdll)
host_c_test(NAME ntdll.load SOURCE load.c COMPONENT ntdll)
host_c_test(NAME ntdll.names SOURCE names.c COMPONENT ntdll)
host_c_test(NAME ntdll.redirect SOURCE redirect.c COMPONENT ntdll)
host_c_test(NAME ntdll.modules SOURCE modules.c COMPONENT ntdll)
host_c_test(NAME ntdll.forward SOURCE forward.c COMPONENT ntdll)
host_c_test(NAME ntdll.attach SOURCE attach.c COMPONENT ntdll)
host_c_test(NAME ntdll.options SOURCE options.c COMPONENT ntdll)
host_c_test(NAME ntdll.process SOURCE process.c COMPONENT ntdll)
host_c_test(NAME ntdll.tls SOURCE tls.c COMPONENT ntdll)