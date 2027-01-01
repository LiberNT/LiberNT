# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     OpenGL host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME opengl32.null_extension_string SOURCE t_null_extension_string.c COMPONENT opengl32
    DEFINES WINE_UNIX_LIB W32KAPI=)
host_c_test(NAME opengl32.evaluator_vertex SOURCE t_evaluator_vertex.c COMPONENT opengl32 INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/opengl/mesa LIBS m)
host_c_test(NAME opengl32.draw_buffer_count SOURCE t_draw_buffer_count.c COMPONENT opengl32
    DEFINES WINE_UNIX_LIB W32KAPI=)
