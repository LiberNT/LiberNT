/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pure-C interface between NT WDDM shell and imported Linux radeon core
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

struct radeon_glue_pci_bar
{
    uint64_t start;
    uint64_t length;
    uint32_t flags;
};

struct radeon_glue_platform
{
    uint32_t domain;
    uint8_t bus;
    uint8_t device;
    uint8_t function;
    struct radeon_glue_pci_bar bars[6];
    uint32_t interrupt_vector;
    uint8_t interrupt_irql;
    int interrupt_level_sensitive;
    int interrupt_message_based;
    uint64_t dma_limit;
    uint64_t gop_reserve_size;
    void *pci_ctx;
    int (*pci_read_config)(void *ctx, int where, int size, uint32_t *val);
    int (*pci_write_config)(void *ctx, int where, int size, uint32_t val);
    void *(*pci_map_rom)(void *ctx, size_t *size);
    void (*pci_unmap_rom)(void *ctx, void *rom);
    int (*sync_execution)(void *ctx, int (*fn)(void *), void *fn_ctx);
};

struct radeon_glue_info
{
    uint16_t vendor_id;
    uint16_t device_id;
    uint16_t subsys_vendor_id;
    uint16_t subsys_device_id;
    uint8_t revision_id;
    uint32_t family;
    uint32_t driver_ready;
    uint64_t vram_size;
    uint64_t visible_vram_size;
    uint64_t gtt_size;
};

int radeon_glue_driver_init(void);
void radeon_glue_driver_exit(void);
int radeon_glue_probe(const struct radeon_glue_platform *platform, void **instance);
void radeon_glue_remove(void *instance);
int radeon_glue_query(void *instance, struct radeon_glue_info *info);
int radeon_glue_isr(void *instance, int *queue_dpc);
void radeon_glue_dpc(void *instance);

int radeon_glue_open(void *instance, void **file);
void radeon_glue_close(void *file);
long radeon_glue_ioctl(void *file, uint32_t cmd, void *user_arg, uint32_t arg_size);
int radeon_glue_mmap(void *file, uint64_t offset, uint64_t length, uint64_t *user_address);
int radeon_glue_munmap(void *file, uint64_t user_address);
#define RADEON_GLUE_FLIP_ASYNC  0x00000001U

int radeon_glue_wait_bo(void *file, uint32_t handle);
int radeon_glue_set_mode(void *instance, uint32_t width, uint32_t height,
                         uint32_t pitch_bytes, uint64_t fb_vram_offset);
int radeon_glue_vram_present(void *instance,
                             void *file,
                             uint32_t bo_handle,
                             uint64_t bo_offset,
                             uint32_t width,
                             uint32_t height,
                             uint32_t pitch_bytes,
                             uint64_t dst_vram_offset,
                             uint64_t dst_slot_size,
                             uint32_t slot_index,
                             uint32_t mode_gen,
                             uint32_t flags);
void radeon_glue_cancel_flips(void *instance,
                              uint32_t new_mode_gen,
                              int teardown,
                              int restore_base,
                              uint32_t base_pitch_bytes);
void radeon_glue_set_cursor(void *instance,
                            int visible,
                            uint64_t cursor_vram_offset,
                            int32_t x,
                            int32_t y,
                            uint32_t hot_x,
                            uint32_t hot_y,
                            uint32_t mode_w,
                            uint32_t mode_h,
                            int flush_hdp);
