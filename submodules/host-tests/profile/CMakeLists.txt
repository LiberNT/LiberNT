# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Profile file handling host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(PROFILE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/kernel32/wine/profile.c)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/profile_find_code.h SOURCE ${PROFILE} FUNCTIONS PROFILE_Find)
host_c_test(NAME profile.find SOURCE t_find.c SOURCES ${CMAKE_CURRENT_BINARY_DIR}/profile_find_code.h
            INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
