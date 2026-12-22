/*
 * PROJECT:     LiberNT Linux kernel compatibility library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Linux PCI device, driver, config space and IRQ vector interfaces
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#define PCI_ANY_ID (~0U)
#define PCI_VENDOR_ID_ATI 0x1002
#define PCI_VENDOR_ID_AMD 0x1022
#define PCI_VENDOR_ID_INTEL 0x8086
#define PCI_VENDOR_ID_NVIDIA 0x10de
#define PCI_VENDOR_ID_LOONGSON 0x0014

#define PCI_CLASS_DISPLAY_VGA 0x0300
#define PCI_CLASS_DISPLAY_XGA 0x0301
#define PCI_CLASS_DISPLAY_3D 0x0302
#define PCI_CLASS_DISPLAY_OTHER 0x0380
#define PCI_BASE_CLASS_DISPLAY 0x03
#define PCI_CLASS_BRIDGE_HOST 0x0600
#define PCI_CLASS_ACCELERATOR_PROCESSING 0x1200
#define PCI_DEVICE(vend, dev) \
    .vendor = (vend), .device = (dev), \
    .subvendor = PCI_ANY_ID, .subdevice = PCI_ANY_ID

#define PCI_VENDOR_ID 0x00
#define PCI_DEVICE_ID 0x02
#define PCI_COMMAND 0x04
#define PCI_COMMAND_IO 0x0001
#define PCI_COMMAND_MEMORY 0x0002
#define PCI_COMMAND_MASTER 0x0004
#define PCI_COMMAND_INTX_DISABLE 0x0400
#define PCI_STATUS 0x06
#define PCI_STATUS_CAP_LIST 0x0010
#define PCI_CLASS_REVISION 0x08
#define PCI_REVISION_ID 0x08
#define PCI_CACHE_LINE_SIZE 0x0c
#define PCI_HEADER_TYPE 0x0e
#define PCI_BASE_ADDRESS_0 0x10
#define PCI_BASE_ADDRESS_SPACE 0x01
#define PCI_BASE_ADDRESS_SPACE_IO 0x01
#define PCI_BASE_ADDRESS_SPACE_MEMORY 0x00
#define PCI_BASE_ADDRESS_MEM_TYPE_MASK 0x06
#define PCI_BASE_ADDRESS_MEM_TYPE_64 0x04
#define PCI_BASE_ADDRESS_MEM_PREFETCH 0x08
#define PCI_SUBSYSTEM_VENDOR_ID 0x2c
#define PCI_SUBSYSTEM_ID 0x2e
#define PCI_ROM_ADDRESS 0x30
#define PCI_CAPABILITY_LIST 0x34
#define PCI_INTERRUPT_LINE 0x3c

#define PCI_CAP_ID_PM 0x01
#define PCI_CAP_ID_AGP 0x02
#define PCI_CAP_ID_MSI 0x05
#define PCI_CAP_ID_EXP 0x10
#define PCI_CAP_ID_MSIX 0x11
#define PCI_MSIX_FLAGS 2
#define PCI_MSIX_FLAGS_ENABLE 0x8000
#define PCI_CAP_LIST_ID 0
#define PCI_CAP_LIST_NEXT 1

#define PCI_EXT_CAP_ID(header) ((header) & 0x0000ffffU)
#define PCI_EXT_CAP_VER(header) (((header) >> 16) & 0xfU)
#define PCI_EXT_CAP_NEXT(header) (((header) >> 20) & 0xffcU)
#define PCI_EXT_CAP_ID_REBAR 0x15
#define PCI_EXT_CAP_ID_SRIOV 0x10
#define PCI_EXT_CAP_ID_VNDR 0x0b
#define PCI_EXT_CAP_ID_ATS 0x0f
#define PCI_EXT_CAP_ID_PRI 0x13
#define PCI_EXT_CAP_ID_PASID 0x1b

#define PCI_EXP_FLAGS 0x02
#define PCI_EXP_DEVCAP 0x04
#define PCI_EXP_DEVCTL 0x08
#define PCI_EXP_DEVSTA 0x0a
#define PCI_EXP_LNKCAP 0x0c
#define PCI_EXP_LNKCAP_SLS 0x0000000f
#define PCI_EXP_LNKCAP_MLW 0x000003f0
#define PCI_EXP_LNKCTL 0x10
#define PCI_EXP_LNKSTA 0x12
#define PCI_EXP_LNKSTA_CLS 0x000f
#define PCI_EXP_LNKSTA_NLW 0x03f0
#define PCI_EXP_DEVCAP2 0x24
#define PCI_EXP_DEVCAP2_ATOMIC_COMP32 0x00000080
#define PCI_EXP_DEVCAP2_ATOMIC_COMP64 0x00000100
#define PCI_EXP_DEVCAP2_ATOMIC_COMP128 0x00000200
#define PCI_EXP_DEVCTL2 0x28
#define PCI_EXP_DEVCTL2_ATOMIC_REQ 0x0040
#define PCI_EXP_LNKCAP2 0x2c
#define PCI_EXP_LNKCTL2 0x30

#define PCI_STD_NUM_BARS 6
#define PCI_ROM_RESOURCE 6
#define DEVICE_COUNT_RESOURCE 11

#define PCI_IRQ_LEGACY (1U << 0)
#define PCI_IRQ_MSI (1U << 1)
#define PCI_IRQ_MSIX (1U << 2)
#define PCI_IRQ_INTX PCI_IRQ_LEGACY
#define PCI_IRQ_ALL_TYPES (PCI_IRQ_LEGACY | PCI_IRQ_MSI | PCI_IRQ_MSIX)

#define PCI_DEVFN(slot, func) ((((slot) & 0x1fU) << 3) | ((func) & 0x07U))
#define PCI_SLOT(devfn) (((devfn) >> 3) & 0x1fU)
#define PCI_FUNC(devfn) ((devfn) & 0x07U)
#define PCI_BUS_NUM(xfn) (((xfn) >> 8) & 0xffU)

typedef int pci_power_t;
#define PCI_D0 ((pci_power_t)0)
#define PCI_D1 ((pci_power_t)1)
#define PCI_D2 ((pci_power_t)2)
#define PCI_D3hot ((pci_power_t)3)
#define PCI_D3cold ((pci_power_t)4)
#define PCI_UNKNOWN ((pci_power_t)5)

typedef unsigned int pci_ers_result_t;
typedef unsigned int pci_channel_state_t;
#define pci_channel_io_normal ((pci_channel_state_t)1)
#define pci_channel_io_frozen ((pci_channel_state_t)2)
#define pci_channel_io_perm_failure ((pci_channel_state_t)3)
#define PCI_ERS_RESULT_NONE 1
#define PCI_ERS_RESULT_CAN_RECOVER 2
#define PCI_ERS_RESULT_NEED_RESET 3
#define PCI_ERS_RESULT_DISCONNECT 4
#define PCI_ERS_RESULT_RECOVERED 5

enum pci_bus_speed
{
    PCI_SPEED_UNKNOWN = 0xff,
    PCIE_SPEED_2_5GT = 0x14,
    PCIE_SPEED_5_0GT = 0x15,
    PCIE_SPEED_8_0GT = 0x16,
    PCIE_SPEED_16_0GT = 0x17,
    PCIE_SPEED_32_0GT = 0x18,
    PCIE_SPEED_64_0GT = 0x19,
};

enum pcie_link_width
{
    PCIE_LNK_WIDTH_RESRV = 0x00,
    PCIE_LNK_X1 = 0x01,
    PCIE_LNK_X2 = 0x02,
    PCIE_LNK_X4 = 0x04,
    PCIE_LNK_X8 = 0x08,
    PCIE_LNK_X12 = 0x0c,
    PCIE_LNK_X16 = 0x10,
    PCIE_LNK_X32 = 0x20,
    PCIE_LNK_WIDTH_UNKNOWN = 0xff,
};

struct pci_device_id
{
    u32 vendor, device;
    u32 subvendor, subdevice;
    u32 class, class_mask;
    unsigned long driver_data;
};

struct pci_dev;

struct lc_pci_ops
{
    int (*read_config)(void *ctx, int where, int size, u32 *val);
    int (*write_config)(void *ctx, int where, int size, u32 val);
    void *(*map_rom)(void *ctx, size_t *size);
    void (*unmap_rom)(void *ctx, void *rom);
};

struct pci_bus
{
    unsigned char number;
    int domain_nr;
    struct pci_dev *self;
    struct pci_bus *parent;
    enum pci_bus_speed max_bus_speed;
};

struct pci_dev
{
    struct device dev;
    struct pci_bus *bus;
    struct pci_bus lc_bus;
    unsigned int devfn;
    unsigned short vendor;
    unsigned short device;
    unsigned short subsystem_vendor;
    unsigned short subsystem_device;
    unsigned int class;
    u8 revision;
    u8 hdr_type;
    u8 pcie_cap;
    u8 msix_cap;
    unsigned int irq;
    resource_size_t rom;
    size_t romlen;
    pci_power_t current_state;
    bool msi_enabled;
    bool msix_enabled;
    bool no_64bit_msi;
    bool is_busmaster;
    bool no_d3cold;
    bool run_wake;
    bool skip_bus_pm;
    struct resource resource[DEVICE_COUNT_RESOURCE];
    const struct lc_pci_ops *lc_ops;
    void *lc_ops_ctx;
    unsigned int lc_irq_count;
    bool lc_enabled;
};

struct pci_error_handlers
{
    pci_ers_result_t (*error_detected)(struct pci_dev *dev, unsigned int state);
    pci_ers_result_t (*mmio_enabled)(struct pci_dev *dev);
    pci_ers_result_t (*slot_reset)(struct pci_dev *dev);
    void (*resume)(struct pci_dev *dev);
    void (*reset_prepare)(struct pci_dev *dev);
    void (*reset_done)(struct pci_dev *dev);
};

struct attribute_group;
struct pci_driver
{
    const char *name;
    const struct pci_device_id *id_table;
    int (*probe)(struct pci_dev *dev, const struct pci_device_id *id);
    void (*remove)(struct pci_dev *dev);
    void (*shutdown)(struct pci_dev *dev);
    const struct pci_error_handlers *err_handler;
    const struct attribute_group **dev_groups;
    struct device_driver driver;
};

#define to_pci_dev(n) container_of(n, struct pci_dev, dev)

static inline void *pci_get_drvdata(struct pci_dev *pdev) { return dev_get_drvdata(&pdev->dev); }
static inline void pci_set_drvdata(struct pci_dev *pdev, void *data) { dev_set_drvdata(&pdev->dev, data); }

static inline resource_size_t pci_resource_start(const struct pci_dev *dev, int bar)
{
    if (!dev || bar < 0 || bar >= DEVICE_COUNT_RESOURCE)
        return 0;
    return dev->resource[bar].start;
}

static inline resource_size_t pci_resource_end(const struct pci_dev *dev, int bar)
{
    if (!dev || bar < 0 || bar >= DEVICE_COUNT_RESOURCE)
        return 0;
    return dev->resource[bar].end;
}

static inline resource_size_t pci_resource_len(const struct pci_dev *dev, int bar)
{
    if (!dev || bar < 0 || bar >= DEVICE_COUNT_RESOURCE)
        return 0;
    if (dev->resource[bar].start == 0 && dev->resource[bar].end == 0)
        return 0;
    if (dev->resource[bar].end < dev->resource[bar].start)
        return 0;
    return dev->resource[bar].end - dev->resource[bar].start + 1;
}

static inline unsigned long pci_resource_flags(const struct pci_dev *dev, int bar)
{
    if (!dev || bar < 0 || bar >= DEVICE_COUNT_RESOURCE)
        return 0;
    return dev->resource[bar].flags;
}

static inline int pci_domain_nr(struct pci_bus *bus) { return bus ? bus->domain_nr : 0; }
static inline bool pci_is_pcie(struct pci_dev *dev) { return dev && dev->pcie_cap != 0; }
static inline struct pci_dev *pci_upstream_bridge(struct pci_dev *dev) { (void)dev; return NULL; }
static inline struct pci_dev *pci_dev_get(struct pci_dev *dev) { return dev; }
static inline void pci_dev_put(struct pci_dev *dev) { (void)dev; }
static inline struct pci_dev *pci_get_class(unsigned int class, struct pci_dev *from)
{
    (void)class;
    (void)from;
    return NULL;
}
static inline struct pci_dev *pci_get_domain_bus_and_slot(int domain, unsigned int bus, unsigned int devfn)
{
    (void)domain;
    (void)bus;
    (void)devfn;
    return NULL;
}

void lc_pci_dev_init(struct pci_dev *pdev, const char *name, const struct lc_pci_ops *ops, void *ops_ctx);
int pci_read_config_byte(const struct pci_dev *dev, int where, u8 *val);
int pci_read_config_word(const struct pci_dev *dev, int where, u16 *val);
int pci_read_config_dword(const struct pci_dev *dev, int where, u32 *val);
int pci_write_config_byte(const struct pci_dev *dev, int where, u8 val);
int pci_write_config_word(const struct pci_dev *dev, int where, u16 val);
int pci_write_config_dword(const struct pci_dev *dev, int where, u32 val);
u8 pci_find_capability(struct pci_dev *dev, int cap);
int pci_find_ext_capability(struct pci_dev *dev, int cap);
int pcie_capability_read_word(struct pci_dev *dev, int pos, u16 *val);
int pcie_capability_read_dword(struct pci_dev *dev, int pos, u32 *val);
int pcie_capability_write_word(struct pci_dev *dev, int pos, u16 val);
int pcie_capability_write_dword(struct pci_dev *dev, int pos, u32 val);
int pci_enable_device(struct pci_dev *dev);
void pci_disable_device(struct pci_dev *dev);
void pci_set_master(struct pci_dev *dev);
void pci_clear_master(struct pci_dev *dev);
int pci_enable_msi(struct pci_dev *dev);
void pci_disable_msi(struct pci_dev *dev);
int pci_alloc_irq_vectors(struct pci_dev *dev, unsigned int min_vecs, unsigned int max_vecs, unsigned int flags);
void pci_free_irq_vectors(struct pci_dev *dev);
int pci_irq_vector(struct pci_dev *dev, unsigned int nr);
void __iomem *pci_iomap(struct pci_dev *dev, int bar, unsigned long maxlen);
void __iomem *pci_iomap_wc(struct pci_dev *dev, int bar, unsigned long maxlen);
void pci_iounmap(struct pci_dev *dev, void __iomem *addr);
void __iomem *pci_map_rom(struct pci_dev *pdev, size_t *size);
void pci_unmap_rom(struct pci_dev *pdev, void __iomem *rom);
int pci_save_state(struct pci_dev *dev);
void pci_restore_state(struct pci_dev *dev);
struct pci_saved_state { int dummy; };
static inline struct pci_saved_state *pci_store_saved_state(struct pci_dev *dev) { (void)dev; return NULL; }
static inline int pci_load_saved_state(struct pci_dev *dev, struct pci_saved_state *state) { (void)dev; (void)state; return 0; }
static inline enum pci_bus_speed pcie_get_speed_cap(struct pci_dev *dev) { (void)dev; return PCIE_SPEED_16_0GT; }
static inline enum pcie_link_width pcie_get_width_cap(struct pci_dev *dev) { (void)dev; return PCIE_LNK_X16; }
int pci_set_power_state(struct pci_dev *dev, pci_power_t state);
int pci_enable_atomic_ops_to_root(struct pci_dev *dev, u32 cap_mask);
int pcie_bandwidth_available(struct pci_dev *dev, struct pci_dev **limiting_dev, enum pci_bus_speed *speed,
                             enum pcie_link_width *width);
int pci_resize_resource(struct pci_dev *dev, int resno, int size);
int pci_rebar_get_possible_sizes(struct pci_dev *pdev, int bar);
int pci_enable_sriov(struct pci_dev *dev, int nr_virtfn);
void pci_disable_sriov(struct pci_dev *dev);
static inline bool pci_is_thunderbolt_attached(struct pci_dev *pdev) { (void)pdev; return false; }
static inline bool pci_is_root_bus(struct pci_bus *pbus) { return !pbus || !pbus->parent; }
static inline u16 pci_dev_id(struct pci_dev *dev) { return (u16)(((u16)(dev->bus ? dev->bus->number : 0) << 8) | (dev->devfn & 0xff)); }
static inline bool pci_device_is_present(struct pci_dev *pdev) { return pdev != NULL; }
static inline const char *pci_name(const struct pci_dev *pdev) { return dev_name(&pdev->dev); }
static inline int pci_wake_from_d3(struct pci_dev *dev, bool enable) { (void)dev; (void)enable; return 0; }
static inline int pci_wait_for_pending_transaction(struct pci_dev *dev) { (void)dev; return 1; }
static inline bool pci_pr3_present(struct pci_dev *pdev) { (void)pdev; return false; }
static inline void pci_ignore_hotplug(struct pci_dev *dev) { (void)dev; }
#define PCI_POSSIBLE_ERROR(val) ((val) == (typeof(val))~0)
static inline struct pci_dev *pcie_find_root_port(struct pci_dev *dev) { (void)dev; return NULL; }
static inline bool pci_is_enabled(struct pci_dev *pdev) { return pdev && pdev->lc_enabled; }
static inline int pci_reset_function(struct pci_dev *dev) { (void)dev; return -EOPNOTSUPP; }
static inline int pci_rebar_bytes_to_size(u64 bytes)
{
    if (bytes < SZ_1M)
        return 0;
    return ilog2(bytes) - 20;
}
static inline void pci_release_resource(struct pci_dev *dev, int resno) { (void)dev; (void)resno; }
static inline void pci_assign_unassigned_bus_resources(struct pci_bus *bus) { (void)bus; }
#define pci_bus_for_each_resource(bus, res, i) for ((i) = 0, (res) = NULL; (i) < 0; ++(i))
int pci_register_driver(struct pci_driver *drv);
void pci_unregister_driver(struct pci_driver *drv);
struct pci_driver *lc_get_registered_pci_driver(void);
const struct pci_device_id *lc_pci_match_id(const struct pci_device_id *ids, const struct pci_dev *dev);
#define module_pci_driver(drv) \
    struct pci_driver *lc_module_pci_driver(void) { return &(drv); }
struct pci_driver *lc_module_pci_driver(void);
