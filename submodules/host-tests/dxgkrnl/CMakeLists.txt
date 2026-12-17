# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     DirectX graphics kernel host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(v3d42_ct1_test v3d42-ct1-test.c)
add_test(NAME dxgkrnl.v3d42_ct1 COMMAND v3d42_ct1_test)
add_executable(v3d42_phase_test v3d42-phase-test.c)
add_test(NAME dxgkrnl.v3d42_phase COMMAND v3d42_phase_test)
add_executable(v3d42_tfu_test v3d42-tfu-test.c)
add_test(NAME dxgkrnl.v3d42_tfu COMMAND v3d42_tfu_test)
add_executable(v3d42_scanout_test v3d42-scanout-test.c)
add_test(NAME dxgkrnl.v3d42_scanout COMMAND v3d42_scanout_test)
add_executable(v3d42_vidpn_test v3d42-vidpn-test.c)
add_test(NAME dxgkrnl.v3d42_vidpn COMMAND v3d42_vidpn_test)
host_c_test(NAME dxgkrnl.extended_outputs SOURCE t_extended_outputs.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.off_desktop_mode SOURCE t_off_desktop_mode.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.child_status SOURCE t_child_status.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.source_display_surfaces SOURCE t_source_display_surfaces.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.primary_placement SOURCE t_primary_placement.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.softgpu_display_off SOURCE t_softgpu_display_off.c COMPONENT softgpu)
host_c_test(NAME dxgkrnl.map_memory SOURCE t_map_memory.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.detached_ownership SOURCE t_detached_ownership.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.desktop_settings SOURCE t_desktop_settings.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.segment_space SOURCE t_segment_space.c COMPONENT dxgmms2
            INCLUDES ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/rtl
            SOURCES rtl_tree.c)
host_c_test(NAME dxgkrnl.resource_search SOURCE t_resource_search.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.page_tables SOURCE t_page_tables.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.backing_prepare SOURCE t_backing_prepare.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.present_destroy SOURCE t_present_destroy.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.block_list_memory SOURCE t_block_list_memory.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.render_only_boot_screen SOURCE t_render_only_boot_screen.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.power_up_failure SOURCE t_power_up_failure.c COMPONENT dxgkrnl)
