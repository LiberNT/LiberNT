/*
 * PROJECT:     LiberNT DRM core library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DRM device lifetime, files, ioctl dispatch, managed resources and printing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <drm_compat.h>

struct drmm_resource
{
    struct list_head node;
    void (*action)(struct drm_device *dev, void *data);
    void *data;
};

struct lc_drm_mapping
{
    struct list_head node;
    struct drm_gem_object *obj;
    struct vm_area_struct vma;
};

static atomic_t lc_drm_inflight = ATOMIC_INIT(0);
static DECLARE_WAIT_QUEUE_HEAD(lc_drm_inflight_wq);
static atomic64_t lc_drm_client_id = ATOMIC64_INIT(0);

int drm_gem_close_ioctl(struct drm_device *dev, void *data, struct drm_file *file);
int drm_gem_flink_ioctl(struct drm_device *dev, void *data, struct drm_file *file);
int drm_gem_open_ioctl(struct drm_device *dev, void *data, struct drm_file *file);
void drm_gem_release(struct drm_device *dev, struct drm_file *file);

static void drm_dev_release(struct kref *kref)
{
    struct drm_device *dev = container_of(kref, struct drm_device, ref);

    for (;;)
    {
        struct drmm_resource *res = NULL;

        spin_lock(&dev->lc_managed_lock);
        if (!list_empty(&dev->lc_managed))
        {
            res = list_first_entry(&dev->lc_managed, struct drmm_resource, node);
            list_del(&res->node);
        }
        spin_unlock(&dev->lc_managed_lock);
        if (!res)
            break;
        if (res->action)
            res->action(dev, res->data);
        kfree(res);
    }

    if (dev->driver->release)
        dev->driver->release(dev);
    xa_destroy(&dev->lc_object_names);
    xa_destroy(&dev->lc_mmap_offsets);
    kfree(dev->lc_allocation);
}

void drm_dev_get(struct drm_device *dev)
{
    if (dev)
        kref_get(&dev->ref);
}

void drm_dev_put(struct drm_device *dev)
{
    if (dev)
        kref_put(&dev->ref, drm_dev_release);
}

static void drm_dev_put_action(void *data)
{
    drm_dev_put(data);
}

struct drm_device *__devm_drm_dev_alloc(struct device *parent, const struct drm_driver *driver, size_t size, size_t offset)
{
    struct drm_device *dev;
    void *container;
    int err;

    container = kzalloc(size, GFP_KERNEL);
    if (!container)
        return ERR_PTR(-ENOMEM);
    dev = (struct drm_device *)((u8 *)container + offset);
    kref_init(&dev->ref);
    dev->dev = parent;
    dev->driver = driver;
    dev->driver_features = driver ? driver->driver_features : 0;
    dev->unique = driver && driver->name ? driver->name : "drm";
    dev->lc_allocation = container;
    dev->lc_anon_inode.i_mapping = &dev->lc_anon_mapping;
    dev->anon_inode = &dev->lc_anon_inode;
    dev->lc_vma_manager.dev = dev;
    dev->vma_offset_manager = &dev->lc_vma_manager;
    INIT_LIST_HEAD(&dev->mode_config.connector_list);
    INIT_LIST_HEAD(&dev->mode_config.crtc_list);
    INIT_LIST_HEAD(&dev->mode_config.encoder_list);
    INIT_LIST_HEAD(&dev->mode_config.fb_list);
    mutex_init(&dev->mode_config.mutex);
    mutex_init(&dev->mode_config.connection_mutex);
    INIT_LIST_HEAD(&dev->lc_managed);
    spin_lock_init(&dev->lc_managed_lock);
    mutex_init(&dev->filelist_mutex);
    INIT_LIST_HEAD(&dev->filelist);
    mutex_init(&dev->object_name_lock);
    xa_init_flags(&dev->lc_object_names, XA_FLAGS_ALLOC1);
    xa_init_flags(&dev->lc_mmap_offsets, 0);
    dev->lc_next_mmap_page = 0x100000;

    err = devm_add_action_or_reset(parent, drm_dev_put_action, dev);
    if (err)
        return ERR_PTR(err);
    return (struct drm_device *)container;
}

int drm_dev_register(struct drm_device *dev, unsigned long flags)
{
    (void)flags;
    WRITE_ONCE(dev->registered, true);
    return 0;
}

void drm_dev_unregister(struct drm_device *dev)
{
    WRITE_ONCE(dev->registered, false);
}

bool drm_dev_enter(struct drm_device *dev, int *idx)
{
    *idx = 0;
    if (READ_ONCE(dev->unplugged))
        return false;
    atomic_inc(&lc_drm_inflight);
    smp_mb__after_atomic();
    if (READ_ONCE(dev->unplugged))
    {
        drm_dev_exit(0);
        return false;
    }
    return true;
}

void drm_dev_exit(int idx)
{
    (void)idx;
    if (atomic_dec_and_test(&lc_drm_inflight))
        wake_up_all(&lc_drm_inflight_wq);
}

void drm_dev_unplug(struct drm_device *dev)
{
    WRITE_ONCE(dev->unplugged, true);
    smp_mb();
    wait_event(lc_drm_inflight_wq, atomic_read(&lc_drm_inflight) == 0);
    drm_dev_unregister(dev);
}

void *drmm_kmalloc(struct drm_device *dev, size_t size, gfp_t gfp)
{
    struct drmm_resource *res = kmalloc(sizeof(*res) + size, gfp);

    if (!res)
        return NULL;
    res->action = NULL;
    res->data = res + 1;
    spin_lock(&dev->lc_managed_lock);
    list_add(&res->node, &dev->lc_managed);
    spin_unlock(&dev->lc_managed_lock);
    return res->data;
}

void drmm_kfree(struct drm_device *dev, void *data)
{
    struct drmm_resource *res, *found = NULL;

    if (!data)
        return;
    spin_lock(&dev->lc_managed_lock);
    list_for_each_entry(res, &dev->lc_managed, node)
    {
        if (!res->action && res->data == data)
        {
            list_del(&res->node);
            found = res;
            break;
        }
    }
    spin_unlock(&dev->lc_managed_lock);
    kfree(found);
}

int drmm_add_action(struct drm_device *dev, void (*action)(struct drm_device *, void *), void *data)
{
    struct drmm_resource *res = kzalloc(sizeof(*res), GFP_KERNEL);

    if (!res)
        return -ENOMEM;
    res->action = action;
    res->data = data;
    spin_lock(&dev->lc_managed_lock);
    list_add(&res->node, &dev->lc_managed);
    spin_unlock(&dev->lc_managed_lock);
    return 0;
}

int drmm_add_action_or_reset(struct drm_device *dev, void (*action)(struct drm_device *, void *), void *data)
{
    int err = drmm_add_action(dev, action, data);

    if (err)
        action(dev, data);
    return err;
}

static void drmm_mutex_release(struct drm_device *dev, void *data)
{
    (void)dev;
    mutex_destroy((struct mutex *)data);
}

int drmm_mutex_init(struct drm_device *dev, struct mutex *lock)
{
    mutex_init(lock);
    return drmm_add_action_or_reset(dev, drmm_mutex_release, lock);
}

struct drm_file *lc_drm_file_open(struct drm_device *dev)
{
    struct drm_file *file;
    int err;

    if (!drm_dev_enter(dev, &err))
        return ERR_PTR(-ENODEV);
    file = kzalloc(sizeof(*file), GFP_KERNEL);
    if (!file)
    {
        drm_dev_exit(0);
        return ERR_PTR(-ENOMEM);
    }
    file->dev = dev;
    file->minor = dev->render;
    file->client_id = (u64)atomic64_inc_return(&lc_drm_client_id);
    file->authenticated = true;
    file->lc_pid = (pid_t)lc_nt_current_pid();
    file->lc_process = lc_nt_ref_current_process();
    xa_init_flags(&file->object_idr, XA_FLAGS_ALLOC1);
    spin_lock_init(&file->table_lock);
    INIT_LIST_HEAD(&file->lhead);
    INIT_LIST_HEAD(&file->lc_mappings);
    mutex_init(&file->lc_mappings_lock);
    if (drm_core_check_feature(dev, DRIVER_SYNCOBJ))
        drm_syncobj_open(file);

    if (dev->driver->open)
    {
        err = dev->driver->open(dev, file);
        if (err)
        {
            if (drm_core_check_feature(dev, DRIVER_SYNCOBJ))
                drm_syncobj_release(file);
            xa_destroy(&file->object_idr);
            lc_nt_deref_process(file->lc_process);
            file->lc_process = NULL;
            kfree(file);
            drm_dev_exit(0);
            return ERR_PTR(err);
        }
    }

    drm_dev_get(dev);
    mutex_lock(&dev->filelist_mutex);
    list_add(&file->lhead, &dev->filelist);
    mutex_unlock(&dev->filelist_mutex);
    drm_dev_exit(0);
    return file;
}

static void lc_drm_unmap(struct drm_file *file, struct lc_drm_mapping *mapping)
{
    const struct vm_operations_struct *vm_ops = mapping->vma.vm_ops;

    lc_nt_unmap_user_pfns((void *)mapping->vma.vm_start,
                          mapping->vma.lc_cookie,
                          file ? file->lc_process : NULL);
    mapping->vma.lc_cookie = NULL;
    if (vm_ops && vm_ops->close)
        vm_ops->close(&mapping->vma);
    drm_gem_object_put(mapping->obj);
    kfree(mapping);
}

void lc_drm_file_close(struct drm_file *file)
{
    struct drm_device *dev = file->dev;

    mutex_lock(&dev->filelist_mutex);
    list_del(&file->lhead);
    mutex_unlock(&dev->filelist_mutex);

    mutex_lock(&file->lc_mappings_lock);
    while (!list_empty(&file->lc_mappings))
    {
        struct lc_drm_mapping *mapping = list_first_entry(&file->lc_mappings, struct lc_drm_mapping, node);

        list_del(&mapping->node);
        lc_drm_unmap(file, mapping);
    }
    mutex_unlock(&file->lc_mappings_lock);

    if (drm_core_check_feature(dev, DRIVER_SYNCOBJ))
        drm_syncobj_release(file);
    if (drm_core_check_feature(dev, DRIVER_GEM))
        drm_gem_release(dev, file);
    if (dev->driver->postclose)
        dev->driver->postclose(dev, file);
    xa_destroy(&file->object_idr);
    lc_nt_deref_process(file->lc_process);
    file->lc_process = NULL;
    kfree(file);
    drm_dev_put(dev);
}

static int lc_copy_string(char __user *dst, __kernel_size_t *len, const char *src)
{
    size_t full = src ? strlen(src) : 0;
    size_t copy = dst ? min((size_t)*len, full) : 0;

    *len = full;
    if (copy && copy_to_user(dst, src, copy))
        return -EFAULT;
    return 0;
}

static int drm_version_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
    struct drm_version *version = data;
    int err;

    (void)file;
    version->version_major = dev->driver->major;
    version->version_minor = dev->driver->minor;
    version->version_patchlevel = dev->driver->patchlevel;
    err = lc_copy_string(version->name, &version->name_len, dev->driver->name);
    if (!err)
        err = lc_copy_string(version->date, &version->date_len, dev->driver->date ? dev->driver->date : "0");
    if (!err)
        err = lc_copy_string(version->desc, &version->desc_len, dev->driver->desc);
    return err;
}

struct lc_drm_version32
{
    int version_major;
    int version_minor;
    int version_patchlevel;
    u32 name_len;
    u32 name;
    u32 date_len;
    u32 date;
    u32 desc_len;
    u32 desc;
};

_Static_assert(sizeof(struct lc_drm_version32) == 36, "32-bit drm_version ABI size");

static long lc_drm_version_ioctl32(struct drm_device *dev, struct drm_file *file,
                                   void __user *arg, unsigned int arg_size)
{
    struct lc_drm_version32 v32;
    struct drm_version v64;
    long ret;
    int idx;

    if (!arg || arg_size < sizeof(v32))
        return -EINVAL;
    if (copy_from_user(&v32, arg, sizeof(v32)))
        return -EFAULT;

    memset(&v64, 0, sizeof(v64));
    v64.name_len = v32.name_len;
    v64.name = (char __user *)(uintptr_t)v32.name;
    v64.date_len = v32.date_len;
    v64.date = (char __user *)(uintptr_t)v32.date;
    v64.desc_len = v32.desc_len;
    v64.desc = (char __user *)(uintptr_t)v32.desc;

    if (!drm_dev_enter(dev, &idx))
        return -ENODEV;
    ret = drm_version_ioctl(dev, &v64, file);
    drm_dev_exit(idx);
    if (ret)
        return ret;

    v32.version_major = v64.version_major;
    v32.version_minor = v64.version_minor;
    v32.version_patchlevel = v64.version_patchlevel;
    v32.name_len = v64.name_len > 0xFFFFFFFFULL ? 0xFFFFFFFFU : (u32)v64.name_len;
    v32.date_len = v64.date_len > 0xFFFFFFFFULL ? 0xFFFFFFFFU : (u32)v64.date_len;
    v32.desc_len = v64.desc_len > 0xFFFFFFFFULL ? 0xFFFFFFFFU : (u32)v64.desc_len;
    if (copy_to_user(arg, &v32, sizeof(v32)))
        return -EFAULT;
    return 0;
}

static int drm_getcap_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
    struct drm_get_cap *req = data;

    (void)file;
    req->value = 0;
    switch (req->capability)
    {
        case DRM_CAP_TIMESTAMP_MONOTONIC:
            req->value = 1;
            return 0;
        case DRM_CAP_PRIME:
            return 0;
        case DRM_CAP_SYNCOBJ:
            req->value = drm_core_check_feature(dev, DRIVER_SYNCOBJ);
            return 0;
        case DRM_CAP_SYNCOBJ_TIMELINE:
            req->value = drm_core_check_feature(dev, DRIVER_SYNCOBJ_TIMELINE);
            return 0;
        default:
            return -EINVAL;
    }
}

static int drm_unsupported_ioctl(struct drm_device *dev, void *data, struct drm_file *file)
{
    (void)dev;
    (void)data;
    (void)file;
    return -EOPNOTSUPP;
}

#define LC_DRM_CORE_IOCTL(ioctl, fn) [DRM_IOCTL_NR(DRM_IOCTL_##ioctl)] = { .cmd = DRM_IOCTL_##ioctl, .func = fn, .name = #ioctl }

static const struct drm_ioctl_desc lc_drm_core_ioctls[DRM_COMMAND_BASE + 0x100] = {
    LC_DRM_CORE_IOCTL(VERSION, drm_version_ioctl),
    LC_DRM_CORE_IOCTL(GEM_CLOSE, drm_gem_close_ioctl),
    LC_DRM_CORE_IOCTL(GEM_FLINK, drm_gem_flink_ioctl),
    LC_DRM_CORE_IOCTL(GEM_OPEN, drm_gem_open_ioctl),
    LC_DRM_CORE_IOCTL(GET_CAP, drm_getcap_ioctl),
    LC_DRM_CORE_IOCTL(PRIME_HANDLE_TO_FD, drm_unsupported_ioctl),
    LC_DRM_CORE_IOCTL(PRIME_FD_TO_HANDLE, drm_unsupported_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_CREATE, drm_syncobj_create_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_DESTROY, drm_syncobj_destroy_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_HANDLE_TO_FD, drm_syncobj_handle_to_fd_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_FD_TO_HANDLE, drm_syncobj_fd_to_handle_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_WAIT, drm_syncobj_wait_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_RESET, drm_syncobj_reset_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_SIGNAL, drm_syncobj_signal_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_TIMELINE_WAIT, drm_syncobj_timeline_wait_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_QUERY, drm_syncobj_query_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_TRANSFER, drm_syncobj_transfer_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_TIMELINE_SIGNAL, drm_syncobj_timeline_signal_ioctl),
    LC_DRM_CORE_IOCTL(SYNCOBJ_EVENTFD, drm_syncobj_eventfd_ioctl),
};

static const struct drm_ioctl_desc *lc_drm_lookup_ioctl(struct drm_device *dev, unsigned int cmd)
{
    unsigned int nr = DRM_IOCTL_NR(cmd);

    if (nr >= DRM_COMMAND_BASE && nr < DRM_COMMAND_END)
    {
        unsigned int index = nr - DRM_COMMAND_BASE;

        if (dev && dev->driver && dev->driver->ioctls && dev->driver->num_ioctls > 0 &&
            index < (unsigned int)dev->driver->num_ioctls)
            return &dev->driver->ioctls[index];
        return NULL;
    }
    if (nr < ARRAY_SIZE(lc_drm_core_ioctls))
        return &lc_drm_core_ioctls[nr];
    return NULL;
}

long lc_drm_ioctl(struct drm_file *file, unsigned int cmd, void __user *arg, unsigned int arg_size)
{
    struct drm_device *dev = file ? file->dev : NULL;
    const struct drm_ioctl_desc *desc;
    unsigned int in_size, out_size, drv_size, ksize;
    u8 stack_data[128];
    u8 *kdata;
    long ret;
    int idx;

    if (!file || !dev)
        return -EINVAL;
    if (DRM_IOCTL_TYPE(cmd) != DRM_IOCTL_BASE)
        return -ENOTTY;
    desc = lc_drm_lookup_ioctl(dev, cmd);
    if (!desc || !desc->func)
        return -EINVAL;

    if (DRM_IOCTL_NR(cmd) == DRM_IOCTL_NR(DRM_IOCTL_VERSION))
    {
        unsigned int req_size = _IOC_SIZE(cmd);
        if ((cmd & (IOC_IN | IOC_OUT)) != (IOC_IN | IOC_OUT))
            return -EINVAL;
        if (req_size == sizeof(struct lc_drm_version32))
            return lc_drm_version_ioctl32(dev, file, arg, arg_size);
        if (req_size != sizeof(struct drm_version))
            return -EINVAL;
    }

    drv_size = _IOC_SIZE(desc->cmd);
    out_size = in_size = _IOC_SIZE(cmd);
    if ((cmd & desc->cmd & IOC_IN) == 0)
        in_size = 0;
    if ((cmd & desc->cmd & IOC_OUT) == 0)
        out_size = 0;
    if (in_size > arg_size || out_size > arg_size)
        return -EINVAL;
    ksize = max(max(in_size, out_size), drv_size);

    kdata = ksize <= sizeof(stack_data) ? stack_data : kmalloc(ksize, GFP_KERNEL);
    if (!kdata)
        return -ENOMEM;
    if (in_size && copy_from_user(kdata, arg, in_size))
    {
        ret = -EFAULT;
        goto out;
    }
    if (ksize > in_size)
        memset(kdata + in_size, 0, ksize - in_size);

    if (!drm_dev_enter(dev, &idx))
    {
        ret = -ENODEV;
        goto out;
    }
    ret = desc->func(dev, kdata, file);
    drm_dev_exit(idx);

    if (out_size && copy_to_user(arg, kdata, out_size))
        ret = -EFAULT;
out:
    if (kdata != stack_data)
        kfree(kdata);
    return ret;
}

long lc_drm_ioctl_kernel(struct drm_file *file, unsigned int cmd, void *data)
{
    struct drm_device *dev = file ? file->dev : NULL;
    const struct drm_ioctl_desc *desc;
    long ret;
    int idx;

    if (!file || !dev)
        return -EINVAL;
    if (DRM_IOCTL_TYPE(cmd) != DRM_IOCTL_BASE)
        return -ENOTTY;
    desc = lc_drm_lookup_ioctl(dev, cmd);
    if (!desc || !desc->func || _IOC_SIZE(desc->cmd) != _IOC_SIZE(cmd))
        return -EINVAL;
    if (_IOC_SIZE(desc->cmd) != 0 && !data)
        return -EINVAL;
    if (!drm_dev_enter(dev, &idx))
        return -ENODEV;
    ret = desc->func(dev, data, file);
    drm_dev_exit(idx);
    return ret;
}

static bool lc_drm_file_owns(struct drm_file *file, struct drm_gem_object *obj)
{
    unsigned long index;
    void *entry;

    xa_for_each(&file->object_idr, index, entry)
    {
        if (entry == obj)
            return true;
    }
    return false;
}

int lc_drm_mmap(struct drm_file *file, u64 offset, u64 size, u64 *user_address)
{
    struct drm_device *dev = file ? file->dev : NULL;
    struct lc_drm_mapping *mapping;
    struct drm_gem_object *obj;
    int err;

    if (user_address)
        *user_address = 0;
    if (!file || !dev || !user_address || !size || (offset | size) & ~PAGE_MASK)
        return -EINVAL;
    if (file->lc_pid != (pid_t)lc_nt_current_pid())
        return -EACCES;

    xa_lock(&dev->lc_mmap_offsets);
    obj = xa_load(&dev->lc_mmap_offsets, (unsigned long)(offset >> PAGE_SHIFT));
    if (obj)
        drm_gem_object_get(obj);
    xa_unlock(&dev->lc_mmap_offsets);
    if (!obj)
        return -EINVAL;
    if (size > obj->size || !lc_drm_file_owns(file, obj) || !obj->funcs->mmap)
    {
        drm_gem_object_put(obj);
        return -EACCES;
    }

    mapping = kzalloc(sizeof(*mapping), GFP_KERNEL);
    if (!mapping)
    {
        drm_gem_object_put(obj);
        return -ENOMEM;
    }
    mapping->obj = obj;
    mapping->vma.vm_end = size;
    mapping->vma.vm_pgoff = offset >> PAGE_SHIFT;
    mapping->vma.vm_flags = VM_READ | VM_WRITE | VM_SHARED;
    mapping->vma.vm_private_data = obj;
    err = obj->funcs->mmap(obj, &mapping->vma);
    if (err)
    {
        kfree(mapping);
        drm_gem_object_put(obj);
        return err;
    }

    mutex_lock(&file->lc_mappings_lock);
    list_add(&mapping->node, &file->lc_mappings);
    mutex_unlock(&file->lc_mappings_lock);
    *user_address = mapping->vma.vm_start;
    return 0;
}

int lc_drm_munmap(struct drm_file *file, u64 user_address)
{
    struct lc_drm_mapping *mapping, *found = NULL;

    if (!file)
        return -EINVAL;
    mutex_lock(&file->lc_mappings_lock);
    list_for_each_entry(mapping, &file->lc_mappings, node)
    {
        if (mapping->vma.vm_start == user_address)
        {
            list_del(&mapping->node);
            found = mapping;
            break;
        }
    }
    mutex_unlock(&file->lc_mappings_lock);
    if (!found)
        return -EINVAL;
    lc_drm_unmap(file, found);
    return 0;
}

int lc_drm_printk(const char *level, const struct drm_device *drm, const char *fmt, ...)
{
    char format[320];
    va_list args;
    int r;

    lc_scnprintf(format, sizeof(format), "%s[drm] %s: %s", level, drm && drm->driver ? drm->driver->name : "drm", fmt);
    va_start(args, fmt);
    r = lc_vprintk(format, args);
    va_end(args);
    return r;
}

void drm_printf(struct drm_printer *p, const char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    if (p && p->printfn)
        p->printfn(p, fmt, args);
    va_end(args);
}

static void lc_drm_printer_log(struct drm_printer *p, const char *fmt, va_list args)
{
    char buffer[512];

    lc_vscnprintf(buffer, sizeof(buffer), fmt, args);
    lc_printk(KERN_INFO "%s%s", p->prefix ? p->prefix : "", buffer);
}

struct drm_printer drm_info_printer(struct device *dev)
{
    struct drm_printer p = { lc_drm_printer_log, dev, NULL };

    return p;
}

struct drm_printer drm_err_printer(struct drm_device *drm, const char *prefix)
{
    struct drm_printer p = { lc_drm_printer_log, drm, prefix };

    return p;
}

static void lc_drm_printer_noop(struct drm_printer *p, const char *fmt, va_list args)
{
    (void)p;
    (void)fmt;
    (void)args;
}

struct drm_printer drm_dbg_printer(struct drm_device *drm, unsigned int category, const char *prefix)
{
    struct drm_printer p = { lc_drm_printer_noop, drm, prefix };

    (void)category;
    return p;
}

void drm_mm_print(const struct drm_mm *mm, struct drm_printer *p)
{
    if (!mm || !p)
        return;
    drm_printf(p, "drm_mm: start=0x%llx size=0x%llx\n",
               (unsigned long long)mm->start, (unsigned long long)mm->size);
}

int drm_vma_offset_add(struct drm_vma_offset_manager *mgr, struct drm_vma_offset_node *node, unsigned long pages)
{
    struct drm_gem_object *obj;

    (void)mgr;
    if (!node)
        return -EINVAL;
    obj = container_of(node, struct drm_gem_object, vma_node);
    if (!obj->dev)
        return -EINVAL;
    if (!obj->size && pages)
        obj->size = (size_t)pages << PAGE_SHIFT;
    return drm_gem_create_mmap_offset(obj);
}

void drm_vma_offset_remove(struct drm_vma_offset_manager *mgr, struct drm_vma_offset_node *node)
{
    struct drm_gem_object *obj;

    (void)mgr;
    if (!node)
        return;
    obj = container_of(node, struct drm_gem_object, vma_node);
    if (!obj->dev)
        return;
    drm_gem_free_mmap_offset(obj);
}
