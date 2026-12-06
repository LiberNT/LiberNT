# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Window manager message queue host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME dwm.caption_edge COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/dwm-caption-edge-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(dwm.caption_edge PROPERTIES TIMEOUT 60)
    find_program(DWM_GLSLANG glslangValidator)
    if(DWM_GLSLANG)
        add_test(NAME dwm.caption_edge_hlsl COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/dwm-caption-edge-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --hlsl-only)
    endif()
    find_path(DWM_EGL_HEADERS EGL/egl.h)
    find_path(DWM_GL_HEADERS GL/gl.h)
    find_library(DWM_EGL_LIBRARY EGL)
    find_library(DWM_GL_LIBRARY GL)
    if(DWM_EGL_HEADERS AND DWM_GL_HEADERS AND DWM_EGL_LIBRARY AND DWM_GL_LIBRARY)
        add_test(NAME dwm.caption_edge_gl COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/dwm-caption-edge-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} --gpu-only)
        set_tests_properties(dwm.caption_edge_gl PROPERTIES TIMEOUT 60 ENVIRONMENT LIBGL_ALWAYS_SOFTWARE=1)
    endif()
    add_test(NAME win32k.send_timeout COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/send-timeout-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
if(Python3_Interpreter_FOUND)
    add_test(NAME win32k.flush_idle_frame COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/flush-idle-frame-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
if(Python3_Interpreter_FOUND)
    add_test(NAME win32k.same_mode_reset COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/same-mode-reset-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
