/*
 * PROJECT:     LiberNT Linux kernel compatibility library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Linux PCI device, config space, capability walk and BAR mapping helpers
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <linux_compat.h>

#define LC_PCI_MAX_CAPS 48
#define LC_PCI_MAX_EXT_CAPS 96

void lc_pci_dev_init(struct pci_dev *pdev, const char *name, const struct lc_pci_ops *ops, void *ops_ctx)
{
    u32 class_rev = 0;

    if (!pdev)
        return;

    memset(pdev, 0, sizeof(*pdev));
    lc_device_initialize(&pdev->dev, name ? name : "pci");
    pdev->bus = &pdev->lc_bus;
    pdev->lc_ops = ops;
    pdev->lc_ops_ctx = ops_ctx;
    pdev->current_state = PCI_D0;
    pm_runtime_set_active(&pdev->dev);
    pdev->dev.lc_dma_mask = DMA_BIT_MASK(64);
    pdev->dev.dma_mask = &pdev->dev.lc_dma_mask;
    pdev->dev.coherent_dma_mask = DMA_BIT_MASK(64);

    if (ops && ops->read_config)
    {
        pci_read_config_word(pdev, PCI_VENDOR_ID, &pdev->vendor);
        pci_read_config_word(pdev, PCI_DEVICE_ID, &pdev->device);
        pci_read_config_word(pdev, PCI_SUBSYSTEM_VENDOR_ID, &pdev->subsystem_vendor);
        pci_read_config_word(pdev, PCI_SUBSYSTEM_ID, &pdev->subsystem_device);
        pci_read_config_byte(pdev, PCI_HEADER_TYPE, &pdev->hdr_type);
        if (!pci_read_config_dword(pdev, PCI_CLASS_REVISION, &class_rev))
        {
            pdev->revision = (u8)(class_rev & 0xff);
            pdev->class = class_rev >> 8;
        }
        pdev->pcie_cap = pci_find_capability(pdev, PCI_CAP_ID_EXP);
        if (pdev->pcie_cap)
        {
            u32 lnkcap = 0;

            if (!pcie_capability_read_dword(pdev, PCI_EXP_LNKCAP, &lnkcap))
            {
                switch (lnkcap & PCI_EXP_LNKCAP_SLS)
                {
                    case 1: pdev->lc_bus.max_bus_speed = PCIE_SPEED_2_5GT; break;
                    case 2: pdev->lc_bus.max_bus_speed = PCIE_SPEED_5_0GT; break;
                    case 3: pdev->lc_bus.max_bus_speed = PCIE_SPEED_8_0GT; break;
                    case 4: pdev->lc_bus.max_bus_speed = PCIE_SPEED_16_0GT; break;
                    case 5: pdev->lc_bus.max_bus_speed = PCIE_SPEED_32_0GT; break;
                    default: break;
                }
            }
        }
    }
}

int pci_read_config_byte(const struct pci_dev *dev, int where, u8 *val)
{
    u32 raw = 0;
    int err;

    if (!val)
        return -EINVAL;
    *val = 0;
    if (!dev || !dev->lc_ops || !dev->lc_ops->read_config || where < 0 || where > 0xfff)
        return -EINVAL;
    err = dev->lc_ops->read_config(dev->lc_ops_ctx, where, 1, &raw);
    if (err)
        return err;
    *val = (u8)(raw & 0xffU);
    return 0;
}

int pci_read_config_word(const struct pci_dev *dev, int where, u16 *val)
{
    u32 raw = 0;
    int err;

    if (!val)
        return -EINVAL;
    *val = 0;
    if (!dev || !dev->lc_ops || !dev->lc_ops->read_config || where < 0 || where > 0xffe || (where & 1))
        return -EINVAL;
    err = dev->lc_ops->read_config(dev->lc_ops_ctx, where, 2, &raw);
    if (err)
        return err;
    *val = (u16)(raw & 0xffffU);
    return 0;
}

int pci_read_config_dword(const struct pci_dev *dev, int where, u32 *val)
{
    u32 raw = 0;
    int err;

    if (!val)
        return -EINVAL;
    *val = 0;
    if (!dev || !dev->lc_ops || !dev->lc_ops->read_config || where < 0 || where > 0xffc || (where & 3))
        return -EINVAL;
    err = dev->lc_ops->read_config(dev->lc_ops_ctx, where, 4, &raw);
    if (err)
        return err;
    *val = raw;
    return 0;
}

int pci_write_config_byte(const struct pci_dev *dev, int where, u8 val)
{
    if (!dev || !dev->lc_ops || !dev->lc_ops->write_config || where < 0 || where > 0xfff)
        return -EINVAL;
    return dev->lc_ops->write_config(dev->lc_ops_ctx, where, 1, val);
}

int pci_write_config_word(const struct pci_dev *dev, int where, u16 val)
{
    if (!dev || !dev->lc_ops || !dev->lc_ops->write_config || where < 0 || where > 0xffe || (where & 1))
        return -EINVAL;
    return dev->lc_ops->write_config(dev->lc_ops_ctx, where, 2, val);
}

int pci_write_config_dword(const struct pci_dev *dev, int where, u32 val)
{
    if (!dev || !dev->lc_ops || !dev->lc_ops->write_config || where < 0 || where > 0xffc || (where & 3))
        return -EINVAL;
    return dev->lc_ops->write_config(dev->lc_ops_ctx, where, 4, val);
}

u8 pci_find_capability(struct pci_dev *dev, int cap)
{
    u16 status = 0;
    u8 pos = 0;
    int ttl = LC_PCI_MAX_CAPS;

    if (!dev || pci_read_config_word(dev, PCI_STATUS, &status) || !(status & PCI_STATUS_CAP_LIST))
        return 0;
    if (pci_read_config_byte(dev, PCI_CAPABILITY_LIST, &pos))
        return 0;

    pos &= 0xfc;
    while (pos >= 0x40 && ttl-- > 0)
    {
        u8 id = 0, next = 0;

        if (pci_read_config_byte(dev, pos + PCI_CAP_LIST_ID, &id) ||
            pci_read_config_byte(dev, pos + PCI_CAP_LIST_NEXT, &next))
        {
            return 0;
        }
        if (id == 0xff)
            return 0;
        if (id == (u8)cap)
            return pos;
        next &= 0xfc;
        if (next == pos)
            return 0;
        pos = next;
    }
    return 0;
}

int pci_find_ext_capability(struct pci_dev *dev, int cap)
{
    u32 header = 0;
    int pos = 0x100;
    int ttl = LC_PCI_MAX_EXT_CAPS;

    if (!dev || !dev->pcie_cap)
        return 0;
    while (pos >= 0x100 && pos <= 0xffc && ttl-- > 0)
    {
        int next;

        if (pci_read_config_dword(dev, pos, &header) || header == 0 || header == 0xffffffffU)
            return 0;
        if ((int)PCI_EXT_CAP_ID(header) == cap)
            return pos;
        next = (int)PCI_EXT_CAP_NEXT(header);
        if (next < 0x100 || next == pos)
            return 0;
        pos = next;
    }
    return 0;
}

int pcie_capability_read_word(struct pci_dev *dev, int pos, u16 *val)
{
    if (!val)
        return -EINVAL;
    *val = 0;
    if (!dev || !dev->pcie_cap || pos < 0 || pos > 0x3e || (pos & 1))
        return -EINVAL;
    return pci_read_config_word(dev, dev->pcie_cap + pos, val);
}

int pcie_capability_read_dword(struct pci_dev *dev, int pos, u32 *val)
{
    if (!val)
        return -EINVAL;
    *val = 0;
    if (!dev || !dev->pcie_cap || pos < 0 || pos > 0x3c || (pos & 3))
        return -EINVAL;
    return pci_read_config_dword(dev, dev->pcie_cap + pos, val);
}

int pcie_capability_write_word(struct pci_dev *dev, int pos, u16 val)
{
    if (!dev || !dev->pcie_cap || pos < 0 || pos > 0x3e || (pos & 1))
        return -EINVAL;
    return pci_write_config_word(dev, dev->pcie_cap + pos, val);
}

int pcie_capability_write_dword(struct pci_dev *dev, int pos, u32 val)
{
    if (!dev || !dev->pcie_cap || pos < 0 || pos > 0x3c || (pos & 3))
        return -EINVAL;
    return pci_write_config_dword(dev, dev->pcie_cap + pos, val);
}

int pci_enable_device(struct pci_dev *dev)
{
    u16 cmd = 0;

    if (!dev)
        return -EINVAL;
    if (!pci_read_config_word(dev, PCI_COMMAND, &cmd))
    {
        u16 wanted = cmd | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER;
        if (wanted != cmd)
            (void)pci_write_config_word(dev, PCI_COMMAND, wanted);
    }
    dev->lc_enabled = true;
    return 0;
}

void pci_disable_device(struct pci_dev *dev)
{
    if (!dev)
        return;
    dev->lc_enabled = false;
}

void pci_set_master(struct pci_dev *dev)
{
    u16 cmd = 0;

    if (!dev)
        return;
    if (!pci_read_config_word(dev, PCI_COMMAND, &cmd) && !(cmd & PCI_COMMAND_MASTER))
        (void)pci_write_config_word(dev, PCI_COMMAND, (u16)(cmd | PCI_COMMAND_MASTER));
    dev->is_busmaster = true;
}

void pci_clear_master(struct pci_dev *dev)
{
    if (!dev)
        return;
    dev->is_busmaster = false;
}

int pci_enable_msi(struct pci_dev *dev)
{
    if (!dev || !dev->irq)
        return -EINVAL;
    dev->msi_enabled = true;
    dev->lc_irq_count = 1;
    return 0;
}

void pci_disable_msi(struct pci_dev *dev)
{
    if (!dev)
        return;
    dev->msi_enabled = false;
    dev->lc_irq_count = 0;
}

int pci_alloc_irq_vectors(struct pci_dev *dev, unsigned int min_vecs, unsigned int max_vecs, unsigned int flags)
{
    (void)max_vecs;
    if (!dev || !dev->irq || min_vecs > 1)
        return -ENOSPC;
    dev->msi_enabled = (flags & (PCI_IRQ_MSI | PCI_IRQ_MSIX)) != 0;
    dev->lc_irq_count = 1;
    return 1;
}

void pci_free_irq_vectors(struct pci_dev *dev)
{
    if (!dev)
        return;
    dev->msi_enabled = false;
    dev->msix_enabled = false;
    dev->lc_irq_count = 0;
}

int pci_irq_vector(struct pci_dev *dev, unsigned int nr)
{
    if (!dev || !dev->irq || nr != 0)
        return -EINVAL;
    return (int)dev->irq;
}

void __iomem *pci_iomap(struct pci_dev *dev, int bar, unsigned long maxlen)
{
    resource_size_t start = pci_resource_start(dev, bar);
    resource_size_t len = pci_resource_len(dev, bar);

    if (!start || !len)
        return NULL;
    if (maxlen && len > maxlen)
        len = maxlen;
    return lc_ioremap(start, (size_t)len);
}

void __iomem *pci_iomap_wc(struct pci_dev *dev, int bar, unsigned long maxlen)
{
    resource_size_t start = pci_resource_start(dev, bar);
    resource_size_t len = pci_resource_len(dev, bar);

    if (!start || !len)
        return NULL;
    if (maxlen && len > maxlen)
        len = maxlen;
    return lc_ioremap_wc(start, (size_t)len);
}

void pci_iounmap(struct pci_dev *dev, void __iomem *addr)
{
    (void)dev;
    lc_iounmap(addr);
}

void __iomem *pci_map_rom(struct pci_dev *pdev, size_t *size)
{
    if (size)
        *size = 0;
    if (!pdev || !pdev->lc_ops || !pdev->lc_ops->map_rom)
        return NULL;
    return pdev->lc_ops->map_rom(pdev->lc_ops_ctx, size);
}

void pci_unmap_rom(struct pci_dev *pdev, void __iomem *rom)
{
    if (!pdev || !rom || !pdev->lc_ops || !pdev->lc_ops->unmap_rom)
        return;
    pdev->lc_ops->unmap_rom(pdev->lc_ops_ctx, rom);
}

int pci_save_state(struct pci_dev *dev)
{
    (void)dev;
    return 0;
}

void pci_restore_state(struct pci_dev *dev)
{
    (void)dev;
}

int pci_set_power_state(struct pci_dev *dev, pci_power_t state)
{
    if (!dev)
        return -EINVAL;
    dev->current_state = state;
    return 0;
}

int pci_enable_atomic_ops_to_root(struct pci_dev *dev, u32 cap_mask)
{
    (void)dev;
    (void)cap_mask;
    return -EOPNOTSUPP;
}

int pcie_bandwidth_available(struct pci_dev *dev, struct pci_dev **limiting_dev, enum pci_bus_speed *speed,
                             enum pcie_link_width *width)
{
    u16 lnksta = 0;
    enum pci_bus_speed spd = PCIE_SPEED_8_0GT;
    enum pcie_link_width wid = PCIE_LNK_X16;

    if (limiting_dev)
        *limiting_dev = dev;
    if (dev && !pcie_capability_read_word(dev, PCI_EXP_LNKSTA, &lnksta))
    {
        switch (lnksta & PCI_EXP_LNKSTA_CLS)
        {
            case 1: spd = PCIE_SPEED_2_5GT; break;
            case 2: spd = PCIE_SPEED_5_0GT; break;
            case 3: spd = PCIE_SPEED_8_0GT; break;
            case 4: spd = PCIE_SPEED_16_0GT; break;
            case 5: spd = PCIE_SPEED_32_0GT; break;
            default: break;
        }
        wid = (enum pcie_link_width)((lnksta & PCI_EXP_LNKSTA_NLW) >> 4);
        if (!wid)
            wid = PCIE_LNK_X16;
    }
    if (speed)
        *speed = spd;
    if (width)
        *width = wid;
    return 0;
}

int pci_resize_resource(struct pci_dev *dev, int resno, int size)
{
    (void)dev;
    (void)resno;
    (void)size;
    return -EOPNOTSUPP;
}

int pci_rebar_get_possible_sizes(struct pci_dev *pdev, int bar)
{
    (void)pdev;
    (void)bar;
    return 0;
}

int pci_enable_sriov(struct pci_dev *dev, int nr_virtfn)
{
    (void)dev;
    (void)nr_virtfn;
    return -EOPNOTSUPP;
}

void pci_disable_sriov(struct pci_dev *dev)
{
    (void)dev;
}

static struct pci_driver *lc_registered_pci_driver;

int pci_register_driver(struct pci_driver *drv)
{
    lc_registered_pci_driver = drv;
    return 0;
}

void pci_unregister_driver(struct pci_driver *drv)
{
    if (lc_registered_pci_driver == drv)
        lc_registered_pci_driver = NULL;
}

struct pci_driver *lc_get_registered_pci_driver(void)
{
    return lc_registered_pci_driver;
}

const struct pci_device_id *lc_pci_match_id(const struct pci_device_id *ids, const struct pci_dev *dev)
{
    if (!ids || !dev)
        return NULL;
    for (; ids->vendor || ids->subvendor || ids->class_mask; ++ids)
    {
        if (ids->vendor != PCI_ANY_ID && ids->vendor != dev->vendor)
            continue;
        if (ids->device != PCI_ANY_ID && ids->device != dev->device)
            continue;
        if (ids->subvendor != PCI_ANY_ID && ids->subvendor != dev->subsystem_vendor)
            continue;
        if (ids->subdevice != PCI_ANY_ID && ids->subdevice != dev->subsystem_device)
            continue;
        if (((ids->class ^ dev->class) & ids->class_mask) != 0)
            continue;
        return ids;
    }
    return NULL;
}
