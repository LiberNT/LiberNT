# Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(dwmstack_apitest background_effect.c caption_cache.c client_format.c composition_effects.c composition_info.c dcomp_detach.c dwmstack.c dwm_restart.c event_poll.c fallback_visibility.c gpu_prepare.c gpu_retry.c idle_cost.c idle_update.c mode_switch.c motion_cost.c monitor_power.c opaque_layers.c present_cost.c own_caption_bounds.c pointer_image.c remote_materials.c resize_frames.c scene_cache.c
               frame_buttons.c frame_outline.c ${REACTOS_SOURCE_DIR}/base/system/dwm/framebuttons.c
               ${REACTOS_SOURCE_DIR}/base/system/dwm/settings.c ${REACTOS_SOURCE_DIR}/base/system/dwm/compinfo.c testlist.c)
set_module_type(dwmstack_apitest win32cui)
add_dependencies(dwmstack_apitest d3d_idl_headers)
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_link_options(dwmstack_apitest PRIVATE
        -Wl,-Xlink=/version:10.0
        -Wl,--major-subsystem-version,10
        -Wl,--minor-subsystem-version,0)
endif()
target_link_libraries(dwmstack_apitest wine dxguid dx10guid uuid)
add_importlibs(dwmstack_apitest d3d11 dxgi dwmapi advapi32 ole32 user32 gdi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET dwmstack_apitest)
