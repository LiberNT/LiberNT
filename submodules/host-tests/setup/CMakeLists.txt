# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Setup component download error handling regression
# COPYRIGHT:   Copyright 2026 LiberNT contributors

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME setup.fex_package
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/package-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cmake ${CMAKE_COMMAND})
