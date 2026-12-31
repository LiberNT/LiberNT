# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Image-list teardown ordering host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT Project

add_executable(imagelist_teardown
    t_teardown.c
    deps_current.c
    deps_reference.c)
target_include_directories(imagelist_teardown PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${REACTOS_HOST_SOURCE_ROOT}/base/applications/mscutils/servman)
target_compile_options(imagelist_teardown PRIVATE -Wall -Wextra -Wno-unused-parameter)
add_test(NAME imagelist.teardown COMMAND imagelist_teardown)
