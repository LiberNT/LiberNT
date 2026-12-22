/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Real RS600 GART helpers and safe stubs for skipped legacy/display/PM/UVD/VCE modules
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <linux_compat.h>
#include <drm_compat.h>
#include "radeon.h"
#include "radeon_asic.h"
#include "evergreen_reg.h"

/*
 * Real GART page-table entry helpers shared by R600, Evergreen, and Northern Islands
 * (HD 5000/6000: CEDAR, REDWOOD, JUNIPER, CYPRESS, CAICOS, TURKS, BARTS, CAYMAN).
 */
uint64_t rs600_gart_get_page_entry(uint64_t addr, uint32_t flags)
{
    addr = addr & 0xFFFFFFFFFFFFF000ULL;
    addr |= R600_PTE_SYSTEM;
    if (flags & RADEON_GART_PAGE_VALID)
        addr |= R600_PTE_VALID;
    if (flags & RADEON_GART_PAGE_READ)
        addr |= R600_PTE_READABLE;
    if (flags & RADEON_GART_PAGE_WRITE)
        addr |= R600_PTE_WRITEABLE;
    if (flags & RADEON_GART_PAGE_SNOOP)
        addr |= R600_PTE_SNOOPED;
    return addr;
}

void rs600_gart_set_page(struct radeon_device *rdev, unsigned i, uint64_t entry)
{
    void __iomem *ptr = (void __iomem *)rdev->gart.ptr;
    writeq(entry, (u8 __iomem *)ptr + ((size_t)i * 8));
}

/* Real indirect MMIO and PCI I/O register accessors used by RREG32/WREG32/ATOMBIOS */
uint32_t r100_mm_rreg_slow(struct radeon_device *rdev, uint32_t reg)
{
    unsigned long flags;
    uint32_t ret;

    spin_lock_irqsave(&rdev->mmio_idx_lock, flags);
    writel(reg, ((u8 __iomem *)rdev->rmmio) + RADEON_MM_INDEX);
    ret = readl(((u8 __iomem *)rdev->rmmio) + RADEON_MM_DATA);
    spin_unlock_irqrestore(&rdev->mmio_idx_lock, flags);
    return ret;
}

void r100_mm_wreg_slow(struct radeon_device *rdev, uint32_t reg, uint32_t v)
{
    unsigned long flags;

    spin_lock_irqsave(&rdev->mmio_idx_lock, flags);
    writel(reg, ((u8 __iomem *)rdev->rmmio) + RADEON_MM_INDEX);
    writel(v, ((u8 __iomem *)rdev->rmmio) + RADEON_MM_DATA);
    spin_unlock_irqrestore(&rdev->mmio_idx_lock, flags);
}

u32 r100_io_rreg(struct radeon_device *rdev, u32 reg)
{
    if (!rdev->rio_mem)
        return r100_mm_rreg_slow(rdev, reg);
    if (reg < rdev->rio_mem_size)
        return ioread32((u8 __iomem *)rdev->rio_mem + reg);
    iowrite32(reg, (u8 __iomem *)rdev->rio_mem + RADEON_MM_INDEX);
    return ioread32((u8 __iomem *)rdev->rio_mem + RADEON_MM_DATA);
}

void r100_io_wreg(struct radeon_device *rdev, u32 reg, u32 v)
{
    if (!rdev->rio_mem)
    {
        r100_mm_wreg_slow(rdev, reg, v);
        return;
    }
    if (reg < rdev->rio_mem_size)
    {
        iowrite32(v, (u8 __iomem *)rdev->rio_mem + reg);
    }
    else
    {
        iowrite32(reg, (u8 __iomem *)rdev->rio_mem + RADEON_MM_INDEX);
        iowrite32(v, (u8 __iomem *)rdev->rio_mem + RADEON_MM_DATA);
    }
}

void rv515_vga_render_disable(struct radeon_device *rdev)
{
    /* Clear VGA_VSTATUS_CNTL (bits 17:16) in R_000300_VGA_RENDER_CONTROL */
    WREG32(0x000300, RREG32(0x000300) & ~0x00030000U);
}

void rv515_mc_stop(struct radeon_device *rdev, struct rv515_mc_save *save)
{
    (void)rdev;
    if (save)
        memset(save, 0, sizeof(*save));
}

void rv515_mc_resume(struct radeon_device *rdev, struct rv515_mc_save *save)
{
    (void)rdev;
    (void)save;
}

/* Skipped SI/CIK/Audio/Legacy/Display/UVD/VCE/Combios stubs */
u32 cik_get_csb_size(struct radeon_device *rdev) { (void)rdev; return 0; }
void cik_get_csb_buffer(struct radeon_device *rdev, volatile u32 *buffer) { (void)rdev; (void)buffer; }
void cik_init_cp_pg_table(struct radeon_device *rdev) { (void)rdev; }
u32 si_get_csb_size(struct radeon_device *rdev) { (void)rdev; return 0; }
void si_get_csb_buffer(struct radeon_device *rdev, volatile u32 *buffer) { (void)rdev; (void)buffer; }
void r600_audio_update_hdmi(struct work_struct *work) { (void)work; }
void radeon_audio_component_init(struct radeon_device *rdev) { (void)rdev; }
void radeon_audio_component_fini(struct radeon_device *rdev) { (void)rdev; }
void radeon_add_legacy_encoder(struct drm_device *dev, uint32_t encoder_enum, uint32_t supported_device)
{
    (void)dev; (void)encoder_enum; (void)supported_device;
}
void radeon_atom_disp_eng_pll_init(struct radeon_device *rdev) { (void)rdev; }
void radeon_atom_encoder_init(struct radeon_device *rdev) { (void)rdev; }
bool radeon_combios_get_clock_info(struct drm_device *dev) { (void)dev; return false; }
void radeon_combios_initialize_bios_scratch_regs(struct drm_device *dev) { (void)dev; }
void radeon_connector_hotplug(struct drm_connector *connector) { (void)connector; }
struct drm_connector *radeon_get_connector_for_encoder(struct drm_encoder *encoder) { (void)encoder; return NULL; }
uint32_t radeon_get_encoder_enum(struct drm_device *dev, uint32_t supported_device, uint8_t dac)
{
    (void)dev; (void)supported_device; (void)dac;
    return 0;
}
int radeon_get_monitor_bpc(struct drm_connector *connector) { (void)connector; return 8; }
struct radeon_i2c_chan *radeon_i2c_create(struct drm_device *dev, struct radeon_i2c_bus_rec *rec, const char *name)
{
    (void)dev; (void)rec; (void)name;
    return NULL;
}
int radeon_pm_get_type_index(struct radeon_device *rdev, enum radeon_pm_state_type ps_type, int instance)
{
    int i;
    int found_instance = -1;

    if (!rdev || !rdev->pm.power_state || rdev->pm.num_power_states <= 0)
        return 0;

    for (i = 0; i < rdev->pm.num_power_states; i++)
    {
        if (rdev->pm.power_state[i].type == ps_type)
        {
            found_instance++;
            if (found_instance == instance)
                return i;
        }
    }
    if (rdev->pm.default_power_state_index >= 0 &&
        rdev->pm.default_power_state_index < rdev->pm.num_power_states)
        return rdev->pm.default_power_state_index;
    return 0;
}
void radeon_update_display_priority(struct radeon_device *rdev) { (void)rdev; }
int radeon_vce_get_create_msg(struct radeon_device *rdev, int ring, uint32_t handle, struct radeon_fence **fence)
{
    (void)rdev; (void)ring; (void)handle;
    if (fence) *fence = NULL;
    return -ENODEV;
}
int radeon_vce_get_destroy_msg(struct radeon_device *rdev, int ring, uint32_t handle, struct radeon_fence **fence)
{
    (void)rdev; (void)ring; (void)handle;
    if (fence) *fence = NULL;
    return -ENODEV;
}
void rs690_pm_info(struct radeon_device *rdev) { (void)rdev; }
int vce_v1_0_init(struct radeon_device *rdev) { (void)rdev; return -ENODEV; }
int vce_v1_0_resume(struct radeon_device *rdev) { (void)rdev; return 0; }

/* Phase 1 render-only stubs: keep UEFI GOP scanout intact via softgpu_engine */
int radeon_modeset_init(struct radeon_device *rdev)
{
    if (!rdev)
        return -EINVAL;
    rdev->mode_info.mode_config_initialized = false;
    return 0;
}

void radeon_modeset_fini(struct radeon_device *rdev)
{
    (void)rdev;
}

int radeon_pm_init(struct radeon_device *rdev)
{
    int i, j;

    if (!rdev)
        return 0;
    rdev->pm.dpm_enabled = false;
    rdev->pm.pm_method = PM_METHOD_PROFILE;
    rdev->pm.default_sclk = rdev->clock.default_sclk;
    rdev->pm.default_mclk = rdev->clock.default_mclk;
    rdev->pm.current_sclk = (rdev->asic && rdev->asic->pm.get_engine_clock &&
                             rdev->mode_info.atom_context)
                            ? radeon_get_engine_clock(rdev)
                            : rdev->clock.default_sclk;
    rdev->pm.current_mclk = (rdev->asic && rdev->asic->pm.get_memory_clock &&
                             rdev->mode_info.atom_context)
                            ? radeon_get_memory_clock(rdev)
                            : rdev->clock.default_mclk;
    if (!rdev->pm.default_sclk)
        rdev->pm.default_sclk = rdev->pm.current_sclk;
    if (!rdev->pm.default_mclk)
        rdev->pm.default_mclk = rdev->pm.current_mclk;

    if (rdev->is_atom_bios && rdev->mode_info.atom_context)
    {
        radeon_atombios_get_power_modes(rdev);
        for (i = 0; i < rdev->pm.num_power_states; ++i)
        {
            struct radeon_power_state *ps = &rdev->pm.power_state[i];
            for (j = 0; j < ps->num_clock_modes; ++j)
            {
                struct radeon_pm_clock_info *ci = &ps->clock_info[j];
                DRM_INFO("radeon: pm state[%d] type=%d mode[%d]: sclk=%u.%02uMHz mclk=%u.%02uMHz vddc=%umV vddci=%umV\n",
                         i, (int)ps->type, j,
                         ci->sclk / 100, ci->sclk % 100,
                         ci->mclk / 100, ci->mclk % 100,
                         (unsigned)ci->voltage.voltage,
                         (unsigned)ci->voltage.vddci);
            }
        }
    }

    DRM_INFO("radeon: boot clocks current sclk=%u.%02uMHz mclk=%u.%02uMHz (default sclk=%u.%02uMHz mclk=%u.%02uMHz)\n",
             rdev->pm.current_sclk / 100, rdev->pm.current_sclk % 100,
             rdev->pm.current_mclk / 100, rdev->pm.current_mclk % 100,
             rdev->pm.default_sclk / 100, rdev->pm.default_sclk % 100,
             rdev->pm.default_mclk / 100, rdev->pm.default_mclk % 100);
    return 0;
}

int radeon_pm_late_init(struct radeon_device *rdev)
{
    static const u32 crtc_offsets[6] = {
        EVERGREEN_CRTC0_REGISTER_OFFSET,
        EVERGREEN_CRTC1_REGISTER_OFFSET,
        EVERGREEN_CRTC2_REGISTER_OFFSET,
        EVERGREEN_CRTC3_REGISTER_OFFSET,
        EVERGREEN_CRTC4_REGISTER_OFFSET,
        EVERGREEN_CRTC5_REGISTER_OFFSET,
    };
    int ps_idx, cm_idx;
    struct radeon_power_state *ps;
    struct radeon_pm_clock_info *ci;
    bool crtc_was_enabled[6] = { false, false, false, false, false, false };
    unsigned int n_crtc, i;
    u32 target_sclk, target_mclk, new_sclk, new_mclk;

    if (!rdev || !rdev->is_atom_bios || !rdev->mode_info.atom_context ||
        (rdev->flags & RADEON_IS_IGP) ||
        rdev->family < CHIP_CEDAR || rdev->family > CHIP_CAYMAN ||
        !rdev->asic || !rdev->asic->pm.set_engine_clock ||
        !rdev->asic->pm.set_memory_clock || !rdev->asic->pm.misc ||
        !rdev->pm.power_state || rdev->pm.num_power_states <= 0)
        return 0;

    ps_idx = radeon_pm_get_type_index(rdev, POWER_STATE_TYPE_PERFORMANCE, 0);
    if (ps_idx < 0 || ps_idx >= rdev->pm.num_power_states)
        return 0;
    ps = &rdev->pm.power_state[ps_idx];
    if (!ps->clock_info || ps->num_clock_modes <= 0)
        return 0;

    cm_idx = ps->num_clock_modes - 1;
    ci = &ps->clock_info[cm_idx];
    if (!ci->sclk || !ci->mclk || ci->sclk > 150000 || ci->mclk > 200000)
        return 0;

    /* Match upstream radeon_set_power_state(): never exceed VBIOS default clocks. */
    target_sclk = ci->sclk;
    target_mclk = ci->mclk;
    if (rdev->pm.default_sclk && target_sclk > rdev->pm.default_sclk)
        target_sclk = rdev->pm.default_sclk;
    if (rdev->pm.default_mclk && target_mclk > rdev->pm.default_mclk)
        target_mclk = rdev->pm.default_mclk;
    if (target_sclk <= rdev->pm.current_sclk && target_mclk <= rdev->pm.current_mclk)
        return 0;

    /* evergreen_pm_misc() only programs VOLTAGE_SW entries; never raise clocks
     * if the board uses VOLTAGE_GPIO/other or unresolved virtual voltage IDs
     * (0xff0x) for either VDDC or VDDCI. */
    if (ci->voltage.type != VOLTAGE_SW)
    {
        DRM_INFO("radeon: skipping perf clock transition (unsupported voltage type=%d)\n",
                 (int)ci->voltage.type);
        return 0;
    }
    if (!ci->voltage.voltage || (ci->voltage.voltage & 0xff00) == 0xff00 ||
        (ci->voltage.vddci & 0xff00) == 0xff00)
    {
        DRM_INFO("radeon: skipping perf clock transition (unresolved vddc=0x%x vddci=0x%x)\n",
                 (unsigned)ci->voltage.voltage, (unsigned)ci->voltage.vddci);
        return 0;
    }

    /*
     * Serialize MCLK/PLL transition in upstream lock order (mclk_lock -> ring_lock),
     * drain all ready GPU rings and MC, and enter VBlank before pausing CRTC display
     * reads for MCLK retrain.
     */
    down_write(&rdev->pm.mclk_lock);
    mutex_lock(&rdev->ring_lock);

    for (i = 0; i < RADEON_NUM_RINGS; ++i)
    {
        if (rdev->ring[i].ready)
        {
            int wait_err = radeon_fence_wait_empty(rdev, (int)i);
            if (wait_err < 0)
            {
                DRM_WARN("radeon: skipping perf clock transition (ring %u busy: %d)\n",
                         i, wait_err);
                mutex_unlock(&rdev->ring_lock);
                up_write(&rdev->pm.mclk_lock);
                return 0;
            }
        }
    }
    if (rdev->asic->mc_wait_for_idle)
    {
        int mc_err = radeon_mc_wait_for_idle(rdev);
        if (mc_err)
        {
            DRM_WARN("radeon: skipping perf clock transition (MC not idle: %d)\n", mc_err);
            mutex_unlock(&rdev->ring_lock);
            up_write(&rdev->pm.mclk_lock);
            return 0;
        }
    }

    /*
     * Follow upstream radeon_set_power_state() clock-increase sequence:
     * 1. Raise VDDC/VDDCI voltage first via AtomBIOS SetVoltage.
     * 2. Raise engine clock (SCLK) via AtomBIOS SetEngineClock.
     * 3. Wait for active CRTC VBlank, pause CRTC display read requests, verify
     *    MC idle, and raise memory clock (MCLK) via AtomBIOS SetMemoryClock.
     */
    rdev->pm.requested_power_state_index = ps_idx;
    rdev->pm.requested_clock_mode_index = cm_idx;
    rdev->pm.current_vddc = 0;
    rdev->pm.current_vddci = 0;
    rdev->asic->pm.misc(rdev);
    mdelay(1);

    if (target_sclk > rdev->pm.current_sclk)
    {
        radeon_set_engine_clock(rdev, target_sclk);
        mdelay(1);
    }

    if (target_mclk > rdev->pm.current_mclk)
    {
        int mc_err = 0;

        n_crtc = rdev->num_crtc > 0 ? (unsigned int)rdev->num_crtc : 2U;
        if (n_crtc > 6U)
            n_crtc = 6U;
        for (i = 0; i < n_crtc; ++i)
        {
            u32 ctrl = RREG32(EVERGREEN_CRTC_CONTROL + crtc_offsets[i]);
            if (ctrl & EVERGREEN_CRTC_MASTER_EN)
            {
                unsigned int poll;

                crtc_was_enabled[i] = true;
                /* Wait up to ~20 ms for VBlank before blanking display reads. */
                for (poll = 0; poll < 200U; ++poll)
                {
                    if (RREG32(EVERGREEN_CRTC_STATUS + crtc_offsets[i]) & EVERGREEN_CRTC_V_BLANK)
                        break;
                    udelay(100);
                }
                WREG32(EVERGREEN_CRTC_CONTROL + crtc_offsets[i],
                       ctrl | EVERGREEN_CRTC_DISP_READ_REQUEST_DISABLE);
                (void)RREG32(EVERGREEN_CRTC_CONTROL + crtc_offsets[i]);
            }
        }
        udelay(200);
        if (rdev->asic->mc_wait_for_idle)
            mc_err = radeon_mc_wait_for_idle(rdev);
        if (mc_err == 0)
        {
            radeon_set_memory_clock(rdev, target_mclk);
            mdelay(1);
        }
        else
        {
            DRM_WARN("radeon: skipping MCLK transition (MC busy after CRTC pause: %d)\n", mc_err);
        }
        for (i = 0; i < n_crtc; ++i)
        {
            if (crtc_was_enabled[i])
            {
                u32 ctrl = RREG32(EVERGREEN_CRTC_CONTROL + crtc_offsets[i]);
                WREG32(EVERGREEN_CRTC_CONTROL + crtc_offsets[i],
                       ctrl & ~EVERGREEN_CRTC_DISP_READ_REQUEST_DISABLE);
                (void)RREG32(EVERGREEN_CRTC_CONTROL + crtc_offsets[i]);
            }
        }
    }

    new_sclk = rdev->asic->pm.get_engine_clock ? radeon_get_engine_clock(rdev) : target_sclk;
    new_mclk = rdev->asic->pm.get_memory_clock ? radeon_get_memory_clock(rdev) : target_mclk;
    rdev->pm.current_sclk = new_sclk ? new_sclk : target_sclk;
    rdev->pm.current_mclk = new_mclk ? new_mclk : target_mclk;
    rdev->pm.default_sclk = rdev->pm.current_sclk;
    rdev->pm.default_mclk = rdev->pm.current_mclk;
    rdev->pm.current_power_state_index = ps_idx;
    rdev->pm.current_clock_mode_index = cm_idx;

    mutex_unlock(&rdev->ring_lock);
    up_write(&rdev->pm.mclk_lock);

    DRM_INFO("radeon: perf clocks active sclk=%u.%02uMHz mclk=%u.%02uMHz vddc=%umV (state=%d mode=%d)\n",
             rdev->pm.current_sclk / 100, rdev->pm.current_sclk % 100,
             rdev->pm.current_mclk / 100, rdev->pm.current_mclk % 100,
             (unsigned)rdev->pm.current_vddc, ps_idx, cm_idx);
    return 0;
}

void radeon_pm_fini(struct radeon_device *rdev)
{
    int i;

    if (!rdev)
        return;
    if (rdev->pm.power_state)
    {
        for (i = 0; i < rdev->pm.num_power_states; ++i)
            kfree(rdev->pm.power_state[i].clock_info);
        kfree(rdev->pm.power_state);
        rdev->pm.power_state = NULL;
    }
    rdev->pm.num_power_states = 0;
}

void radeon_pm_suspend(struct radeon_device *rdev)
{
    (void)rdev;
}

void radeon_pm_resume(struct radeon_device *rdev)
{
    (void)rdev;
}

void radeon_pm_compute_clocks(struct radeon_device *rdev)
{
    (void)rdev;
}

void radeon_pm_acpi_event_handler(struct radeon_device *rdev)
{
    (void)rdev;
}

void radeon_pm_debugfs_init(struct radeon_device *rdev)
{
    (void)rdev;
}

void radeon_dpm_enable_uvd(struct radeon_device *rdev, bool enable)
{
    (void)rdev;
    (void)enable;
}

int radeon_agp_init(struct radeon_device *rdev)
{
    (void)rdev;
    return -ENODEV;
}

void radeon_agp_resume(struct radeon_device *rdev)
{
    (void)rdev;
}

void radeon_agp_suspend(struct radeon_device *rdev)
{
    (void)rdev;
}

void radeon_agp_fini(struct radeon_device *rdev)
{
    (void)rdev;
}

void radeon_combios_asic_init(struct drm_device *dev)
{
    (void)dev;
}

void radeon_register_atpx_handler(void) { }
void radeon_unregister_atpx_handler(void) { }
bool radeon_has_atpx(void) { return false; }
bool radeon_has_atpx_dgpu_power_cntl(void) { return false; }
bool radeon_is_atpx_hybrid(void) { return false; }
bool radeon_acpi_is_pcie_performance_request_supported(struct radeon_device *rdev) { (void)rdev; return false; }
int radeon_acpi_pcie_performance_request(struct radeon_device *rdev, u8 perf_req, bool advertise)
{
    (void)rdev; (void)perf_req; (void)advertise;
    return -EINVAL;
}
int radeon_acpi_pcie_notify_device_ready(struct radeon_device *rdev) { (void)rdev; return 0; }

/* PRIME / dma-buf stubs (Phase 1 single-GPU local GEM) */
struct drm_gem_object *radeon_gem_prime_import_sg_table(struct drm_device *dev,
                                                        struct dma_buf_attachment *attach,
                                                        struct sg_table *sg)
{
    (void)dev; (void)attach; (void)sg;
    return ERR_PTR(-ENOSYS);
}

int radeon_gem_prime_pin(struct drm_gem_object *obj) { (void)obj; return -ENOSYS; }
void radeon_gem_prime_unpin(struct drm_gem_object *obj) { (void)obj; }
struct sg_table *radeon_gem_prime_get_sg_table(struct drm_gem_object *obj) { (void)obj; return ERR_PTR(-ENOSYS); }
struct dma_buf *radeon_gem_prime_export(struct drm_gem_object *gobj, int flags) { (void)gobj; (void)flags; return ERR_PTR(-ENOSYS); }

/* Display / I2C / audio / UVD / VCE stubs */
void radeon_i2c_init(struct radeon_device *rdev) { (void)rdev; }
void radeon_i2c_fini(struct radeon_device *rdev) { (void)rdev; }
struct radeon_i2c_chan *radeon_i2c_lookup(struct radeon_device *rdev, struct radeon_i2c_bus_rec *i2c_bus)
{
    (void)rdev; (void)i2c_bus;
    return NULL;
}
void radeon_i2c_add(struct radeon_device *rdev, struct radeon_i2c_bus_rec *rec, const char *name)
{
    (void)rdev; (void)rec; (void)name;
}
void radeon_audio_fini(struct radeon_device *rdev) { (void)rdev; }
int radeon_audio_init(struct radeon_device *rdev) { (void)rdev; return 0; }
void radeon_audio_detect(struct drm_connector *connector, struct drm_encoder *encoder, enum drm_connector_status status)
{
    (void)connector; (void)encoder; (void)status;
}

void radeon_vce_free_handles(struct radeon_device *rdev, struct drm_file *filp) { (void)rdev; (void)filp; }
int radeon_vce_cs_parse(struct radeon_cs_parser *p) { (void)p; return -EINVAL; }
int radeon_vce_init(struct radeon_device *rdev) { (void)rdev; return -ENODEV; }
void radeon_vce_fini(struct radeon_device *rdev) { (void)rdev; }
int radeon_vce_suspend(struct radeon_device *rdev) { (void)rdev; return 0; }
int radeon_vce_resume(struct radeon_device *rdev) { (void)rdev; return 0; }
void radeon_vce_note_usage(struct radeon_device *rdev) { (void)rdev; }

void radeon_mn_lock(struct radeon_bo *bo) { (void)bo; }
void radeon_mn_unlock(struct radeon_bo *bo) { (void)bo; }

void radeon_display_page_flip_work(struct work_struct *work) { (void)work; }
int radeon_crtc_page_flip_target(struct drm_crtc *crtc, struct drm_framebuffer *fb,
                                 struct drm_pending_vblank_event *event, uint32_t page_flip_flags,
                                 uint32_t target, struct drm_modeset_acquire_ctx *ctx)
{
    (void)crtc; (void)fb; (void)event; (void)page_flip_flags; (void)target; (void)ctx;
    return -ENOSYS;
}
void radeon_atombios_set_clock_gating(struct radeon_device *rdev, int enable) { (void)rdev; (void)enable; }
void atombios_set_backlight_level(struct radeon_encoder *radeon_encoder, u8 level) { (void)radeon_encoder; (void)level; }
u8 atombios_get_backlight_level(struct radeon_encoder *radeon_encoder) { (void)radeon_encoder; return 0; }
void radeon_add_atom_connector(struct drm_device *dev, uint32_t connector_id, uint32_t supported_device,
                               int connector_type, struct radeon_i2c_bus_rec *i2c_bus,
                               uint32_t igp_lane_info, uint16_t connector_object_id,
                               struct radeon_hpd *hpd, struct radeon_router *router)
{
    (void)dev; (void)connector_id; (void)supported_device; (void)connector_type;
    (void)i2c_bus; (void)igp_lane_info; (void)connector_object_id; (void)hpd; (void)router;
}
void radeon_add_atom_encoder(struct drm_device *dev, uint32_t encoder_enum, uint32_t supported_device, u16 caps)
{
    (void)dev; (void)encoder_enum; (void)supported_device; (void)caps;
}
void radeon_link_encoder_connector(struct drm_device *dev) { (void)dev; }
void radeon_setup_mst_connector(struct drm_device *dev) { (void)dev; }
void radeon_dp_set_rx_power_state(struct drm_connector *connector, u8 power_state) { (void)connector; (void)power_state; }
int radeon_get_crtc_scanoutpos(struct drm_device *dev, unsigned int pipe, unsigned int flags,
                               int *vpos, int *hpos, ktime_t *stime, ktime_t *etime,
                               const struct drm_display_mode *mode)
{
    (void)dev; (void)pipe; (void)flags; (void)stime; (void)etime; (void)mode;
    if (vpos) *vpos = 0;
    if (hpos) *hpos = 0;
    return 0;
}
void radeon_crtc_handle_vblank(struct radeon_device *rdev, int crtc_id) { (void)rdev; (void)crtc_id; }
void radeon_crtc_handle_flip(struct radeon_device *rdev, int crtc_id) { (void)rdev; (void)crtc_id; }
