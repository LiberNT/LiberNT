# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     DirectX graphics kernel host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(v3d42_ct1_test v3d42-ct1-test.c)
add_test(NAME dxgkrnl.v3d42_ct1 COMMAND v3d42_ct1_test)
host_c_test(NAME dxgkrnl.v3d42_phase SOURCE v3d42-phase-test.c COMPONENT softgpu)
add_executable(v3d42_tfu_test v3d42-tfu-test.c)
add_test(NAME dxgkrnl.v3d42_tfu COMMAND v3d42_tfu_test)
host_c_test(NAME dxgkrnl.v3d42_scanout SOURCE v3d42-scanout-test.c COMPONENT softgpu)
host_c_test(NAME dxgkrnl.v3d42_vidpn SOURCE v3d42-vidpn-test.c COMPONENT softgpu)
host_c_test(NAME dxgkrnl.extended_outputs SOURCE t_extended_outputs.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.turned_desktop SOURCE t_turned_desktop.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.many_source_modes SOURCE t_many_source_modes.c COMPONENT dxgkrnl
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/display_core.c)
host_c_test(NAME dxgkrnl.off_desktop_mode SOURCE t_off_desktop_mode.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.child_status SOURCE t_child_status.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.children_at_start SOURCE t_children_at_start.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.monitor_after_rebuild SOURCE t_monitor_after_rebuild.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.replugged_monitor_power SOURCE t_replugged_monitor_power.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.source_display_surfaces SOURCE t_source_display_surfaces.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.display_arrival SOURCE t_display_arrival.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.source_display_removal SOURCE t_source_display_removal.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.removed_display_memory SOURCE t_removed_display_memory.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.primary_placement SOURCE t_primary_placement.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.invalid_memory_ranges SOURCE t_invalid_memory_ranges.c COMPONENT dxgkrnl
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/vidmm_worker_drain_core.c)
host_c_test(NAME dxgkrnl.softgpu_display_off SOURCE t_softgpu_display_off.c COMPONENT softgpu)
host_c_test(NAME dxgkrnl.softgpu_screen_given_up SOURCE t_softgpu_screen_given_up.c COMPONENT softgpu)
host_c_test(NAME dxgkrnl.map_memory SOURCE t_map_memory.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.first_frame_visible SOURCE t_first_frame.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.flip_source_size SOURCE t_flip_source_size.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.detached_ownership SOURCE t_detached_ownership.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.redirection_placement SOURCE t_redirection_placement.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.surface_size SOURCE t_surface_size.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.rpi5vc4_panel_turn SOURCE t_rpi5vc4_panel_turn.c COMPONENT softgpu
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/rpi5vc4)
host_c_test(NAME dxgkrnl.rpi5vc4_board SOURCE t_rpi5vc4_board.c COMPONENT softgpu
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/rpi5vc4 ${LIBERNT_HOST_SOURCE_ROOT}/hal/arch/common/include)
host_c_test(NAME dxgkrnl.rpi5vc4_surface_size SOURCE t_rpi5vc4_surface_size.c COMPONENT softgpu
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/rpi5vc4)
host_c_test(NAME dxgkrnl.window_blt_open SOURCE t_window_blt_open.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.present_user_lock SOURCE t_present_user_lock.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.desktop_settings SOURCE t_desktop_settings.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.color_capabilities SOURCE t_color_capabilities.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.win32k_callouts SOURCE t_win32k_callouts.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.paths_modality SOURCE t_paths_modality.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.gdi_requests SOURCE t_gdi_requests.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.segment_space SOURCE t_segment_space.c COMPONENT dxgmms2
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c)
host_c_test(NAME dxgkrnl.queue_packet_cap SOURCE t_queue_packet_cap.c COMPONENT dxgmms2)
host_c_test(NAME dxgkrnl.priority_preemption SOURCE t_priority_preemption.c COMPONENT dxgmms2)
host_c_test(NAME dxgkrnl.live_preemption SOURCE t_live_preemption.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.timeout_preemption SOURCE t_timeout_preemption.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.present_dispatch_fence SOURCE t_present_dispatch_fence.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.paging_waiting_work SOURCE t_paging_waiting_work.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.resource_search SOURCE t_resource_search.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.page_tables SOURCE t_page_tables.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.page_sizes SOURCE t_page_sizes.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.map_alignment SOURCE t_map_alignment.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.address_range_limit SOURCE t_address_range_limit.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.address_windows SOURCE t_address_windows.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.page_table_pool SOURCE t_page_table_pool.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.transfer_page_size SOURCE t_transfer_page_size.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.client_reset_wait SOURCE t_client_reset_wait.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.full_queue_sync SOURCE t_full_queue_sync.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.growing_context_stream SOURCE t_growing_context_stream.c COMPONENT dxgmms2)
host_c_test(NAME dxgkrnl.backing_prepare SOURCE t_backing_prepare.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.late_paging_write SOURCE t_late_paging_write.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c video_memory_ledger.c ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/paging.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/paging_core.c ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/residency_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/submit_reservation_core.c)
host_c_test(NAME dxgkrnl.retired_backing_cleanup SOURCE t_retired_backing_cleanup.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.moved_mappings SOURCE t_moved_mappings.c COMPONENT dxgkrnl
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/residency_core.c)
host_c_test(NAME dxgkrnl.shared_mappings SOURCE t_shared_mappings.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.shared_owner SOURCE t_shared_owner.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.reset_mappings SOURCE t_reset_mappings.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.present_destroy SOURCE t_present_destroy.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.cdd_bindings SOURCE t_cdd_bindings.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.forced_batch_drain SOURCE t_forced_batch_drain.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.stop_shared_handles SOURCE t_stop_shared_handles.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.render_partner SOURCE t_render_partner.c COMPONENT dxgkrnl
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/handles.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_update.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/sync_wait_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/device_work_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/present_queue_core.c)
host_c_test(NAME dxgkrnl.context_allocation_backing SOURCE t_context_allocation_backing.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.failed_context_allocation SOURCE t_failed_context_allocation.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c)
host_c_test(NAME dxgkrnl.block_list_memory SOURCE t_block_list_memory.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.render_only_boot_screen SOURCE t_render_only_boot_screen.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.stop_screen_without_firmware SOURCE t_stop_screen_without_firmware.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.stop_screen_targets SOURCE t_stop_screen_targets.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.graphics_power_arrival SOURCE t_graphics_power_arrival.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.power_up_failure SOURCE t_power_up_failure.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.system_sleep SOURCE t_system_sleep.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.sleep_request_gate SOURCE t_sleep_request_gate.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.power_memory SOURCE t_power_memory.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/residency_core.c)
host_c_test(NAME dxgkrnl.start_completions SOURCE t_start_completions.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.power_down_failure SOURCE t_power_down_failure.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.stopped_program_call SOURCE t_stopped_program_call.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.dependent_engine_reset SOURCE t_dependent_engine_reset.c COMPONENT dxgkrnl LIBS pthread)
host_c_test(NAME dxgkrnl.reset_suffix_terminal SOURCE t_reset_suffix_terminal.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.softgpu_acpi_panel SOURCE t_softgpu_acpi_panel.c COMPONENT softgpu)
host_c_test(NAME dxgkrnl.tegradc SOURCE t_tegradc.c COMPONENT softgpu)
host_c_test(NAME dxgkrnl.hung_device_fences SOURCE t_hung_device_fences.c COMPONENT dxgkrnl
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/sync.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/sync_wait_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/device_work_core.c)
host_c_test(NAME dxgkrnl.failed_device_fences SOURCE t_failed_device_fences.c COMPONENT dxgkrnl
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/sync.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/sync_wait_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/device_work_core.c)
host_c_test(NAME dxgkrnl.lost_device_escape SOURCE t_lost_device_escape.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.periodic_fence_level SOURCE t_periodic_fence_level.c COMPONENT dxgkrnl
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.monitored_fence_completion SOURCE t_monitored_fence_completion.c COMPONENT dxgkrnl
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.address_space_idle SOURCE t_address_space_idle.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.submit_during_reset SOURCE t_submit_during_reset.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.submit_validated_once SOURCE t_submit_validated_once.c COMPONENT dxgkrnl
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/vidsch.c)
host_c_test(NAME dxgkrnl.reset_end_kick SOURCE t_reset_end_kick.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.flip_during_reset SOURCE t_flip_during_reset.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.flip_old_mode SOURCE t_flip_old_mode.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.queued_flip_screen_change SOURCE t_queued_flip_screen_change.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.destroy_during_reset SOURCE t_destroy_during_reset.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.engine_reset_wait SOURCE t_engine_reset_wait.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.destroy_allocation_reset SOURCE t_destroy_allocation_reset.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.hung_device_work SOURCE t_hung_device_work.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.closed_device_reset SOURCE t_closed_device_reset.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.cancel_device_packets SOURCE t_cancel_device_packets.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.failed_aperture_map SOURCE t_failed_aperture_map.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.paging_buffer_full SOURCE t_paging_buffer_full.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.failed_device_paging SOURCE t_failed_device_paging.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.exiting_process_gate SOURCE t_exiting_process_gate.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.gpuva_update_queue SOURCE t_gpuva_update_queue.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.gpuva_update_fence SOURCE t_gpuva_update_fence.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.gpuva_update_freed SOURCE t_gpuva_update_freed.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_update.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.tile_driver_protection SOURCE t_tile_driver_protection.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_update.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/gpuva_core.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/object_core.c)
host_c_test(NAME dxgkrnl.gpuva_update_failures SOURCE t_gpuva_update_failures.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.paging_fence_node SOURCE t_paging_fence_node.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.paging_buffer_wait SOURCE t_paging_buffer_wait.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.open_resource_reset SOURCE t_open_resource_reset.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.vram_cpu_cache SOURCE t_vram_cpu_cache.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.tdr_hung_device SOURCE t_tdr_hung_device.c COMPONENT dxgkrnl
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/vidsch.c)
host_c_test(NAME dxgkrnl.resident_placement SOURCE t_resident_placement.c COMPONENT dxgkrnl
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c
                    ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/submit_reservation_core.c)
host_c_test(NAME dxgkrnl.primary_reuse SOURCE t_primary_reuse.c COMPONENT dxgkrnl
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/directx/dxgkrnl/present_queue_core.c)
host_c_test(NAME dxgkrnl.hdgfx_flip SOURCE t_hdgfx_flip.c COMPONENT hdgfx)
host_c_test(NAME dxgkrnl.pointer_caps_two_displays SOURCE t_pointer_caps_two_displays.c COMPONENT dxgkrnl DEFINES _GNU_SOURCE)
