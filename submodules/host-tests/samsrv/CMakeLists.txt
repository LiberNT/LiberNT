# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Register the SAM account-name cleanup fixture
# COPYRIGHT:   Copyright 2026 LiberNT

set(implementation "${CMAKE_CURRENT_BINARY_DIR}/account-name-implementation.h")
host_extract("${implementation}"
    SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/samsrv/domain.c"
    FUNCTIONS SampCheckAccountNameInDomain)
add_executable(samsrv_account_name_keys account-name-keys.c "${implementation}")
target_include_directories(samsrv_account_name_keys PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(samsrv_account_name_keys PRIVATE c_std_11)
add_test(NAME samsrv.account_name_keys COMMAND samsrv_account_name_keys)
