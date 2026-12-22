/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Zero-overhead tracepoint stubs replacing upstream radeon_trace.h
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

struct radeon_bo;
struct radeon_cs_parser;
struct radeon_bo_va;
struct radeon_semaphore;
struct drm_device;

static inline void trace_radeon_bo_create(struct radeon_bo *bo) { (void)bo; }
static inline void trace_radeon_cs(struct radeon_cs_parser *p) { (void)p; }
static inline void trace_radeon_vm_grab_id(unsigned int vmid, int ring) { (void)vmid; (void)ring; }
static inline void trace_radeon_vm_bo_map(struct radeon_bo_va *bo_va, unsigned int soffset, unsigned int eoffset) { (void)bo_va; (void)soffset; (void)eoffset; }
static inline void trace_radeon_vm_bo_unmap(struct radeon_bo_va *bo_va, unsigned int soffset, unsigned int eoffset) { (void)bo_va; (void)soffset; (void)eoffset; }
static inline void trace_radeon_vm_bo_update(struct radeon_bo_va *bo_va) { (void)bo_va; }
static inline void trace_radeon_vm_set_page(uint64_t pe, uint64_t addr, unsigned int count, uint32_t incr, uint32_t flags)
{
    (void)pe; (void)addr; (void)count; (void)incr; (void)flags;
}
static inline void trace_radeon_vm_flush(uint64_t pd_addr, int ring, unsigned int id) { (void)pd_addr; (void)ring; (void)id; }
static inline void trace_radeon_fence_emit(struct drm_device *dev, int ring, uint64_t seqno) { (void)dev; (void)ring; (void)seqno; }
static inline void trace_radeon_fence_wait_begin(struct drm_device *dev, int ring, uint64_t seqno) { (void)dev; (void)ring; (void)seqno; }
static inline void trace_radeon_fence_wait_end(struct drm_device *dev, int ring, uint64_t seqno) { (void)dev; (void)ring; (void)seqno; }
static inline void trace_radeon_semaphore_signale(int ring, struct radeon_semaphore *sem) { (void)ring; (void)sem; }
static inline void trace_radeon_semaphore_wait(int ring, struct radeon_semaphore *sem) { (void)ring; (void)sem; }
