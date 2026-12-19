# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     First-boot component language defaults host test
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

add_executable(oobeapps_language test.c ${REACTOS_HOST_SOURCE_ROOT}/base/setup/libernt/applang.c)
target_compile_options(oobeapps_language PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra -Werror)
add_test(NAME oobeapps.language COMMAND oobeapps_language)

add_executable(oobeapps_detect detect.c)
target_compile_options(oobeapps_detect PRIVATE -Wall -Wextra -Werror)
add_test(NAME oobeapps.detect COMMAND oobeapps_detect ${REACTOS_HOST_SOURCE_ROOT}/base/setup/libernt/oobeapps.inf)

if(REACTOS_BINARY_DIR AND EXISTS "${REACTOS_BINARY_DIR}/boot/preinstall.cmake.lst")
    find_program(OOBE_PYTHON NAMES python3 python REQUIRED)
    load_cache("${REACTOS_BINARY_DIR}" READ_WITH_PREFIX image_ CMAKE_BUILD_TYPE CMAKE_CONFIGURATION_TYPES)
    add_test(NAME oobeapps.softgpu COMMAND "${OOBE_PYTHON}" -B "${CMAKE_CURRENT_SOURCE_DIR}/softgpu.py"
        "${REACTOS_HOST_SOURCE_ROOT}" "${REACTOS_BINARY_DIR}" ${image_CMAKE_BUILD_TYPE} ${image_CMAKE_CONFIGURATION_TYPES})
endif()
