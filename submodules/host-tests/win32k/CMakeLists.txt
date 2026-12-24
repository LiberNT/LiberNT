host_c_test(NAME win32k.display_layout SOURCE t_display_layout.c COMPONENT win32k)
host_c_test(NAME win32k.lost_monitor SOURCE t_lost_monitor.c COMPONENT win32k)
host_c_test(NAME win32k.removed_display_in_use SOURCE t_removed_display_in_use.c COMPONENT win32k)
host_c_test(NAME win32k.failed_display_attach SOURCE t_failed_display_attach.c COMPONENT win32k)
host_c_test(NAME win32k.new_display_mode SOURCE t_new_display_mode.c COMPONENT win32k)
host_c_test(NAME win32k.display_paths SOURCE t_display_paths.c COMPONENT user32)
host_c_test(NAME win32k.display_info_calls SOURCE t_display_info_calls.c COMPONENT user32)
host_c_test(NAME win32k.find_cursor_icon SOURCE t_find_cursor_icon.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_open_trace SOURCE t_desktop_open_trace.c COMPONENT win32k)
host_c_test(NAME win32k.display_settings_type SOURCE t_display_settings_type.c COMPONENT win32k)
host_c_test(NAME win32k.change_display_settings_partial SOURCE t_change_display_settings_partial.c COMPONENT win32k)
host_c_test(NAME win32k.boot_display_window SOURCE t_boot_display_window.c COMPONENT win32k)
host_c_test(NAME win32k.region_count SOURCE t_region_count.c COMPONENT win32k)
host_c_test(NAME win32k.debug_channels SOURCE t_debug_channels.c COMPONENT win32k
    OPTIONS -fsanitize=pointer-overflow -fno-sanitize-recover=pointer-overflow
    LIBS -fsanitize=pointer-overflow)
host_c_test(NAME win32k.system_menu_bar SOURCE t_system_menu_bar.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_assistance_key SOURCE t_desktop_assistance_key.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_text SOURCE t_desktop_text.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_paint_area SOURCE t_desktop_paint_area.c COMPONENT win32k)
host_c_test(NAME win32k.win_space_hotkey SOURCE t_win_space_hotkey.c COMPONENT win32k)
host_c_test(NAME win32k.keyboard_layout_filter SOURCE t_keyboard_layout_filter.c COMPONENT win32k)
host_c_test(NAME win32k.printscreen_snap SOURCE t_printscreen_snap.c COMPONENT win32k)
host_c_test(NAME win32k.video_callout SOURCE t_video_callout.c COMPONENT win32k)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/mouse_accel_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/user/ntuser/mouse.c
    BLOCKS "#define MOUSE_CURVE_POINTS" "static LONGLONG gMouseAccelRemainder"
    FUNCTIONS IntMouseAccelApplyGain IntApplyMouseAcceleration)
add_executable(win32k_mouse_accel t_mouse_accel.c ${CMAKE_CURRENT_BINARY_DIR}/mouse_accel_code.h)
target_compile_options(win32k_mouse_accel PRIVATE -std=gnu11 -g -O1 -Wall -fsanitize=undefined -fno-sanitize-recover=undefined
                       -fno-omit-frame-pointer)
target_link_options(win32k_mouse_accel PRIVATE -fsanitize=undefined)
target_include_directories(win32k_mouse_accel PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME win32k.mouse_accel COMMAND win32k_mouse_accel)
set_tests_properties(win32k.mouse_accel PROPERTIES TIMEOUT 30)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/glyph_outline_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi/ntgdi/freetype.c
    FUNCTIONS IntIsIdentityMat2 IntGetGlyphAdvance64 ftGdiGetGlyphOutline)
add_executable(win32k_glyph_outline_race t_glyph_outline_race.c ${CMAKE_CURRENT_BINARY_DIR}/glyph_outline_code.h)
target_compile_options(win32k_glyph_outline_race PRIVATE -std=gnu11 -g -O1 -Wall -Wno-unused -Wno-unused-parameter -fno-sanitize-recover=address -fsanitize=address)
target_link_options(win32k_glyph_outline_race PRIVATE -fsanitize=address)
target_include_directories(win32k_glyph_outline_race PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/freetype/include)
add_test(NAME win32k.glyph_outline_race COMMAND win32k_glyph_outline_race)

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME win32k.flush_idle_frame COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/flush-idle-frame-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME win32k.same_mode_reset COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/same-mode-reset-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME dwm.stretch COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/dwm-stretch-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME win32k.cdd_stretched_surface COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cdd-stretched-surface-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME dwm.native_driver COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/dwm-native-driver-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
