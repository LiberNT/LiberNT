# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SpacemiT P1 PMIC register host regression test
# COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>

add_executable(k1xpmic_lpo test.c ${REACTOS_HOST_SOURCE_ROOT}/drivers/base/k1xpmic/p1rtc.c)
target_include_directories(k1xpmic_lpo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/base/k1xpmic)
target_compile_options(k1xpmic_lpo PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra)
add_test(NAME k1xpmic.lpo COMMAND k1xpmic_lpo)
