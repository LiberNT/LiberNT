host_c_test(NAME win32k.capture_affinity SOURCE t_capture_affinity.c COMPONENT win32k)
host_c_test(NAME win32k.display_layout SOURCE t_display_layout.c COMPONENT win32k)
host_c_test(NAME win32k.lost_monitor SOURCE t_lost_monitor.c COMPONENT win32k)
host_c_test(NAME win32k.returning_monitor SOURCE t_returning_monitor.c COMPONENT win32k)
host_c_test(NAME win32k.attach_display_failure SOURCE t_attach_display_failure.c COMPONENT win32k)
host_c_test(NAME win32k.display_join SOURCE t_display_join.c COMPONENT win32k)
host_c_test(NAME win32k.new_display_mode SOURCE t_new_display_mode.c COMPONENT win32k)
host_c_test(NAME win32k.display_paths SOURCE t_display_paths.c COMPONENT user32)
host_c_test(NAME win32k.display_info_calls SOURCE t_display_info_calls.c COMPONENT user32)
host_c_test(NAME win32k.find_cursor_icon SOURCE t_find_cursor_icon.c COMPONENT win32k)
host_c_test(NAME win32k.input_wait_lock SOURCE t_input_wait_lock.c COMPONENT win32k
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/user/ntuser/msgqueue.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/user/ntuser/message.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/user/ntuser/cursoricon.c)
host_c_test(NAME win32k.input_wakes_display SOURCE t_input_wakes_display.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_open_trace SOURCE t_desktop_open_trace.c COMPONENT win32k)
host_c_test(NAME win32k.display_settings_type SOURCE t_display_settings_type.c COMPONENT win32k)
host_c_test(NAME win32k.change_display_settings_partial SOURCE t_change_display_settings_partial.c COMPONENT win32k)
host_c_test(NAME win32k.boot_display_window SOURCE t_boot_display_window.c COMPONENT win32k)
host_c_test(NAME win32k.region_count SOURCE t_region_count.c COMPONENT win32k)
host_c_test(NAME win32k.debug_channels SOURCE t_debug_channels.c COMPONENT win32k
    OPTIONS -fsanitize=pointer-overflow -fno-sanitize-recover=pointer-overflow
    LIBS -fsanitize=pointer-overflow)
host_c_test(NAME win32k.rle_delta SOURCE t_rle_delta.c COMPONENT win32k
    OPTIONS -fsanitize=address,undefined -fno-sanitize-recover=undefined
    LIBS -fsanitize=address,undefined)
host_c_test(NAME win32k.dib_color_table SOURCE t_dib_color_table.c COMPONENT win32k
    OPTIONS -fsanitize=address -fno-omit-frame-pointer
    LIBS -fsanitize=address)
host_c_test(NAME win32k.dde_post_data SOURCE t_dde_post_data.c COMPONENT win32k
    OPTIONS -fsanitize=address -fno-omit-frame-pointer
    LIBS -fsanitize=address)
host_c_test(NAME win32k.text_break SOURCE t_text_break.c COMPONENT win32k
    OPTIONS -Wno-incompatible-pointer-types)
host_c_test(NAME win32k.system_menu_bar SOURCE t_system_menu_bar.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_assistance_key SOURCE t_desktop_assistance_key.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_text SOURCE t_desktop_text.c COMPONENT win32k)
host_c_test(NAME win32k.desktop_paint_area SOURCE t_desktop_paint_area.c COMPONENT win32k)
host_c_test(NAME win32k.win_space_hotkey SOURCE t_win_space_hotkey.c COMPONENT win32k)
host_c_test(NAME win32k.keyboard_layout_filter SOURCE t_keyboard_layout_filter.c COMPONENT win32k)
host_c_test(NAME win32k.printscreen_snap SOURCE t_printscreen_snap.c COMPONENT win32k)
host_c_test(NAME win32k.video_callout SOURCE t_video_callout.c COMPONENT win32k)
host_c_test(NAME win32k.first_desktop SOURCE t_first_desktop.c COMPONENT win32k)
host_c_test(NAME win32k.freed_event_device SOURCE t_freed_event_device.c COMPONENT win32k)
host_c_test(NAME win32k.user_handle_table SOURCE t_user_handle_table.c COMPONENT win32k)
host_c_test(NAME win32k.hook_calls SOURCE t_hook_calls.c COMPONENT win32k)
host_c_test(NAME win32k.removed_only_display SOURCE t_removed_only_display.c COMPONENT win32k)
host_c_test(NAME win32k.unplugged_only_display SOURCE t_unplugged_only_display.c COMPONENT win32k)
host_c_test(NAME win32k.removed_device_wait SOURCE t_removed_device_wait.c COMPONENT win32k)
host_c_test(NAME win32k.display_sequences SOURCE t_display_sequences.c COMPONENT win32k)

host_c_test(NAME win32k.mouse_accel SOURCE t_mouse_accel.c COMPONENT win32k TIMEOUT 30
    OPTIONS -fsanitize=undefined -fno-sanitize-recover=undefined -fno-sanitize=alignment LIBS -fsanitize=undefined)

host_c_test(NAME win32k.font_match_replay SOURCE t_font_replay.c COMPONENT win32k
    OPTIONS -Wno-incompatible-pointer-types)

host_c_test(NAME win32k.wow64_pointer_info SOURCE t_wow64_pointer_info.c COMPONENT wow64win)

# The two drag harnesses drive statements inside the move loop and frame builder.
# Track their sources so an incremental build regenerates the fixtures too.
function(drag_fixture Header Source First Last)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${Source}")
    file(READ "${Source}" Text)
    string(FIND "\n${Text}" "\n${First}" Begin)
    if(Begin LESS 0)
        message(FATAL_ERROR "Missing start of ${Header} in ${Source}")
    endif()
    string(SUBSTRING "${Text}" ${Begin} -1 Text)
    string(FIND "${Text}" "\n${Last}" End)
    if(End LESS 0)
        message(FATAL_ERROR "Missing end of ${Header} in ${Source}")
    endif()
    string(SUBSTRING "${Text}" ${End} -1 Tail)
    string(REGEX MATCH "^\n[^\n]*" LastLine "${Tail}")
    string(SUBSTRING "${Text}" 0 ${End} Body)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${Header}" CONTENT "${Body}${LastLine}\n")
endfunction()

set(DragSource ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/user/ntuser)
set(DragDwm ${LIBERNT_HOST_SOURCE_ROOT}/base/system/dwm)
drag_fixture(drag_flags.h ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/dwmframe.h
    "#define DWM_LWA_COLORKEY " "#define DWM_WINDOW_DX_UNSCALED ")
drag_fixture(frame_shadow.h ${DragSource}/composition.c
    "            if ((!(w->style & (WS_MINIMIZE | WS_MAXIMIZE))" "            }")
drag_fixture(shadow_effects.h ${DragDwm}/settings.h
    "#define DWM_EFFECT_ANIMATIONS " "#define DWM_EFFECT_ALL ")
drag_fixture(apply_shadow.h ${DragDwm}/settings.c
    "    if (!(Effects & DWM_EFFECT_SHADOWS)" "        Window->LayerFlags &= ~DWM_WINDOW_NC_SHADOW;")
drag_fixture(drag_setter.h ${DragSource}/composition.c
    "VOID\nIntCompositionSetRemoteDragActive(" "}")
drag_fixture(drag_position.h ${DragSource}/nonclient.c
    "                    BOOL bRedirectedMove =" "                    if (hrgnNew) GreDeleteObject(hrgnNew);")
drag_fixture(drag_exit.h ${DragSource}/nonclient.c
    "      if (msg.message == WM_KEYDOWN && (msg.wParam == VK_RETURN" "      }")
drag_fixture(drag_cleanup.h ${DragSource}/nonclient.c
    "   if (RemoteDragActive)" "      IntCompositionSetRemoteDragActive(pwnd, FALSE);")

foreach(Test IN ITEMS drag_shadow drag_position)
    add_executable(win32k_${Test} t_${Test}.c)
    target_include_directories(win32k_${Test} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME win32k.${Test} COMMAND win32k_${Test})
endforeach()
