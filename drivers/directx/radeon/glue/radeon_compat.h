/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Compatibility pre-include for upstream Linux 6.12 radeon sources
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#include <linux_compat.h>
#include <drm_compat.h>

/* Suppress optional subsystems not used in Phase 1 render-only bringup */
#undef CONFIG_ACPI
#undef CONFIG_AGP
#undef CONFIG_VGA_SWITCHEROO
#undef CONFIG_HWMON
#undef CONFIG_DEBUG_FS
#undef CONFIG_SYSFS
#undef CONFIG_DRM_FBDEV_EMULATION
#undef CONFIG_MMU_NOTIFIER
#undef CONFIG_COMPAT
#undef CONFIG_BACKLIGHT_CLASS_DEVICE
#undef CONFIG_MTRR
#undef CONFIG_X86_PAT
#undef CONFIG_X86
#undef CONFIG_PPC64
#undef CONFIG_PPC
#undef CONFIG_SPARC
#undef CONFIG_PM_SLEEP
#undef CONFIG_VGA_CONSOLE
#undef CONFIG_FB_EFI
#undef CONFIG_FB_VESA
#undef CONFIG_DMI

#ifndef KBUILD_MODNAME
#define KBUILD_MODNAME "radeon"
#endif

#ifndef LITTLEENDIAN_CPU
#define LITTLEENDIAN_CPU 1
#endif

#ifndef TRUE
#define TRUE true
#endif

#ifndef FALSE
#define FALSE false
#endif

#ifndef MODULE_VERSION
#define MODULE_VERSION(x)
#endif

#ifndef __initdata
#define __initdata
#endif

#ifndef __ro_after_init
#define __ro_after_init
#endif

#ifndef PAGE_ALIGN_DOWN
#define PAGE_ALIGN_DOWN(addr) ALIGN_DOWN(addr, PAGE_SIZE)
#endif

#ifndef lower_16_bits
#define lower_16_bits(n) ((u16)((n) & 0xffffU))
#endif

#ifndef upper_16_bits
#define upper_16_bits(n) ((u16)(((u32)(n)) >> 16))
#endif

#ifndef __le32_to_cpu
#define __le16_to_cpu(x) ((u16)(x))
#define __le32_to_cpu(x) ((u32)(x))
#define __le64_to_cpu(x) ((u64)(x))
#define __cpu_to_le16(x) ((__le16)(x))
#define __cpu_to_le32(x) ((__le32)(x))
#define __cpu_to_le64(x) ((__le64)(x))
#endif

/* Attribute/sysfs placeholders */
struct kobject;
struct attribute
{
    const char *name;
    umode_t mode;
};

struct device_attribute
{
    struct attribute attr;
    ssize_t (*show)(struct device *dev, struct device_attribute *attr, char *buf);
    ssize_t (*store)(struct device *dev, struct device_attribute *attr, const char *buf, size_t count);
};

struct bin_attribute
{
    struct attribute attr;
    size_t size;
    void *private;
    ssize_t (*read)(struct file *, struct kobject *, struct bin_attribute *, char *, loff_t, size_t);
    ssize_t (*write)(struct file *, struct kobject *, struct bin_attribute *, char *, loff_t, size_t);
};

struct attribute_group
{
    const char *name;
    struct attribute **attrs;
    struct bin_attribute **bin_attrs;
};

#define DEVICE_ATTR(_name, _mode, _show, _store) \
    struct device_attribute dev_attr_##_name = { { .name = __stringify(_name), .mode = (_mode) }, (_show), (_store) }
#define DEVICE_ATTR_RO(_name) \
    struct device_attribute dev_attr_##_name = { { .name = __stringify(_name), .mode = 0444 }, _name##_show, NULL }
#define DEVICE_ATTR_RW(_name) \
    struct device_attribute dev_attr_##_name = { { .name = __stringify(_name), .mode = 0644 }, _name##_show, _name##_store }

static inline int sysfs_create_file(struct kobject *kobj, const struct attribute *attr) { (void)kobj; (void)attr; return 0; }
static inline void sysfs_remove_file(struct kobject *kobj, const struct attribute *attr) { (void)kobj; (void)attr; }
static inline int sysfs_create_group(struct kobject *kobj, const struct attribute_group *grp) { (void)kobj; (void)grp; return 0; }
static inline void sysfs_remove_group(struct kobject *kobj, const struct attribute_group *grp) { (void)kobj; (void)grp; }
static inline int device_create_file(struct device *dev, const struct device_attribute *attr) { (void)dev; (void)attr; return 0; }
static inline void device_remove_file(struct device *dev, const struct device_attribute *attr) { (void)dev; (void)attr; }

/* Standard Linux interval tree built on linux-compat INTERVAL_TREE_DEFINE */
struct interval_tree_node
{
    struct rb_node rb;
    unsigned long start;
    unsigned long last;
    unsigned long __subtree_last;
};

#define _RADEON_IT_START(node) ((node)->start)
#define _RADEON_IT_LAST(node)  ((node)->last)
INTERVAL_TREE_DEFINE(struct interval_tree_node, rb, unsigned long, __subtree_last,
                     _RADEON_IT_START, _RADEON_IT_LAST, static inline, interval_tree)

/* Minimal DRM KMS / I2C / VGA / AGP placeholders for Phase 1 render-only bringup */
#define DP_RECEIVER_CAP_SIZE 0x10
#define DP_MAX_DOWNSTREAM_PORTS 0x10
#define DP_AUX_MAX_PAYLOAD_BYTES 16
#define HDMI_INFOFRAME_SIZE(type) 32
#define CRTC_INTERLACE_HALVE_V (1U << 0)
#define IRQ_NOTCONNECTED (1U << 31)
#define PCI_VENDOR_ID_APPLE 0x106b
#define PCI_DEVICE_ID_ATI_RADEON_QY 0x5159
#define DPM_FLAG_NO_DIRECT_COMPLETE (1U << 0)
#define FOLL_WRITE (1U << 0)
#ifndef system_power_efficient_wq
#define system_power_efficient_wq system_wq
#endif

enum mode_set_atomic
{
    LEAVE_ATOMIC_MODE_SET = 0,
    ENTER_ATOMIC_MODE_SET = 1,
};

enum drm_connector_status
{
    connector_status_connected = 1,
    connector_status_disconnected = 2,
    connector_status_unknown = 3,
};

struct drm_dp_aux_msg
{
    unsigned int address;
    u8 request;
    u8 reply;
    void *buffer;
    size_t size;
};

struct drm_format_info
{
    u32 format;
    u8 cpp[4];
};

struct drm_modeset_acquire_ctx { int dummy; };
struct drm_mode_set { int dummy; };
struct mmu_interval_notifier { int dummy; };
struct drm_dp_aux { const char *name; struct device *dev; };
struct drm_edid { int dummy; };
struct edid { u8 raw[128]; };
struct drm_property { const char *name; };
struct drm_property_blob { int dummy; };
struct drm_pending_vblank_event { int dummy; };
struct drm_framebuffer
{
    struct drm_device *dev;
    u32 width;
    u32 height;
    u32 pitches[4];
    const struct drm_format_info *format;
    struct drm_gem_object *obj[4];
};
struct drm_plane { struct list_head head; struct drm_device *dev; struct drm_framebuffer *fb; };
struct drm_encoder { struct list_head head; struct drm_device *dev; struct drm_crtc *crtc; u32 encoder_type; u32 possible_crtcs; };
struct drm_display_mode
{
    int clock;
    int hdisplay;
    int vdisplay;
    int htotal;
    int vtotal;
    int hsync_start;
    int hsync_end;
    int vsync_start;
    int vsync_end;
    int flags;
    int width_mm;
    int height_mm;
    int crtc_htotal;
    int crtc_vtotal;
    int crtc_hdisplay;
    int crtc_vdisplay;
    int crtc_hsync_start;
    int crtc_hsync_end;
    int crtc_vsync_start;
    int crtc_vsync_end;
    int crtc_vblank_start;
    int crtc_vblank_end;
    int crtc_clock;
};
struct drm_crtc_state { bool active; };
struct drm_crtc
{
    struct list_head head;
    struct drm_device *dev;
    struct { u32 id; } base;
    struct mutex mutex;
    struct drm_crtc_state *state;
    struct drm_display_mode mode;
    struct drm_display_mode hwmode;
    struct drm_plane *primary;
    unsigned int index;
    bool enabled;
};
struct drm_connector
{
    struct list_head head;
    struct drm_device *dev;
    int status;
    int dpms;
    int connector_type;
    struct drm_encoder *encoder;
};
struct drm_connector_list_iter { int dummy; };
struct i2c_adapter { char name[48]; struct device dev; void *algo_data; };
struct i2c_msg { u16 addr; u16 flags; u16 len; u8 *buf; };
struct i2c_algo_bit_data { void *data; int udelay; int timeout; void (*setsda)(void *, int); void (*setscl)(void *, int); int (*getsda)(void *); int (*getscl)(void *); int (*pre_xfer)(struct i2c_adapter *); void (*post_xfer)(struct i2c_adapter *); };
struct backlight_device { int dummy; };
struct agp_bridge_data { int dummy; };
struct agp_kern_info { unsigned long aper_base; size_t aper_size; unsigned long mode; };

#define DRM_MODE_DPMS_ON 0
#define DRM_MODE_DPMS_OFF 3
#define DRM_MODE_CONNECTOR_Unknown 0
#define DRM_MODE_CONNECTOR_VGA 1
#define DRM_MODE_CONNECTOR_DVII 2
#define DRM_MODE_CONNECTOR_DVID 3
#define DRM_MODE_CONNECTOR_DVIA 4
#define DRM_MODE_CONNECTOR_HDMIA 11
#define DRM_MODE_CONNECTOR_DisplayPort 10
#define DRM_MODE_CONNECTOR_eDP 14
#define DRM_MODE_ENCODER_NONE 0
#define DRM_MODE_ENCODER_DAC 1
#define DRM_MODE_ENCODER_TMDS 2
#define DRM_MODE_ENCODER_LVDS 3
#define DRM_MODE_ENCODER_TVDAC 4
#define DRM_MODE_ENCODER_VIRTUAL 5
#ifndef DRM_MODE_FLAG_INTERLACE
#define DRM_MODE_FLAG_INTERLACE (1U << 4)
#endif
#ifndef DRM_MODE_FLAG_DBLSCAN
#define DRM_MODE_FLAG_DBLSCAN (1U << 5)
#endif

#define drm_for_each_crtc(crtc, dev) list_for_each_entry(crtc, &(dev)->mode_config.crtc_list, head)
#define drm_for_each_connector_iter(connector, iter) for ((connector) = NULL; (connector) != NULL; )
static inline void drm_connector_list_iter_begin(struct drm_device *dev, struct drm_connector_list_iter *iter) { (void)dev; (void)iter; }
static inline void drm_connector_list_iter_end(struct drm_connector_list_iter *iter) { (void)iter; }
static inline int drm_mode_vrefresh(const struct drm_display_mode *mode) { (void)mode; return 60; }
static inline void drm_modeset_lock(struct mutex *lock, struct drm_modeset_acquire_ctx *ctx) { (void)lock; (void)ctx; }
static inline void drm_modeset_unlock(struct mutex *lock) { (void)lock; }
static inline void drm_modeset_lock_all(struct drm_device *dev) { (void)dev; }
static inline void drm_modeset_unlock_all(struct drm_device *dev) { (void)dev; }
static inline int drm_mode_config_init(struct drm_device *dev) { (void)dev; return 0; }
static inline void drm_mode_config_cleanup(struct drm_device *dev) { (void)dev; }
static inline void drm_mode_config_reset(struct drm_device *dev) { (void)dev; }
static inline void drm_kms_helper_poll_init(struct drm_device *dev) { (void)dev; }
static inline void drm_kms_helper_poll_fini(struct drm_device *dev) { (void)dev; }
static inline void drm_kms_helper_poll_enable(struct drm_device *dev) { (void)dev; }
static inline void drm_kms_helper_poll_disable(struct drm_device *dev) { (void)dev; }
static inline void drm_kms_helper_hotplug_event(struct drm_device *dev) { (void)dev; }
static inline bool drm_helper_hpd_irq_event(struct drm_device *dev) { (void)dev; return false; }
static inline void drm_helper_resume_force_mode(struct drm_device *dev) { (void)dev; }
static inline void drm_helper_force_disable_all(struct drm_device *dev) { (void)dev; }
static inline int drm_vblank_init(struct drm_device *dev, unsigned int num_crtcs) { (void)dev; (void)num_crtcs; return 0; }
static inline void drm_crtc_vblank_on(struct drm_crtc *crtc) { (void)crtc; }
static inline void drm_crtc_vblank_off(struct drm_crtc *crtc) { (void)crtc; }
static inline bool drm_handle_vblank(struct drm_device *dev, unsigned int pipe) { (void)dev; (void)pipe; return false; }
static inline void drm_crtc_send_vblank_event(struct drm_crtc *crtc, struct drm_pending_vblank_event *e) { (void)crtc; (void)e; }
static inline void drm_crtc_vblank_put(struct drm_crtc *crtc) { (void)crtc; }
static inline u32 drm_crtc_vblank_count(struct drm_crtc *crtc) { (void)crtc; return 0; }
static inline int drm_aperture_remove_conflicting_pci_framebuffers(struct pci_dev *pdev, const struct drm_driver *req_driver) { (void)pdev; (void)req_driver; return 0; }
static inline bool drm_firmware_drivers_only(void) { return false; }
static inline int drm_invalid_op(struct drm_device *dev, void *data, struct drm_file *file_priv) { (void)dev; (void)data; (void)file_priv; return -EINVAL; }
static inline int drm_open(struct inode *inode, struct file *filp) { (void)inode; (void)filp; return -ENOSYS; }
static inline int drm_release(struct inode *inode, struct file *filp) { (void)inode; (void)filp; return 0; }
static inline int drm_gem_mmap(struct file *filp, struct vm_area_struct *vma) { (void)filp; (void)vma; return -ENOSYS; }
static inline unsigned int drm_poll(struct file *filp, struct poll_table_struct *wait) { (void)filp; (void)wait; return 0; }
static inline ssize_t drm_read(struct file *filp, char __user *buf, size_t count, loff_t *off) { (void)filp; (void)buf; (void)count; (void)off; return -ENOSYS; }
static inline long drm_ioctl(struct file *filp, unsigned int cmd, unsigned long arg) { (void)filp; (void)cmd; (void)arg; return -ENOSYS; }

#define VGA_RSRC_LEGACY_IO 0x01
#define VGA_RSRC_LEGACY_MEM 0x02
#define VGA_RSRC_NORMAL_IO 0x04
#define VGA_RSRC_NORMAL_MEM 0x08
static inline int vga_client_register(struct pci_dev *pdev, unsigned int (*set_decode)(struct pci_dev *pdev, bool decode)) { (void)pdev; (void)set_decode; return 0; }
static inline void vga_client_unregister(struct pci_dev *pdev) { (void)pdev; }
static inline int vga_get_interruptible(struct pci_dev *pdev, unsigned int rsrc) { (void)pdev; (void)rsrc; return 0; }
static inline void vga_put(struct pci_dev *pdev, unsigned int rsrc) { (void)pdev; (void)rsrc; }
enum vga_switcheroo_state
{
    VGA_SWITCHEROO_OFF = 0,
    VGA_SWITCHEROO_ON = 1,
    VGA_SWITCHEROO_INIT = 2,
};
struct vga_switcheroo_client_ops
{
    void (*set_gpu_state)(struct pci_dev *dev, enum vga_switcheroo_state state);
    void (*reprobe)(struct pci_dev *dev);
    bool (*can_switch)(struct pci_dev *dev);
    int (*gpu_bound)(struct pci_dev *dev, int id);
};
#define DRM_SWITCH_POWER_ON 0
#define DRM_SWITCH_POWER_OFF 1
#define DRM_SWITCH_POWER_CHANGING 2
#define DRM_SWITCH_POWER_DYNAMIC_OFF 3
static inline int vga_switcheroo_register_client(struct pci_dev *dev, const struct vga_switcheroo_client_ops *ops, bool dpc) { (void)dev; (void)ops; (void)dpc; return 0; }
static inline void vga_switcheroo_unregister_client(struct pci_dev *dev) { (void)dev; }
static inline bool vga_switcheroo_client_probe_defer(struct pci_dev *pdev) { (void)pdev; return false; }
static inline int vga_switcheroo_handler_flags(void) { return 0; }
static inline void vga_switcheroo_process_delayed_switch(void) { }
static inline int vga_switcheroo_init_domain_pm_ops(struct device *dev, struct dev_pm_domain *domain) { (void)dev; (void)domain; return 0; }
static inline void vga_switcheroo_fini_domain_pm_ops(struct device *dev) { (void)dev; }
static inline void console_lock(void) { }
static inline void console_unlock(void) { }
static inline void dev_pm_set_driver_flags(struct device *dev, u32 flags) { (void)dev; (void)flags; }
static inline void pm_runtime_allow(struct device *dev) { (void)dev; }
static inline void pm_runtime_forbid(struct device *dev) { (void)dev; }
static inline void drm_put_dev(struct drm_device *dev) { drm_dev_put(dev); }
static inline int drm_helper_connector_dpms(struct drm_connector *connector, int mode) { (void)connector; (void)mode; return 0; }
static inline void drm_mode_set_crtcinfo(struct drm_display_mode *p, int adjust_flags) { (void)p; (void)adjust_flags; }
static inline const struct drm_edid *drm_edid_alloc(const void *edid, size_t size) { (void)edid; (void)size; return NULL; }
static inline bool drm_edid_valid(const struct drm_edid *edid) { (void)edid; return false; }
static inline void drm_edid_free(const struct drm_edid *edid) { (void)edid; }
struct i2c_board_info { char type[20]; unsigned short addr; void *platform_data; };
struct i2c_client { int dummy; };
static inline struct i2c_client *i2c_new_client_device(struct i2c_adapter *adap, const struct i2c_board_info *info)
{
    (void)adap; (void)info;
    return NULL;
}
static inline struct drm_crtc *drm_crtc_find(struct drm_device *dev, struct drm_file *file_priv, uint32_t id)
{
    (void)dev; (void)file_priv; (void)id;
    return NULL;
}
static inline int pcie_get_readrq(struct pci_dev *dev) { (void)dev; return 512; }
static inline int pcie_set_readrq(struct pci_dev *dev, int rq) { (void)dev; (void)rq; return 0; }

/* Userptr / sg_page_iter minimal stubs (userptr not used by Phase 1 Mesa r600) */
struct mm_struct;
static inline void mmap_read_lock(struct mm_struct *mm) { (void)mm; }
static inline struct vm_area_struct *find_vma(struct mm_struct *mm, unsigned long addr) { (void)mm; (void)addr; return NULL; }
static inline long get_user_pages(unsigned long start, unsigned long nr_pages, unsigned int gup_flags, struct page **pages)
{
    (void)start; (void)nr_pages; (void)gup_flags; (void)pages;
    return -EOPNOTSUPP;
}
static inline void release_pages(struct page **pages, int nr) { (void)pages; (void)nr; }
struct sg_page_iter { struct scatterlist *sg; unsigned int sg_pgoffset; unsigned int maxents; };
static inline struct page *sg_page_iter_page(struct sg_page_iter *piter) { (void)piter; return NULL; }
#define for_each_sgtable_page(sgt, piter, pgoffset) for ((void)(sgt), (void)(piter), (void)(pgoffset); 0; )
static inline void mmu_notifier_synchronize(void) { }
static inline bool pcie_aspm_enabled(struct pci_dev *pdev) { (void)pdev; return false; }
static inline int power_supply_is_system_supplied(void) { return 1; }
static inline int drm_fbdev_ttm_setup(struct drm_device *dev, unsigned int preferred_bpp) { (void)dev; (void)preferred_bpp; return 0; }
static inline void drm_fb_helper_set_suspend_unlocked(void *fb_helper, bool suspend) { (void)fb_helper; (void)suspend; }

/* Helper aliases sometimes used by older radeon code */
#ifndef DRM_DEBUG_KMS
#define DRM_DEBUG_KMS(...) do { } while (0)
#endif
#ifndef DRM_DEBUG_DRIVER
#define DRM_DEBUG_DRIVER(...) do { } while (0)
#endif
#ifndef DRM_DEBUG_VBL
#define DRM_DEBUG_VBL(...) do { } while (0)
#endif
#ifndef DRM_INFO_ONCE
#define DRM_INFO_ONCE(...) DRM_INFO(__VA_ARGS__)
#endif
#ifndef dev_dbg_ratelimited
#define dev_dbg_ratelimited(dev, fmt, ...) do { (void)(dev); } while (0)
#endif
#ifndef dev_err_ratelimited
#define dev_err_ratelimited(dev, fmt, ...) dev_err(dev, fmt, ##__VA_ARGS__)
#endif
#ifndef dev_warn_ratelimited
#define dev_warn_ratelimited(dev, fmt, ...) dev_warn(dev, fmt, ##__VA_ARGS__)
#endif
#ifndef pr_warn_ratelimited
#define pr_warn_ratelimited(fmt, ...) pr_warn(fmt, ##__VA_ARGS__)
#endif
#ifndef WARN_ON_RATELIMIT
#define WARN_ON_RATELIMIT(cond, state) (!!(cond))
#endif
#ifndef DEFINE_RATELIMIT_STATE
#define DEFINE_RATELIMIT_STATE(name, interval, burst) int name = 0
#endif

/* PCI DMA mask compatibility aliases */
static inline int pci_set_consistent_dma_mask(struct pci_dev *pdev, u64 mask) { return dma_set_coherent_mask(&pdev->dev, mask); }
static inline int pci_set_dma_mask(struct pci_dev *pdev, u64 mask) { return dma_set_mask(&pdev->dev, mask); }
#ifndef DMA_BIT_MASK
#define DMA_BIT_MASK(n) (((n) == 64) ? ~0ULL : ((1ULL << (n)) - 1ULL))
#endif
#ifndef PCI_DMA_BIDIRECTIONAL
#define PCI_DMA_BIDIRECTIONAL DMA_BIDIRECTIONAL
#define PCI_DMA_TODEVICE DMA_TO_DEVICE
#define PCI_DMA_FROMDEVICE DMA_FROM_DEVICE
#endif

/* Firmware files are staged under system32\drivers\radeon\ */
#ifndef FW_ACTION_UEVENT
#define FW_ACTION_UEVENT 1
#endif
