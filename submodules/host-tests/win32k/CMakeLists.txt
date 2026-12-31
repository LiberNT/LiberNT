add_compile_definitions(EXTRA_KERNEL_LIST_ENTRY_CHECKS)
host_c_test(NAME win32k.input_wakes_display SOURCE t_input_wakes_display.c COMPONENT win32kbase)
host_c_test(NAME win32k.hook_calls SOURCE t_hook_calls.c COMPONENT win32k)

host_c_test(NAME win32k.builtin_class_callback SOURCE t_builtin_class_callback.c COMPONENT win32kfull)
host_c_test(NAME win32k.region_ops SOURCE t_region_ops.c COMPONENT win32kbase)
host_c_test(NAME win32k.sysparams SOURCE t_sysparams.c COMPONENT win32kbase)
host_c_test(NAME win32k.gdi_handle SOURCE t_gdi_handle.c COMPONENT win32kbase)
host_c_test(NAME win32k.screen_cursor SOURCE t_screen_cursor.c COMPONENT win32kbase)
host_c_test(NAME win32k.dc_lifetime SOURCE t_dc_lifetime.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/gdi/xform.c)
host_c_test(NAME win32k.defer_window_pos SOURCE t_defer_window_pos.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/region.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/focus.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/ownertree.c)
set(window_link_code ${CMAKE_CURRENT_BINARY_DIR}/window_link_code.h)
host_extract(${window_link_code}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/window.c
    FUNCTIONS W32kUnlinkWindow W32kLinkWindow W32kLinkWindowAbove W32kLinkCreatedWindow)
host_c_test(NAME win32k.window_owner_tree SOURCE t_window_owner_tree.c COMPONENT win32kfull INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${window_link_code} ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/region.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/ownertree.c)
host_c_test(NAME win32k.monitor SOURCE t_monitor.c COMPONENT win32kbase)
host_c_test(NAME win32k.session_start SOURCE t_session_start.c COMPONENT win32kbase)
host_c_test(NAME win32k.defwnd SOURCE t_defwnd.c COMPONENT win32kfull)
host_c_test(NAME win32k.dce SOURCE t_dce.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/region.c)
host_c_test(NAME win32k.paint SOURCE t_paint.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/region.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.font_dc SOURCE t_font_dc.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/font/fontdc.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/font/fontnls.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/font/umfd.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/font/glyphcache.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/font/vertical.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/font/fonttext.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/gdi/draw.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/gdi/xform.c LIBS m)
set(font_gsub_oom ${CMAKE_CURRENT_BINARY_DIR}/font_gsub_oom.h)
host_extract(${font_gsub_oom}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/font/font.c
    FUNCTIONS get_GSUB_vert_feature)
host_c_test(NAME win32k.font_gsub_oom SOURCE t_font_gsub_oom.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${font_gsub_oom})
set(glyph_metrics ${CMAKE_CURRENT_BINARY_DIR}/glyph_metrics.h)
host_extract(${glyph_metrics}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/font/font.c
    FUNCTIONS get_glyph_outline char_at find_char_metrics load_char_metrics get_char_abc font_GetTextExtentExPoint font_GetTextExtentExPointI
        font_GetCharABCWidths font_GetCharABCWidthsI)
host_c_test(NAME win32k.glyph_metrics SOURCE t_glyph_metrics.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${glyph_metrics})
host_c_test(NAME win32k.window_picture SOURCE t_window_picture.c COMPONENT win32kfull)
set(bezier_code ${CMAKE_CURRENT_BINARY_DIR}/bezier_code.h)
host_extract(${bezier_code}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/gdi/path.c
    BLOCKS "#define W32K_BEZIER_SHIFT 4" "#define W32K_BEZIER_INITIAL 150"
        "#define W32K_BEZIER_MIDDLE(Mid, P1, P2) \\" "} W32K_BEZIER_OUTPUT, *PW32K_BEZIER_OUTPUT"
    FUNCTIONS W32kBezierCheck W32kBezierAppend W32kInternalBezier W32kBezierPoints)
host_c_test(NAME win32k.bezier_points SOURCE t_bezier_points.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${bezier_code} OPTIONS -fsanitize=shift -fsanitize-trap=shift)
host_c_test(NAME win32k.palette_format SOURCE t_palette_format.c COMPONENT win32kbase)
host_c_test(NAME win32k.dib_section SOURCE t_dib_section.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/gdi/dibinfo.c)
host_c_test(NAME win32k.select_bitmap SOURCE t_select_bitmap.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/region.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/gdi/xform.c)
host_c_test(NAME win32k.uipi_integrity SOURCE t_uipi_integrity.c COMPONENT win32kfull)
host_c_test(NAME win32k.eng_semaphore SOURCE t_eng_semaphore.c COMPONENT win32kbase)
host_c_test(NAME win32k.raw_device_change SOURCE t_raw_device_change.c COMPONENT win32kfull)
host_c_test(NAME win32k.callback_thread_exit SOURCE t_callback_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/marshal.c)
host_c_test(NAME win32k.wndproc_hook_thread_exit SOURCE t_wndproc_hook_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.winevent_thread_exit SOURCE t_winevent_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.input_hook_thread_exit SOURCE t_input_hook_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/input.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.clipboard_cache_thread_exit SOURCE t_clipboard_cache_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.swap_mouse_button SOURCE t_swap_mouse_button.c COMPONENT win32kfull)
host_c_test(NAME win32k.menu_thread_exit SOURCE t_menu_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.drag_thread_exit SOURCE t_drag_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/input.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.low_level_hook_thread_exit SOURCE t_low_level_hook_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.hit_test_thread_exit SOURCE t_hit_test_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.cbt_create_thread_exit SOURCE t_cbt_create_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.sent_win_event SOURCE t_sent_win_event.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.broadcast_send_thread_exit SOURCE t_broadcast_send_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.mouse_translate_thread_exit SOURCE t_mouse_translate_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/input.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.dde_unpack_thread_exit SOURCE t_dde_unpack_thread_exit.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/threadlock.c)
host_c_test(NAME win32k.redirect SOURCE t_redirect.c COMPONENT win32kfull)
host_c_test(NAME win32k.compose SOURCE t_compose.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kfull/childframe.c ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/region.c)
host_c_test(NAME win32k.child_frame SOURCE t_child_frame.c COMPONENT win32kfull SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/win32kbase/region.c)
host_c_test(NAME win32k.dxpub SOURCE t_dxpub.c COMPONENT win32kfull)
host_c_test(NAME win32k.directflip SOURCE t_directflip.c COMPONENT win32kfull)
host_c_test(NAME win32k.dwmattr SOURCE t_dwmattr.c COMPONENT win32kfull)
host_c_test(NAME win32k.gpuout SOURCE t_gpuout.c COMPONENT win32kfull)
host_c_test(NAME win32k.frameattr SOURCE t_frameattr.c COMPONENT win32kfull)
host_c_test(NAME win32k.dwmread SOURCE t_dwmread.c COMPONENT win32kfull)
host_c_test(NAME win32k.screen_copy SOURCE t_screen_copy.c COMPONENT win32kfull
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/dxsdk ${LIBERNT_BINARY_DIR}/sdk/include/dxsdk
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/cdd/present.c)
host_c_test(NAME win32k.winread SOURCE t_winread.c COMPONENT win32kfull)
host_c_test(NAME win32k.glyph_cache SOURCE t_glyph_cache.c COMPONENT win32kfull)
host_c_test(NAME win32k.window_prop SOURCE t_window_prop.c COMPONENT win32kfull)
host_c_test(NAME win32k.system_icon SOURCE t_system_icon.c COMPONENT win32kfull)
host_c_test(NAME win32k.lntspi SOURCE t_lntspi.c COMPONENT win32kfull)
host_c_test(NAME win32k.arrange_zones SOURCE t_arrange_zones.c COMPONENT win32kfull)
host_c_test(NAME win32k.scroll_metrics SOURCE t_scroll_metrics.c COMPONENT win32kfull)
host_c_test(NAME win32k.screen_pointer SOURCE t_screen_pointer.c COMPONENT win32kfull)
host_c_test(NAME win32k.shutdown_walk SOURCE t_shutdown_walk.c COMPONENT winsrv)
host_c_test(NAME win32k.shutdown_request SOURCE t_shutdown_request.c COMPONENT win32kfull)
host_c_test(NAME win32k.boot_display SOURCE t_boot_display.c COMPONENT win32kfull)
host_c_test(NAME win32k.display_devices SOURCE t_display_devices.c COMPONENT win32kbase)
host_c_test(NAME win32k.api_hook SOURCE t_api_hook.c COMPONENT win32kfull)

set(tile_windows_code ${CMAKE_CURRENT_BINARY_DIR}/tile_windows_code.h)
host_extract(${tile_windows_code}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/user32/win.c
    FUNCTIONS should_move_window TileWindows)
host_c_test(NAME win32k.tile_windows SOURCE t_tile_windows.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${tile_windows_code})

set(msgbox_types ${CMAKE_CURRENT_BINARY_DIR}/msgbox_types.h)
host_extract(${msgbox_types}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/user32/msgbox.c
    BLOCKS "struct ThreadWindows" "};")
set(msgbox_enumproc ${CMAKE_CURRENT_BINARY_DIR}/msgbox_enumproc.h)
host_extract(${msgbox_enumproc}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/user32/msgbox.c
    FUNCTIONS MSGBOX_EnumProc)
set(msgbox_taskmodal_block ${CMAKE_CURRENT_BINARY_DIR}/msgbox_taskmodal_block.h)
host_extract(${msgbox_taskmodal_block}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/user32/msgbox.c
    BLOCKS "    if ((msgbox->dwStyle & MB_TASKMODAL) && (msgbox->hwndOwner==NULL))" "    }")
host_c_test(NAME win32k.msgbox_oom SOURCE t_msgbox_oom.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${msgbox_types} ${msgbox_enumproc} ${msgbox_taskmodal_block})

set(winstation_enum_names ${CMAKE_CURRENT_BINARY_DIR}/winstation_enum_names.h)
host_extract(${winstation_enum_names}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/user32/winstation.c
    FUNCTIONS enum_names)
host_c_test(NAME win32k.winstation_oom SOURCE t_winstation_oom.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${winstation_enum_names} OPTIONS -ftrivial-auto-var-init=pattern)

set(freetype_copy_name ${CMAKE_CURRENT_BINARY_DIR}/freetype_copy_name.h)
host_extract(${freetype_copy_name}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/fontdrvhost/freetype.c
    FUNCTIONS copy_name_table_string)
host_c_test(NAME win32k.freetype_oom SOURCE t_freetype_oom.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${freetype_copy_name})

set(metafile_exttextout ${CMAKE_CURRENT_BINARY_DIR}/metafile_exttextout.h)
host_extract(${metafile_exttextout}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi32full/metafile.c
    FUNCTIONS MF_Play_MetaExtTextOut)
host_c_test(NAME win32k.metafile_exttextout SOURCE t_metafile_exttextout.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${metafile_exttextout})

set(linebreak_code ${CMAKE_CURRENT_BINARY_DIR}/linebreak_code.h)
host_extract(${linebreak_code}
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/subsystems/win/win32k/gdi32full/uniscribe/breaking.c
    BLOCKS "enum breaking_types {" "};" "enum breaking_class {" "};"
    FROM "static inline void else_break")
host_c_test(NAME win32k.linebreak_bounds SOURCE t_linebreak_bounds.c INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
    SOURCES ${linebreak_code} OPTIONS -fsanitize=address LIBS asan)
