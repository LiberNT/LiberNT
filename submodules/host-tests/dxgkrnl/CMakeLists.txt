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
host_c_test(NAME dxgkrnl.first_frame_visible SOURCE t_first_frame.c COMPONENT dxgkrnl)
host_c_test(NAME dxgkrnl.flip_source_size SOURCE t_flip_source_size.c COMPONENT dxgkrnl)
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

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(RadeonCompat ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/linux-compat)
    add_executable(radeon_flip_detach_test
        radeon-flip-detach-test.c
        ${RadeonCompat}/lc_fence.c)
    target_include_directories(radeon_flip_detach_test PRIVATE ${REACTOS_HOST_SOURCE_ROOT} ${RadeonCompat}/include)
    target_compile_options(radeon_flip_detach_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(radeon_flip_detach_test PRIVATE -Wl,--gc-sections)
    target_link_libraries(radeon_flip_detach_test PRIVATE pthread)
    add_test(NAME radeon.flip_detach COMMAND radeon_flip_detach_test)
    set_tests_properties(radeon.flip_detach PROPERTIES TIMEOUT 15)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "${REACTOS_BINARY_DIR}/sdk/lib/drivers/linux-compat/include/linux/module.h")
    set(RadeonDrm ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/drm)
    add_executable(radeon_ttm_pool_test radeon-ttm-pool-test.c)
    target_include_directories(radeon_ttm_pool_test PRIVATE
        ${REACTOS_HOST_SOURCE_ROOT}
        ${RadeonCompat}/include
        ${RadeonDrm}/include
        ${RadeonDrm}/include/uapi
        ${REACTOS_BINARY_DIR}/sdk/lib/drivers/linux-compat/include
        ${REACTOS_BINARY_DIR}/sdk/lib/drivers/drm/include)
    target_compile_definitions(radeon_ttm_pool_test PRIVATE __LIBERNT__ __KERNEL__)
    target_compile_options(radeon_ttm_pool_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(radeon_ttm_pool_test PRIVATE -Wl,--gc-sections)
    add_test(NAME radeon.ttm_pool COMMAND radeon_ttm_pool_test)
endif()

foreach(Family IN ITEMS r600 evergreen)
    add_executable(radeon_${Family}_mask_test radeon-mask-test.c)
    target_include_directories(radeon_${Family}_mask_test PRIVATE ${REACTOS_HOST_SOURCE_ROOT})
    target_compile_definitions(radeon_${Family}_mask_test PRIVATE __LIBERNT__)
    if(Family STREQUAL "evergreen")
        target_compile_definitions(radeon_${Family}_mask_test PRIVATE RADEON_EVERGREEN)
    endif()
    add_test(NAME radeon.${Family}_mask COMMAND radeon_${Family}_mask_test)
endforeach()
