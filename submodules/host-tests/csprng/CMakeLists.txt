# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Process random number generator host tests
# COPYRIGHT:   Copyright 2027 LiberNT

host_c_test(NAME csprng.reseed SOURCE t_reseed.c COMPONENT csprng
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/3rdparty/mbedtls/chacha20.c
            CASES version copies sandbox failure race detach stale stale_detach)
