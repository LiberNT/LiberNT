host_c_test(NAME win32k.display_layout SOURCE t_display_layout.c COMPONENT win32k)
host_c_test(NAME win32k.lost_monitor SOURCE t_lost_monitor.c COMPONENT win32k)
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

set(WIN32K_DIR ${REACTOS_HOST_SOURCE_ROOT}/subsystems/win/win32k)
set(WIN32K_MODE_OPTIONS -std=gnu99 -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable
    -Wno-unused-local-typedefs -fsanitize=address,undefined)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/failed_mode_registry_code.h SOURCE ${WIN32K_DIR}/user/ntuser/display.c
    FUNCTIONS IntStoreDisplaySettings? IntChangeDisplaySettings UserChangeDisplaySettings)
add_executable(win32k_failed_mode_registry t_failed_mode_registry.c ${CMAKE_CURRENT_BINARY_DIR}/failed_mode_registry_code.h)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/display_settings_writer_code.h SOURCE ${WIN32K_DIR}/user/ntuser/display.c
    FUNCTIONS RegWriteDisplaySettings)
add_executable(win32k_display_settings_writer t_display_settings_writer.c
    ${CMAKE_CURRENT_BINARY_DIR}/display_settings_writer_code.h)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/stored_mode_fallback_code.h SOURCE ${WIN32K_DIR}/gdi/eng/mdevobj.c
    FUNCTIONS MDEVOBJ_CreateFallbackPdev? MDEVOBJ_Create)
add_executable(win32k_stored_mode_fallback t_stored_mode_fallback.c ${CMAKE_CURRENT_BINARY_DIR}/stored_mode_fallback_code.h)
foreach(Test failed_mode_registry display_settings_writer stored_mode_fallback)
    target_compile_options(win32k_${Test} PRIVATE ${WIN32K_MODE_OPTIONS})
    target_link_options(win32k_${Test} PRIVATE -fsanitize=address,undefined)
    target_include_directories(win32k_${Test} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME win32k.${Test} COMMAND win32k_${Test})
endforeach()
