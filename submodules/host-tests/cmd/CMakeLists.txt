# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Exercise the file command tests with controlled child lifetimes
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME cmd.fixture SOURCE fixture.c INCLUDES "${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests/include")
host_c_test(NAME cmd.move SOURCE move.c COMPONENT cmd)
if(HOSTWDK_WINDRES AND HOSTWDK_RC_CLANG)
    host_c_test(NAME cmd.prompt SOURCE prompt.c COMPONENT cmd)
    host_resources(cmd.prompt ${LIBERNT_HOST_SOURCE_ROOT}/base/shell/cmd/cmd.rc LANGUAGE_FR_FR)
endif()
host_c_test(NAME cmd.public_imports SOURCE pe_imports.c
    DEFINES "CMD_IMAGE_PATH=\"${LIBERNT_BINARY_DIR}/base/shell/cmd/cmd.exe\"")
