/*
 * PROJECT:     LiberNT Linux kernel compatibility library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Linux allocators, pages, mappings, scatter lists, user copies and strings
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <linux_compat.h>

#define LC_KMALLOC_HEADER 16

struct lc_vmap_record
{
    struct list_head node;
    void *address;
    void *cookie;
};

static u64 lc_page_limit = ~0ULL;
static DEFINE_SPINLOCK(lc_vmap_lock);
static LIST_HEAD(lc_vmap_records);

struct cpuinfo_x86 boot_cpu_data = {
    .x86 = 6,
    .x86_vendor = X86_VENDOR_AMD,
    .x86_clflush_size = 64,
};

void lc_set_page_allocation_limit(u64 highest_address)
{
    lc_page_limit = highest_address;
}

u64 lc_get_page_allocation_limit(void)
{
    return lc_page_limit;
}

void *lc_kmalloc(size_t size, gfp_t flags)
{
    u8 *block;

    if (size > SIZE_MAX - LC_KMALLOC_HEADER)
        return NULL;
    block = lc_nt_alloc(size + LC_KMALLOC_HEADER, (flags & __GFP_ZERO) != 0);
    if (!block)
        return NULL;
    *(size_t *)block = size;
    return block + LC_KMALLOC_HEADER;
}

void lc_kfree(const void *ptr)
{
    if (ZERO_OR_NULL_PTR(ptr) || IS_ERR(ptr))
        return;
    lc_nt_free((u8 *)ptr - LC_KMALLOC_HEADER);
}

size_t lc_ksize(const void *ptr)
{
    if (ZERO_OR_NULL_PTR(ptr))
        return 0;
    return *(const size_t *)((const u8 *)ptr - LC_KMALLOC_HEADER);
}

void *lc_krealloc(const void *ptr, size_t size, gfp_t flags)
{
    size_t old_size;
    void *block;

    if (!size)
    {
        lc_kfree(ptr);
        return ZERO_SIZE_PTR;
    }
    if (!ptr || ptr == ZERO_SIZE_PTR)
        return lc_kmalloc(size, flags);
    old_size = lc_ksize(ptr);
    if (old_size >= size)
        return (void *)ptr;
    block = lc_kmalloc(size, flags & ~__GFP_ZERO);
    if (!block)
        return NULL;
    memcpy(block, ptr, old_size);
    if (flags & __GFP_ZERO)
        memset((u8 *)block + old_size, 0, size - old_size);
    lc_kfree(ptr);
    return block;
}

void *lc_kmemdup(const void *src, size_t len, gfp_t gfp)
{
    void *p = lc_kmalloc(len, gfp);

    if (p)
        memcpy(p, src, len);
    return p;
}

char *lc_kstrdup(const char *s, gfp_t gfp)
{
    if (!s)
        return NULL;
    return lc_kmemdup(s, strlen(s) + 1, gfp);
}

int lc_vsnprintf(char *buf, size_t size, const char *fmt, va_list args)
{
    char *scratch;
    size_t scratch_size;
    va_list copy;
    int r;

    va_copy(copy, args);
    r = lc_nt_vsnprintf(buf, size, fmt, copy);
    va_end(copy);
    if (r >= 0 && (size_t)r < size)
        return r;
    if (size)
        buf[size - 1] = 0;

    for (scratch_size = size < 256 ? 512 : size * 2; scratch_size <= 1024 * 1024; scratch_size *= 2)
    {
        scratch = lc_nt_alloc(scratch_size, 0);
        if (!scratch)
            break;
        va_copy(copy, args);
        r = lc_nt_vsnprintf(scratch, scratch_size, fmt, copy);
        va_end(copy);
        lc_nt_free(scratch);
        if (r >= 0 && (size_t)r < scratch_size)
            return r;
    }
    return (int)(size ? size - 1 : 0);
}

int lc_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list args;
    int r;

    va_start(args, fmt);
    r = lc_vsnprintf(buf, size, fmt, args);
    va_end(args);
    return r;
}

int lc_vscnprintf(char *buf, size_t size, const char *fmt, va_list args)
{
    int r;

    if (!size)
        return 0;
    r = lc_vsnprintf(buf, size, fmt, args);
    return (size_t)r < size ? r : (int)(size - 1);
}

int lc_scnprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list args;
    int r;

    va_start(args, fmt);
    r = lc_vscnprintf(buf, size, fmt, args);
    va_end(args);
    return r;
}

char *lc_kvasprintf(gfp_t gfp, const char *fmt, va_list args)
{
    va_list copy;
    char *buf;
    int len;

    va_copy(copy, args);
    len = lc_vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    buf = lc_kmalloc((size_t)len + 1, gfp);
    if (!buf)
        return NULL;
    lc_vsnprintf(buf, (size_t)len + 1, fmt, args);
    return buf;
}

char *lc_kasprintf(gfp_t gfp, const char *fmt, ...)
{
    va_list args;
    char *buf;

    va_start(args, fmt);
    buf = lc_kvasprintf(gfp, fmt, args);
    va_end(args);
    return buf;
}

int lc_kstrtou64(const char *s, unsigned int base, u64 *res)
{
    u64 value = 0;
    bool any = false;

    if (base == 0)
    {
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        {
            base = 16;
            s += 2;
        }
        else if (s[0] == '0' && s[1])
        {
            base = 8;
            s++;
        }
        else
        {
            base = 10;
        }
    }
    else if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
    {
        s += 2;
    }

    for (; *s && *s != '\n'; ++s)
    {
        unsigned int digit;

        if (*s >= '0' && *s <= '9')
            digit = (unsigned int)(*s - '0');
        else if (*s >= 'a' && *s <= 'z')
            digit = (unsigned int)(*s - 'a') + 10;
        else if (*s >= 'A' && *s <= 'Z')
            digit = (unsigned int)(*s - 'A') + 10;
        else
            return -EINVAL;
        if (digit >= base)
            return -EINVAL;
        if (__builtin_mul_overflow(value, base, &value) || __builtin_add_overflow(value, digit, &value))
            return -ERANGE;
        any = true;
    }
    if (*s == '\n' && s[1])
        return -EINVAL;
    if (!any)
        return -EINVAL;
    *res = value;
    return 0;
}

int lc_kstrtol(const char *s, unsigned int base, long *res)
{
    bool neg = false;
    u64 v = 0;
    int r;

    if (!s || !res)
        return -EINVAL;
    *res = 0;
    if (*s == '-')
    {
        neg = true;
        s++;
    }
    else if (*s == '+')
    {
        s++;
    }
    r = lc_kstrtou64(s, base, &v);
    if (r)
        return r;
    if (neg)
    {
        if (v > (u64)LONG_MAX + 1ULL)
            return -ERANGE;
        *res = -(long)v;
    }
    else
    {
        if (v > (u64)LONG_MAX)
            return -ERANGE;
        *res = (long)v;
    }
    return 0;
}

int lc_strncasecmp(const char *s1, const char *s2, size_t n)
{
    while (n--)
    {
        unsigned char c1 = (unsigned char)*s1++;
        unsigned char c2 = (unsigned char)*s2++;
        if (c1 >= 'A' && c1 <= 'Z')
            c1 = (unsigned char)(c1 - 'A' + 'a');
        if (c2 >= 'A' && c2 <= 'Z')
            c2 = (unsigned char)(c2 - 'A' + 'a');
        if (c1 != c2)
            return (int)c1 - (int)c2;
        if (!c1)
            break;
    }
    return 0;
}

static void lc_generic_swap(void *a, void *b, size_t size)
{
    u8 *pa = a, *pb = b;
    while (size--)
    {
        u8 t = *pa;
        *pa++ = *pb;
        *pb++ = t;
    }
}

void lc_sort(void *base, size_t num, size_t size, int (*cmp_func)(const void *, const void *),
             void (*swap_func)(void *, void *, int))
{
    u8 *arr = base;
    size_t i, j;

    if (!base || num < 2 || !size || !cmp_func)
        return;
    for (i = 1; i < num; ++i)
    {
        for (j = i; j > 0; --j)
        {
            u8 *a = arr + (j - 1) * size;
            u8 *b = arr + j * size;
            if (cmp_func(a, b) <= 0)
                break;
            if (swap_func)
                swap_func(a, b, (int)size);
            else
                lc_generic_swap(a, b, size);
        }
    }
}

int lc_sscanf(const char *buf, const char *fmt, ...)
{
    (void)buf;
    (void)fmt;
    return 0;
}

char *lc_strsep(char **s, const char *ct)
{
    char *start = *s, *p;

    if (!start)
        return NULL;
    for (p = start; *p; ++p)
    {
        if (strchr(ct, *p))
        {
            *p = 0;
            *s = p + 1;
            return start;
        }
    }
    *s = NULL;
    return start;
}

struct kmem_cache *lc_kmem_cache_create(const char *name, size_t size)
{
    struct kmem_cache *cache = kzalloc(sizeof(*cache), GFP_KERNEL);

    if (!cache)
        return NULL;
    cache->name = name;
    cache->size = size;
    return cache;
}

void lc_kmem_cache_destroy(struct kmem_cache *cache)
{
    kfree(cache);
}

struct page *lc_alloc_pages(gfp_t gfp, unsigned int order)
{
    size_t count;
    u64 limit = lc_page_limit;
    struct page *pages;
    u64 *pfns;
    void *allocation;
    size_t i;
#if defined(_M_LOONGARCH64)
    /* LoongArch64 (3A6000/7A2000) has hardware-coherent DMA (CCDMA) and MiArchSetFrameCache
     * does not flush pre-zeroed MAT_CC lines when switching a frame to MAT_WUC; keep system
     * RAM pages MAT_CC so CPU writes and snooped PCIe DMA stay coherent without cache aliasing. */
    const int page_cache = LC_NT_CACHE_CACHED;
#else
    const int page_cache = LC_NT_CACHE_WRITECOMBINED;
#endif

    if (order > MAX_PAGE_ORDER)
        return NULL;
    count = (size_t)1 << order;
    if ((gfp & __GFP_DMA32) && limit > 0xffffffffULL)
        limit = 0xffffffffULL;

    pages = kcalloc(count, sizeof(*pages), GFP_KERNEL);
    pfns = kcalloc(count, sizeof(*pfns), GFP_KERNEL);
    if (!pages || !pfns)
        goto fail;
    allocation = order == 0
        ? lc_nt_alloc_pages(count << PAGE_SHIFT, limit, page_cache, pfns, count)
        : lc_nt_alloc_contiguous_pages(count << PAGE_SHIFT, limit, page_cache, pfns, count);
    if (!allocation)
        goto fail;
    if (gfp & __GFP_ZERO)
    {
        void *cookie = NULL;
        void *va = lc_nt_map_pfns(pfns, count, page_cache, 0, &cookie);

        if (!va)
        {
            lc_nt_free_pages(allocation);
            goto fail;
        }
        memset(va, 0, count << PAGE_SHIFT);
        lc_nt_unmap_pfns(va, cookie);
    }
    for (i = 0; i < count; ++i)
    {
        pages[i].pfn = pfns[i];
        pages[i].allocation = i == 0 ? allocation : NULL;
        INIT_LIST_HEAD(&pages[i].lru);
        pages[i].order = i == 0 ? order : 0;
        pages[i].cache = page_cache;
    }
    kfree(pfns);
    return pages;

fail:
    kfree(pfns);
    kfree(pages);
    return NULL;
}

void lc_free_pages(struct page *page, unsigned int order)
{
    size_t count, i;

    if (!page)
        return;
    if (order > MAX_PAGE_ORDER)
        order = page->order;
    count = (size_t)1 << order;
    for (i = 0; i < count; ++i)
    {
        if (page[i].kva)
        {
            lc_nt_unmap_pfns(page[i].kva, page[i].map_cookie);
            page[i].kva = NULL;
            page[i].map_cookie = NULL;
        }
    }
    lc_nt_free_pages(page->allocation);
    kfree(page);
}

void *lc_page_address(struct page *page)
{
    if (!page)
        return NULL;
    if (!page->kva)
        page->kva = lc_nt_map_pfns(&page->pfn, 1, page->cache, 0, &page->map_cookie);
    return page->kva;
}

int lc_set_pages_cache(struct page *page, int numpages, int cache)
{
    int i;

    if (!page || numpages < 0)
        return -EINVAL;
    for (i = 0; i < numpages; ++i)
    {
        if (page[i].cache != cache && page[i].kva)
        {
            lc_nt_unmap_pfns(page[i].kva, page[i].map_cookie);
            page[i].kva = NULL;
            page[i].map_cookie = NULL;
        }
        page[i].cache = cache;
    }
    return 0;
}

int lc_set_pages_array_cache(struct page **pages, int addrinarray, int cache)
{
    int i;

    if (!pages || addrinarray < 0)
        return -EINVAL;
    for (i = 0; i < addrinarray; ++i)
    {
        if (!pages[i])
            continue;
        if (pages[i]->cache != cache && pages[i]->kva)
        {
            lc_nt_unmap_pfns(pages[i]->kva, pages[i]->map_cookie);
            pages[i]->kva = NULL;
            pages[i]->map_cookie = NULL;
        }
        pages[i]->cache = cache;
    }
    return 0;
}

unsigned long lc_totalram_pages(void)
{
    return (unsigned long)lc_nt_total_ram_pages();
}

void lc_si_meminfo(struct sysinfo *val)
{
    unsigned long pages;

    if (!val)
        return;
    memset(val, 0, sizeof(*val));
    pages = lc_totalram_pages();
    val->totalram = pages;
    val->freeram = pages / 2;
    val->mem_unit = PAGE_SIZE;
}

void *lc_vmap(struct page **pages, unsigned int count, unsigned long flags, pgprot_t prot)
{
    struct lc_vmap_record *record;
    u64 *pfns;
    unsigned int i;

    (void)flags;
    record = kzalloc(sizeof(*record), GFP_KERNEL);
    pfns = kcalloc(count, sizeof(*pfns), GFP_KERNEL);
    if (!record || !pfns)
    {
        kfree(pfns);
        kfree(record);
        return NULL;
    }
    for (i = 0; i < count; ++i)
        pfns[i] = pages[i]->pfn;
    record->address = lc_nt_map_pfns(pfns, count, prot.cache, 0, &record->cookie);
    kfree(pfns);
    if (!record->address)
    {
        kfree(record);
        return NULL;
    }
    spin_lock(&lc_vmap_lock);
    list_add(&record->node, &lc_vmap_records);
    spin_unlock(&lc_vmap_lock);
    return record->address;
}

void *lc_vmap_pfns(const u64 *pfns, unsigned int count, int cache)
{
    struct lc_vmap_record *record = kzalloc(sizeof(*record), GFP_KERNEL);

    if (!record)
        return NULL;
    record->address = lc_nt_map_pfns(pfns, count, cache, 0, &record->cookie);
    if (!record->address)
    {
        kfree(record);
        return NULL;
    }
    spin_lock(&lc_vmap_lock);
    list_add(&record->node, &lc_vmap_records);
    spin_unlock(&lc_vmap_lock);
    return record->address;
}

void lc_vunmap(const void *addr)
{
    struct lc_vmap_record *record, *found = NULL;

    if (!addr)
        return;
    spin_lock(&lc_vmap_lock);
    list_for_each_entry(record, &lc_vmap_records, node)
    {
        if (record->address == addr)
        {
            list_del(&record->node);
            found = record;
            break;
        }
    }
    spin_unlock(&lc_vmap_lock);
    if (WARN_ON(!found))
        return;
    lc_nt_unmap_pfns(found->address, found->cookie);
    kfree(found);
}

int lc_sg_alloc_table(struct sg_table *table, unsigned int nents, gfp_t gfp)
{
    table->sgl = kcalloc(nents ? nents : 1, sizeof(*table->sgl), gfp);
    if (!table->sgl)
        return -ENOMEM;
    if (nents)
        table->sgl[nents - 1].last = true;
    table->nents = nents;
    table->orig_nents = nents;
    return 0;
}

void lc_sg_free_table(struct sg_table *table)
{
    kfree(table->sgl);
    table->sgl = NULL;
    table->nents = 0;
    table->orig_nents = 0;
}

void *lc_dma_alloc_attrs(struct device *dev, size_t size, dma_addr_t *dma_handle, gfp_t flag, unsigned long attrs)
{
    u64 limit = lc_page_limit;
    uint64_t phys = 0;
    int cache = (attrs & DMA_ATTR_WRITE_COMBINE) ? LC_NT_CACHE_WRITECOMBINED : LC_NT_CACHE_CACHED;
    void *va;

    if (dma_handle)
        *dma_handle = 0;
    if (!size)
        return NULL;
    if (dev && dev->coherent_dma_mask && dev->coherent_dma_mask < limit)
        limit = dev->coherent_dma_mask;
    if ((flag & __GFP_DMA32) && limit > 0xffffffffULL)
        limit = 0xffffffffULL;

    va = lc_nt_alloc_coherent(size, limit, cache, &phys);
    if (!va)
        return NULL;
    if (dma_handle)
        *dma_handle = (dma_addr_t)phys;
    return va;
}

void lc_dma_free_attrs(struct device *dev, size_t size, void *cpu_addr, dma_addr_t dma_handle, unsigned long attrs)
{
    int cache = (attrs & DMA_ATTR_WRITE_COMBINE) ? LC_NT_CACHE_WRITECOMBINED : LC_NT_CACHE_CACHED;

    (void)dev;
    (void)dma_handle;
    if (!cpu_addr)
        return;
    lc_nt_free_coherent(cpu_addr, size, cache);
}

dma_addr_t lc_dma_map_single(struct device *dev, void *ptr, size_t size, enum dma_data_direction dir)
{
    uint64_t phys;

    (void)dev;
    (void)size;
    (void)dir;
    if (!ptr)
        return DMA_MAPPING_ERROR;
    phys = lc_nt_virt_to_phys(ptr);
    return phys ? (dma_addr_t)phys : DMA_MAPPING_ERROR;
}

dma_addr_t lc_dma_map_page(struct device *dev, struct page *page, size_t offset, size_t size, enum dma_data_direction dir)
{
    (void)dev;
    (void)size;
    (void)dir;
    if (!page)
        return DMA_MAPPING_ERROR;
    return page_to_phys(page) + offset;
}

int lc_dma_map_sgtable(struct device *dev, struct sg_table *sgt, enum dma_data_direction dir, unsigned long attrs)
{
    struct scatterlist *sg;
    unsigned int i;

    (void)dev;
    (void)dir;
    (void)attrs;
    if (!sgt)
        return -EINVAL;
    for_each_sgtable_sg(sgt, sg, i)
    {
        sg->dma_address = sg_phys(sg);
        sg->dma_length = sg->length;
    }
    sgt->nents = sgt->orig_nents;
    return 0;
}

int lc_dma_map_sg(struct device *dev, struct scatterlist *sg, int nents, enum dma_data_direction dir)
{
    struct scatterlist *s;
    int i;

    (void)dev;
    (void)dir;
    if (!sg || nents <= 0)
        return 0;
    for_each_sg(sg, s, (unsigned int)nents, i)
    {
        s->dma_address = sg_phys(s);
        s->dma_length = s->length;
    }
    return nents;
}

int lc_dma_set_mask(struct device *dev, u64 mask)
{
    if (!dev)
        return -EINVAL;
    dev->lc_dma_mask = mask;
    dev->dma_mask = &dev->lc_dma_mask;
    dev->coherent_dma_mask = mask;
    return 0;
}

u64 lc_dma_get_mask(struct device *dev)
{
    if (!dev)
        return DMA_BIT_MASK(32);
    if (dev->dma_mask && *dev->dma_mask)
        return *dev->dma_mask;
    if (dev->coherent_dma_mask)
        return dev->coherent_dma_mask;
    return DMA_BIT_MASK(32);
}

bool lc_dma_addressing_limited(struct device *dev)
{
    return lc_dma_get_mask(dev) < DMA_BIT_MASK(64);
}

unsigned long lc_copy_from_user(void *to, const void __user *from, unsigned long n)
{
    return lc_nt_copy_from_user(to, from, n) ? n : 0;
}

unsigned long lc_copy_to_user(void __user *to, const void *from, unsigned long n)
{
    return lc_nt_copy_to_user(to, from, n) ? n : 0;
}

unsigned long lc_clear_user(void __user *to, unsigned long n)
{
    return lc_nt_clear_user(to, n) ? n : 0;
}

int lc_copy_struct_from_user(void *dst, size_t ksize, const void __user *src, size_t usize)
{
    size_t size = min(ksize, usize);

    if (usize < ksize)
    {
        memset((u8 *)dst + size, 0, ksize - size);
    }
    else if (usize > ksize)
    {
        u8 chunk[64];
        size_t offset = ksize;

        while (offset < usize)
        {
            size_t len = min(sizeof(chunk), usize - offset);

            if (lc_nt_copy_from_user(chunk, (const u8 __user *)src + offset, len))
                return -EFAULT;
            if (!mem_is_zero(chunk, len))
                return -E2BIG;
            offset += len;
        }
    }
    if (lc_nt_copy_from_user(dst, src, size))
        return -EFAULT;
    return 0;
}

void *lc_memdup_user(const void __user *src, size_t len)
{
    void *p = kmalloc(len, GFP_KERNEL);

    if (!p)
        return ERR_PTR(-ENOMEM);
    if (lc_nt_copy_from_user(p, src, len))
    {
        kfree(p);
        return ERR_PTR(-EFAULT);
    }
    return p;
}
