# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif.ing@outlook.com>

set(DRM_CORE_HEADERS
    drm/display/drm_dp_helper.h
    drm/display/drm_dp_mst_helper.h
    drm/drm_aperture.h
    drm/drm_atomic_helper.h
    drm/drm_auth.h
    drm/drm_cache.h
    drm/drm_client.h
    drm/drm_crtc.h
    drm/drm_crtc_helper.h
    drm/drm_device.h
    drm/drm_drv.h
    drm/drm_encoder.h
    drm/drm_fb_helper.h
    drm/drm_fbdev_ttm.h
    drm/drm_file.h
    drm/drm_framebuffer.h
    drm/drm_gem.h
    drm/drm_gem_shmem_helper.h
    drm/drm_gem_ttm_helper.h
    drm/drm_ioctl.h
    drm/drm_managed.h
    drm/drm_mm.h
    drm/drm_prime.h
    drm/drm_print.h
    drm/drm_probe_helper.h
    drm/drm_sysfs.h
    drm/drm_util.h
    drm/drm_utils.h
    drm/drm_vblank.h
    drm/drm_vma_manager.h
    drm_internal.h
    gpu_scheduler_trace.h)

set(DRM_CORE_GENERATED_INCLUDE ${CMAKE_CURRENT_BINARY_DIR}/include)
foreach(_header ${DRM_CORE_HEADERS})
    set(_target ${DRM_CORE_GENERATED_INCLUDE}/${_header})
    if(NOT EXISTS ${_target})
        file(WRITE ${_target} "#include <drm_compat.h>\n")
    endif()
endforeach()

list(APPEND SOURCE
    drm_buddy.c
    drm_core.c
    drm_exec.c
    drm_gem.c
    drm_gpuvm.c
    drm_suballoc.c
    drm_syncobj.c
    scheduler/sched_entity.c
    scheduler/sched_fence.c
    scheduler/sched_main.c
    scheduler/sched_rq.c
    ttm/ttm_bo.c
    ttm/ttm_bo_util.c
    ttm/ttm_bo_vm.c
    ttm/ttm_device.c
    ttm/ttm_execbuf_util.c
    ttm/ttm_module.c
    ttm/ttm_pool.c
    ttm/ttm_range_manager.c
    ttm/ttm_resource.c
    ttm/ttm_sys_manager.c
    ttm/ttm_tt.c)

add_library(drm_core ${SOURCE})
add_dependencies(drm_core bugcodes xdk)
target_compile_definitions(drm_core PRIVATE __KERNEL__ PUBLIC __LIBERNT__)
target_link_libraries(drm_core PUBLIC linux_compat)
target_include_directories(drm_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include/uapi
    ${DRM_CORE_GENERATED_INCLUDE})
if(NOT MSVC)
    target_compile_options(drm_core PRIVATE -O2 -fno-sanitize=all -Wno-unused-function)
endif()
