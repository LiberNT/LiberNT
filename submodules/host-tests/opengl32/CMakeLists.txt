# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     OpenGL present host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME opengl32.gdi_blt_via_gdi SOURCE t_gdi_blt_via_gdi.c COMPONENT opengl32)
host_c_test(NAME opengl32.icd_loader SOURCE t_icd_loader.c COMPONENT opengl32)
host_c_test(NAME opengl32.font_display_lists SOURCE t_font_display_lists.c COMPONENT opengl32 LIBS m)
host_c_test(NAME opengl32.evaluator_vertex SOURCE t_evaluator_vertex.c COMPONENT opengl32 INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/opengl/mesa LIBS m)
