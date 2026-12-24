# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Direct3D 9 on 12 host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME d3d9on12.dxbc_hash COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/dxbc-hash-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cxx ${CMAKE_CXX_COMPILER})
endif()
