# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Host regression tests of msctf
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)
host_c_test(NAME msctf.cookies SOURCE t_cookies.cpp COMPONENT msctf TIMEOUT 60
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/base/ctf/cicero)
