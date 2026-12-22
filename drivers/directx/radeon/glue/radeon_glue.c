/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI device, IRQ, and DRM file/ioctl/mmap bridge for imported Linux radeon core
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <linux_compat.h>
#include <drm_compat.h>
#include <drm/radeon_drm.h>

#include "radeon.h"
#include "radeon_glue.h"

#define RADEON_GLUE_MAX_SCANOUT_SLOTS 3

struct radeon_glue_instance;

struct radeon_flip_req
{
    struct dma_fence_cb cb;
    struct radeon_glue_instance *glue;
    uint64_t fb_vram_offset;
    uint32_t pitch_bytes;
    uint32_t mode_gen;
    uint64_t seq;
    bool async_flip;
};

struct radeon_glue_instance
{
    struct pci_dev pdev;
    struct lc_pci_ops pci_ops;
    struct pci_driver *driver;
    unsigned int irq;
    bool probed;
    bool tx_inited;

    spinlock_t flip_lock;
    spinlock_t crtc_lock;
    struct work_struct flip_work;
    wait_queue_head_t flip_drain_wq;
    atomic_t pending_cbs;
    struct dma_fence *slot_fences[RADEON_GLUE_MAX_SCANOUT_SLOTS];
    bool flip_enabled;
    uint32_t flip_mode_gen;
    uint64_t flip_submit_seq;
    uint64_t ready_flip_seq;
    uint64_t applied_flip_seq;
    uint64_t ready_fb_offset;
    uint32_t ready_pitch_bytes;
    uint32_t ready_mode_gen;
    bool ready_async_flip;
};

int radeon_dce5_set_mode(struct radeon_device *rdev,
                         uint32_t width,
                         uint32_t height,
                         uint32_t pitch_bytes,
                         uint64_t fb_vram_offset,
                         bool *tx_inited);

void radeon_dce5_flip_crtc0(struct radeon_device *rdev,
                            uint64_t fb_vram_offset,
                            uint32_t pitch_bytes,
                            bool async);

void radeon_dce5_set_cursor_crtc0(struct radeon_device *rdev,
                                  bool visible,
                                  uint64_t cursor_vram_offset,
                                  int32_t x,
                                  int32_t y,
                                  uint32_t hot_x,
                                  uint32_t hot_y,
                                  uint32_t mode_w,
                                  uint32_t mode_h,
                                  bool flush_hdp);

static void radeon_glue_flip_work(struct work_struct *work);

int lc_module_init_radeon_module_init(void);
void lc_module_exit_radeon_module_exit(void);

extern int radeon_modeset;
extern int radeon_dpm;
extern int radeon_aspm;
extern int radeon_runtime_pm;
extern int radeon_msi;
extern int radeon_no_wb;
extern int radeon_audio;
extern int radeon_uvd;
extern int radeon_vce;
extern int radeon_si_support;
extern int radeon_cik_support;

uint64_t radeon_libernt_gop_reserve_size = 0;

int radeon_glue_driver_init(void)
{
    int err;

    err = lc_compat_init();
    if (err)
        return err;

    /*
     * Evergreen / Northern Islands (HD 5000/6000) defaults on LiberNT:
     * - Enable KMS-style GEM/CS/TTM engine (radeon_modeset = 1) while display
     *   modesetting itself is stubbed to keep UEFI GOP alive via softgpu_engine.
     * - Enable UVD 3.0 (radeon_uvd = 1) for H.264 / MPEG-2 / VC-1 hardware decode.
     * - Disable DPM/ASPM/runtime-PM/audio/VCE so cards stay safely at VBIOS boot clocks
     *   and UVD raises clocks directly via evergreen_set_uvd_clocks().
     * - Disable SI/CIK so only Evergreen/NI cards are handled by this driver.
     */
    radeon_modeset = 1;
    radeon_dpm = 0;
    radeon_aspm = 0;
    radeon_runtime_pm = 0;
    radeon_msi = 0;
    radeon_audio = 0;
    radeon_uvd = 1;
    radeon_vce = 0;
    radeon_no_wb = 0;
    radeon_si_support = 0;
    radeon_cik_support = 0;

    err = lc_module_init_radeon_module_init();
    if (err)
    {
        lc_compat_exit();
        return err;
    }
    return 0;
}

void radeon_glue_driver_exit(void)
{
    lc_module_exit_radeon_module_exit();
    lc_compat_exit();
}

int radeon_glue_probe(const struct radeon_glue_platform *platform, void **instance)
{
    struct radeon_glue_instance *glue;
    struct pci_driver *drv;
    const struct pci_device_id *ent;
    int irq, err, i;

    if (!instance)
        return -EINVAL;
    *instance = NULL;
    if (!platform || !platform->pci_read_config)
        return -EINVAL;

    drv = lc_get_registered_pci_driver();
    if (!drv || !drv->probe)
        return -ENODEV;

    glue = kzalloc(sizeof(*glue), GFP_KERNEL);
    if (!glue)
        return -ENOMEM;

    spin_lock_init(&glue->flip_lock);
    spin_lock_init(&glue->crtc_lock);
    INIT_WORK(&glue->flip_work, radeon_glue_flip_work);
    init_waitqueue_head(&glue->flip_drain_wq);
    atomic_set(&glue->pending_cbs, 0);
    glue->flip_enabled = true;

    if (platform->dma_limit)
        lc_set_page_allocation_limit(platform->dma_limit);
    radeon_libernt_gop_reserve_size = platform->gop_reserve_size;
    radeon_msi = platform->interrupt_message_based ? 1 : 0;

    irq = lc_irq_register_line(platform->interrupt_vector,
                               platform->interrupt_irql,
                               platform->interrupt_level_sensitive != 0);
    if (irq < 0)
    {
        kfree(glue);
        return irq;
    }
    glue->irq = (unsigned int)irq;
    lc_irq_set_sync_callback(glue->irq, platform->sync_execution, platform->pci_ctx);
    glue->driver = drv;

    glue->pci_ops.read_config = platform->pci_read_config;
    glue->pci_ops.write_config = platform->pci_write_config;
    glue->pci_ops.map_rom = platform->pci_map_rom;
    glue->pci_ops.unmap_rom = platform->pci_unmap_rom;

    lc_pci_dev_init(&glue->pdev, "radeon", &glue->pci_ops, platform->pci_ctx);
    /*
     * On Loongson 7A1000/7A2000 bridges, forcing Evergreen/NI LC_GEN2_EN_STRAP
     * link retraining is a known risk for link drops / 0xffffffff MMIO reads.
     * Keep safe PCIe Gen 1 by default (leaving PCI_EXP_LNKCAP as reported) and
     * only advertise 5.0 GT/s when radeon_pcie_gen2 == 1 is explicitly opted in
     * for isolated A/B stress testing.
     */
    if (radeon_pcie_gen2 == 1 && glue->pdev.pcie_cap &&
        glue->pdev.lc_bus.max_bus_speed < PCIE_SPEED_5_0GT)
    {
        glue->pdev.lc_bus.max_bus_speed = PCIE_SPEED_5_0GT;
    }
    glue->pdev.lc_bus.domain_nr = (int)platform->domain;
    glue->pdev.lc_bus.number = platform->bus;
    glue->pdev.devfn = PCI_DEVFN(platform->device, platform->function);
    glue->pdev.irq = (unsigned int)irq;
    glue->pdev.dev.driver = &drv->driver;

    for (i = 0; i < PCI_STD_NUM_BARS; ++i)
    {
        if (platform->bars[i].length)
        {
            glue->pdev.resource[i].start = platform->bars[i].start;
            glue->pdev.resource[i].end = platform->bars[i].start + platform->bars[i].length - 1;
            glue->pdev.resource[i].flags = platform->bars[i].flags;
        }
    }

    ent = lc_pci_match_id(drv->id_table, &glue->pdev);
    if (!ent)
    {
        dev_err(&glue->pdev.dev, "PCI ID %04x:%04x class 0x%06x not matched by radeon\n",
                glue->pdev.vendor, glue->pdev.device, glue->pdev.class);
        lc_device_release_resources(&glue->pdev.dev);
        lc_irq_unregister_line(glue->irq);
        kfree(glue);
        return -ENODEV;
    }

    dev_info(&glue->pdev.dev, "probing AMD Radeon GPU %04x:%04x rev 0x%02x (family=0x%lx)\n",
             glue->pdev.vendor, glue->pdev.device, glue->pdev.revision, ent->driver_data);

    /* Publish handle before drv->probe so hardware interrupts during ring/IB tests can be serviced. */
    *instance = glue;
    lc_nt_memory_barrier();

    err = drv->probe(&glue->pdev, ent);
    if (err)
    {
        dev_err(&glue->pdev.dev, "radeon probe failed (%d)\n", err);
        *instance = NULL;
        lc_nt_memory_barrier();
        lc_device_release_resources(&glue->pdev.dev);
        lc_irq_unregister_line(glue->irq);
        kfree(glue);
        return err;
    }

    glue->probed = true;
    {
        struct drm_device *ddev = pci_get_drvdata(&glue->pdev);
        struct radeon_device *rdev = ddev ? (struct radeon_device *)ddev->dev_private : NULL;
        u16 lnksta = 0;

        if (rdev)
            (void)radeon_pm_late_init(rdev);

        if (!pcie_capability_read_word(&glue->pdev, PCI_EXP_LNKSTA, &lnksta))
        {
            unsigned int cls = lnksta & PCI_EXP_LNKSTA_CLS;
            unsigned int nlw = (lnksta & PCI_EXP_LNKSTA_NLW) >> 4;
            dev_info(&glue->pdev.dev,
                     "PCIe link status: Gen%u x%u (lnksta=0x%04x, max_bus_speed=0x%x, pcie_gen2=%d)\n",
                     cls, nlw, lnksta, (unsigned int)glue->pdev.lc_bus.max_bus_speed,
                     radeon_pcie_gen2);
        }
    }
    return 0;
}

void radeon_glue_remove(void *instance)
{
    struct radeon_glue_instance *glue = instance;

    if (!glue)
        return;
    radeon_glue_cancel_flips(glue, ~0u, 1, 0, 0);
    radeon_glue_set_cursor(glue, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    if (glue->probed && glue->driver && glue->driver->remove)
        glue->driver->remove(&glue->pdev);
    lc_device_release_resources(&glue->pdev.dev);
    lc_irq_unregister_line(glue->irq);
    kfree(glue);
}

int radeon_glue_query(void *instance, struct radeon_glue_info *info)
{
    struct radeon_glue_instance *glue = instance;
    struct drm_device *ddev;
    struct radeon_device *rdev;

    if (!info)
        return -EINVAL;
    memset(info, 0, sizeof(*info));
    if (!glue || !glue->probed)
        return -ENODEV;

    ddev = pci_get_drvdata(&glue->pdev);
    if (!ddev || !ddev->dev_private)
        return -ENODEV;
    rdev = (struct radeon_device *)ddev->dev_private;

    info->vendor_id = glue->pdev.vendor;
    info->device_id = glue->pdev.device;
    info->subsys_vendor_id = glue->pdev.subsystem_vendor;
    info->subsys_device_id = glue->pdev.subsystem_device;
    info->revision_id = glue->pdev.revision;
    info->family = (uint32_t)rdev->family;
    info->driver_ready = rdev->accel_working ? 1U : 0U;
    info->vram_size = rdev->mc.real_vram_size;
    info->visible_vram_size = rdev->mc.visible_vram_size;
    info->gtt_size = rdev->mc.gtt_size;
    return 0;
}

int radeon_glue_isr(void *instance, int *queue_dpc)
{
    struct radeon_glue_instance *glue = instance;
    bool dpc = false;
    bool handled;

    if (queue_dpc)
        *queue_dpc = 0;
    if (!glue)
        return 0;
    handled = lc_irq_service(glue->irq, &dpc);
    if (queue_dpc)
        *queue_dpc = dpc ? 1 : 0;
    return handled ? 1 : 0;
}

void radeon_glue_dpc(void *instance)
{
    struct radeon_glue_instance *glue = instance;

    if (glue)
        lc_irq_dpc(glue->irq);
}

int radeon_glue_open(void *instance, void **file)
{
    struct radeon_glue_instance *glue = instance;
    struct drm_device *ddev;
    struct drm_file *drm_file;

    if (!file)
        return -EINVAL;
    *file = NULL;
    if (!glue || !glue->probed)
        return -ENODEV;
    ddev = pci_get_drvdata(&glue->pdev);
    if (!ddev)
        return -ENODEV;
    drm_file = lc_drm_file_open(ddev);
    if (IS_ERR(drm_file))
        return (int)PTR_ERR(drm_file);
    *file = drm_file;
    return 0;
}

void radeon_glue_close(void *file)
{
    if (file)
        lc_drm_file_close(file);
}

long radeon_glue_ioctl(void *file, uint32_t cmd, void *user_arg, uint32_t arg_size)
{
    if (!file)
        return -EBADF;
    return lc_drm_ioctl(file, cmd, user_arg, arg_size);
}

int radeon_glue_mmap(void *file, uint64_t offset, uint64_t length, uint64_t *user_address)
{
    if (!user_address)
        return -EINVAL;
    *user_address = 0;
    if (!file)
        return -EBADF;
    return lc_drm_mmap(file, offset, length, user_address);
}

int radeon_glue_munmap(void *file, uint64_t user_address)
{
    if (!file)
        return -EBADF;
    return lc_drm_munmap(file, user_address);
}

int radeon_glue_wait_bo(void *file, uint32_t handle)
{
    struct drm_radeon_gem_wait_idle args;
    long ret;

    if (!file || !handle)
        return 0;
    memset(&args, 0, sizeof(args));
    args.handle = handle;
    ret = lc_drm_ioctl_kernel(file, DRM_IOCTL_RADEON_GEM_WAIT_IDLE, &args);
    return (int)ret;
}

int radeon_glue_set_mode(void *instance, uint32_t width, uint32_t height,
                         uint32_t pitch_bytes, uint64_t fb_vram_offset)
{
    struct radeon_glue_instance *glue = instance;
    struct drm_device *ddev;
    struct radeon_device *rdev;

    if (!glue || !glue->probed)
        return -ENODEV;
    ddev = pci_get_drvdata(&glue->pdev);
    if (!ddev || !ddev->dev_private)
        return -ENODEV;
    rdev = (struct radeon_device *)ddev->dev_private;
    return radeon_dce5_set_mode(rdev, width, height, pitch_bytes,
                                fb_vram_offset, &glue->tx_inited);
}

static void radeon_glue_apply_flip_locked(struct radeon_glue_instance *glue,
                                          struct radeon_device *rdev)
{
    unsigned long flags;
    uint64_t fb_offset = 0;
    uint32_t pitch_bytes = 0;
    bool async_flip = false;
    bool do_flip = false;

    spin_lock_irqsave(&glue->flip_lock, flags);
    if (glue->flip_enabled &&
        glue->ready_flip_seq > glue->applied_flip_seq &&
        glue->ready_mode_gen == glue->flip_mode_gen)
    {
        fb_offset = glue->ready_fb_offset;
        pitch_bytes = glue->ready_pitch_bytes;
        async_flip = glue->ready_async_flip;
        glue->applied_flip_seq = glue->ready_flip_seq;
        do_flip = true;
    }
    spin_unlock_irqrestore(&glue->flip_lock, flags);

    if (do_flip)
    {
        unsigned long crtc_flags;
        spin_lock_irqsave(&glue->crtc_lock, crtc_flags);
        radeon_dce5_flip_crtc0(rdev, fb_offset, pitch_bytes, async_flip);
        spin_unlock_irqrestore(&glue->crtc_lock, crtc_flags);
    }
}

static void radeon_glue_flip_work(struct work_struct *work)
{
    struct radeon_glue_instance *glue = container_of(work, struct radeon_glue_instance, flip_work);
    struct drm_device *ddev;
    struct radeon_device *rdev;

    if (!glue->probed)
        return;
    ddev = pci_get_drvdata(&glue->pdev);
    if (!ddev || !ddev->dev_private)
        return;
    rdev = (struct radeon_device *)ddev->dev_private;

    down_read(&rdev->exclusive_lock);
    radeon_glue_apply_flip_locked(glue, rdev);
    up_read(&rdev->exclusive_lock);
}

static void radeon_glue_flip_fence_cb(struct dma_fence *f, struct dma_fence_cb *cb)
{
    struct radeon_flip_req *req = container_of(cb, struct radeon_flip_req, cb);
    struct radeon_glue_instance *glue = req->glue;
    unsigned long flags;
    bool need_work = false;

    (void)f;

    spin_lock_irqsave(&glue->flip_lock, flags);
    if (glue->flip_enabled &&
        req->mode_gen == glue->flip_mode_gen &&
        req->seq > glue->ready_flip_seq)
    {
        glue->ready_flip_seq = req->seq;
        glue->ready_fb_offset = req->fb_vram_offset;
        glue->ready_pitch_bytes = req->pitch_bytes;
        glue->ready_mode_gen = req->mode_gen;
        glue->ready_async_flip = req->async_flip;
        need_work = true;
    }
    spin_unlock_irqrestore(&glue->flip_lock, flags);

    kfree(req);

    if (need_work)
        schedule_work(&glue->flip_work);

    if (atomic_dec_and_test(&glue->pending_cbs))
        wake_up_all(&glue->flip_drain_wq);
}

void radeon_glue_cancel_flips(void *instance,
                              uint32_t new_mode_gen,
                              int teardown,
                              int restore_base,
                              uint32_t base_pitch_bytes)
{
    struct radeon_glue_instance *glue = instance;
    struct dma_fence *fences[RADEON_GLUE_MAX_SCANOUT_SLOTS];
    unsigned long flags;
    int i;

    if (!glue)
        return;

    spin_lock_irqsave(&glue->flip_lock, flags);
    glue->flip_enabled = false;
    glue->flip_mode_gen = new_mode_gen;
    glue->flip_submit_seq++;
    glue->ready_flip_seq = glue->flip_submit_seq;
    glue->applied_flip_seq = glue->flip_submit_seq;
    for (i = 0; i < RADEON_GLUE_MAX_SCANOUT_SLOTS; ++i)
    {
        fences[i] = glue->slot_fences[i];
        glue->slot_fences[i] = NULL;
    }
    spin_unlock_irqrestore(&glue->flip_lock, flags);

    for (i = 0; i < RADEON_GLUE_MAX_SCANOUT_SLOTS; ++i)
    {
        if (fences[i])
        {
            (void)dma_fence_wait_timeout(fences[i], false, msecs_to_jiffies(2000));
            dma_fence_put(fences[i]);
        }
    }

    (void)wait_event_timeout(glue->flip_drain_wq,
                             atomic_read(&glue->pending_cbs) == 0,
                             msecs_to_jiffies(2000));
    cancel_work_sync(&glue->flip_work);

    if (restore_base && glue->probed && base_pitch_bytes > 0 && (base_pitch_bytes & 255u) == 0)
    {
        struct drm_device *ddev = pci_get_drvdata(&glue->pdev);
        struct radeon_device *rdev = (ddev && ddev->dev_private) ?
                                     (struct radeon_device *)ddev->dev_private : NULL;
        if (rdev)
        {
            unsigned long crtc_flags;
            down_read(&rdev->exclusive_lock);
            spin_lock_irqsave(&glue->crtc_lock, crtc_flags);
            radeon_dce5_flip_crtc0(rdev, 0, base_pitch_bytes, false);
            spin_unlock_irqrestore(&glue->crtc_lock, crtc_flags);
            up_read(&rdev->exclusive_lock);
        }
    }

    if (!teardown)
    {
        spin_lock_irqsave(&glue->flip_lock, flags);
        glue->flip_enabled = true;
        spin_unlock_irqrestore(&glue->flip_lock, flags);
    }
}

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
                             uint32_t flags)
{
    struct radeon_glue_instance *glue = instance;
    struct drm_file *filp = file;
    struct drm_device *ddev;
    struct radeon_device *rdev;
    struct drm_gem_object *gobj = NULL;
    struct radeon_bo *rbo = NULL;
    struct radeon_fence *rfence = NULL;
    struct dma_fence *old_slot_fence = NULL;
    struct radeon_flip_req *req = NULL;
    uint64_t copy_bytes, copy_pages, aligned_bytes, bo_size, stolen_size;
    uint64_t src_gpu_addr, dst_gpu_addr;
    unsigned long irq_flags;
    int r;

    if (!glue || !glue->probed || !filp || !bo_handle ||
        !width || !height || !pitch_bytes ||
        slot_index >= RADEON_GLUE_MAX_SCANOUT_SLOTS)
        return -EINVAL;

    if (width > (UINT32_MAX / 4u) || pitch_bytes < width * 4u ||
        (pitch_bytes & 255u) != 0 ||
        (bo_offset & (RADEON_GPU_PAGE_SIZE - 1ULL)) != 0 ||
        (dst_vram_offset & (RADEON_GPU_PAGE_SIZE - 1ULL)) != 0)
        return -EINVAL;

    copy_bytes = (uint64_t)pitch_bytes * (uint64_t)height;
    if (copy_bytes == 0 || copy_bytes > (64ULL << 20))
        return -EINVAL;
    copy_pages = (copy_bytes + RADEON_GPU_PAGE_SIZE - 1ULL) >> RADEON_GPU_PAGE_SHIFT;
    aligned_bytes = copy_pages << RADEON_GPU_PAGE_SHIFT;
    if (copy_pages == 0 || copy_pages > 0x10000ULL || aligned_bytes > dst_slot_size)
        return -EINVAL;

    ddev = pci_get_drvdata(&glue->pdev);
    if (!ddev || !ddev->dev_private)
        return -ENODEV;
    rdev = (struct radeon_device *)ddev->dev_private;

    /* Wait for any 2-3 frames old DMA still using this target slot before reserving src BO. */
    spin_lock_irqsave(&glue->flip_lock, irq_flags);
    if (!glue->flip_enabled || mode_gen != glue->flip_mode_gen)
    {
        spin_unlock_irqrestore(&glue->flip_lock, irq_flags);
        return -EAGAIN;
    }
    if (glue->slot_fences[slot_index])
        old_slot_fence = dma_fence_get(glue->slot_fences[slot_index]);
    spin_unlock_irqrestore(&glue->flip_lock, irq_flags);

    if (old_slot_fence)
    {
        long wait_r = dma_fence_wait_timeout(old_slot_fence, false, msecs_to_jiffies(2000));
        dma_fence_put(old_slot_fence);
        old_slot_fence = NULL;
        if (wait_r <= 0)
            return wait_r < 0 ? (int)wait_r : -EBUSY;
    }

    req = kzalloc(sizeof(*req), GFP_KERNEL);
    if (!req)
        return -ENOMEM;

    down_read(&rdev->exclusive_lock);
    if (!rdev->accel_working || rdev->in_reset ||
        !rdev->asic || !rdev->asic->copy.dma ||
        !rdev->ring[rdev->asic->copy.dma_ring_index].ready ||
        !rdev->stolen_vga_memory)
    {
        r = -EBUSY;
        goto err_unlock;
    }

    stolen_size = radeon_bo_size(rdev->stolen_vga_memory);
    if (dst_vram_offset > stolen_size || aligned_bytes > stolen_size - dst_vram_offset)
    {
        r = -EINVAL;
        goto err_unlock;
    }

    gobj = drm_gem_object_lookup(filp, bo_handle);
    if (!gobj)
    {
        r = -ENOENT;
        goto err_unlock;
    }
    rbo = gem_to_radeon_bo(gobj);

    r = radeon_bo_reserve(rbo, false);
    if (r)
        goto err_put_obj;

    bo_size = radeon_bo_size(rbo);
    if (!rbo->tbo.resource ||
        (rbo->tbo.resource->mem_type != TTM_PL_VRAM &&
         rbo->tbo.resource->mem_type != TTM_PL_TT) ||
        bo_offset > bo_size ||
        aligned_bytes > bo_size - bo_offset)
    {
        r = -EINVAL;
        goto err_unreserve;
    }

    r = dma_resv_reserve_fences(rbo->tbo.base.resv, 1);
    if (r)
        goto err_unreserve;

    src_gpu_addr = radeon_bo_gpu_offset(rbo) + bo_offset;
    dst_gpu_addr = rdev->mc.vram_start + dst_vram_offset;

    rfence = radeon_copy_dma(rdev, src_gpu_addr, dst_gpu_addr,
                             (unsigned)copy_pages, rbo->tbo.base.resv);
    if (IS_ERR(rfence))
    {
        r = (int)PTR_ERR(rfence);
        rfence = NULL;
        goto err_unreserve;
    }

    /* Pin source BO lifetime & ordering in TTM until DMA ring 3 completes reading it. */
    dma_resv_add_fence(rbo->tbo.base.resv, &rfence->base, DMA_RESV_USAGE_READ);
    radeon_bo_unreserve(rbo);
    drm_gem_object_put(gobj);
    gobj = NULL;

    /* Install slot fence and arm async DCE5 flip upon DMA completion. */
    spin_lock_irqsave(&glue->flip_lock, irq_flags);
    if (!glue->flip_enabled || mode_gen != glue->flip_mode_gen)
    {
        spin_unlock_irqrestore(&glue->flip_lock, irq_flags);
        radeon_fence_unref(&rfence);
        up_read(&rdev->exclusive_lock);
        kfree(req);
        return -EAGAIN;
    }
    old_slot_fence = glue->slot_fences[slot_index];
    glue->slot_fences[slot_index] = dma_fence_get(&rfence->base);
    req->glue = glue;
    req->fb_vram_offset = dst_vram_offset;
    req->pitch_bytes = pitch_bytes;
    req->mode_gen = mode_gen;
    req->seq = ++glue->flip_submit_seq;
    req->async_flip = (flags & RADEON_GLUE_FLIP_ASYNC) != 0;
    spin_unlock_irqrestore(&glue->flip_lock, irq_flags);

    if (old_slot_fence)
        dma_fence_put(old_slot_fence);

    atomic_inc(&glue->pending_cbs);
    if (dma_fence_add_callback(&rfence->base, &req->cb, radeon_glue_flip_fence_cb) != 0)
    {
        /* Already signaled: apply flip immediately without queuing callback. */
        bool do_apply = false;
        spin_lock_irqsave(&glue->flip_lock, irq_flags);
        if (glue->flip_enabled &&
            req->mode_gen == glue->flip_mode_gen &&
            req->seq > glue->ready_flip_seq)
        {
            glue->ready_flip_seq = req->seq;
            glue->ready_fb_offset = req->fb_vram_offset;
            glue->ready_pitch_bytes = req->pitch_bytes;
            glue->ready_mode_gen = req->mode_gen;
            glue->ready_async_flip = req->async_flip;
            do_apply = true;
        }
        spin_unlock_irqrestore(&glue->flip_lock, irq_flags);
        kfree(req);
        if (atomic_dec_and_test(&glue->pending_cbs))
            wake_up_all(&glue->flip_drain_wq);
        if (do_apply)
            radeon_glue_apply_flip_locked(glue, rdev);
    }

    radeon_fence_unref(&rfence);
    up_read(&rdev->exclusive_lock);
    return 0;

err_unreserve:
    radeon_bo_unreserve(rbo);
err_put_obj:
    drm_gem_object_put(gobj);
err_unlock:
    up_read(&rdev->exclusive_lock);
    kfree(req);
    return r;
}

void radeon_glue_set_cursor(void *instance,
                            int visible,
                            uint64_t cursor_vram_offset,
                            int32_t x,
                            int32_t y,
                            uint32_t hot_x,
                            uint32_t hot_y,
                            uint32_t mode_w,
                            uint32_t mode_h,
                            int flush_hdp)
{
    struct radeon_glue_instance *glue = instance;
    struct drm_device *ddev;
    struct radeon_device *rdev;
    unsigned long crtc_flags;

    if (!glue || !glue->probed)
        return;
    ddev = pci_get_drvdata(&glue->pdev);
    if (!ddev || !ddev->dev_private)
        return;
    rdev = (struct radeon_device *)ddev->dev_private;

    down_read(&rdev->exclusive_lock);
    if (visible)
    {
        if (!rdev->stolen_vga_memory ||
            cursor_vram_offset > radeon_bo_size(rdev->stolen_vga_memory) ||
            0x4000ULL > radeon_bo_size(rdev->stolen_vga_memory) - cursor_vram_offset)
        {
            visible = 0;
        }
    }
    spin_lock_irqsave(&glue->crtc_lock, crtc_flags);
    radeon_dce5_set_cursor_crtc0(rdev, visible != 0, cursor_vram_offset,
                                 x, y, hot_x, hot_y, mode_w, mode_h,
                                 flush_hdp != 0);
    spin_unlock_irqrestore(&glue->crtc_lock, crtc_flags);
    up_read(&rdev->exclusive_lock);
}
