# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build system helper host regression tests
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME buildsys.basicrender_package COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/basicrender-package-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cmake ${CMAKE_COMMAND})
    add_test(NAME buildsys.spec2def_forward_arch COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/spec2def-forward-arch-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cmake ${CMAKE_COMMAND})
    add_test(NAME buildsys.softgpu_d3d_source COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/softgpu-d3d-source-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cmake ${CMAKE_COMMAND})
endif()
