# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     OpenGL host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(opengl_make_context ${CMAKE_CURRENT_BINARY_DIR}/opengl_make_context.h)
host_extract(${opengl_make_context}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/opengl/opengl32/unix_wgl.c
    FUNCTIONS make_context_current)
host_c_test(NAME opengl32.null_extension_string SOURCE t_null_extension_string.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${opengl_make_context})
host_c_test(NAME opengl32.evaluator_vertex SOURCE t_evaluator_vertex.c COMPONENT opengl32 INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/opengl/mesa LIBS m)
