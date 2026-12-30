# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Sign-in screen password decision host test
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

enable_language(CXX)
host_c_test(NAME msgina.logonuser SOURCE test.c COMPONENT msgina)

host_c_test(NAME msgina.wallpaper SOURCE t_wallpaper.cpp COMPONENT msgina SOURCES registry.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/advapi32 ${LIBERNT_BINARY_DIR}/dll/win32/advapi32)
