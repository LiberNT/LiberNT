/*
 * PROJECT:     LiberNT Linux kernel compatibility library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Linux memory allocation, pages, DMA mapping, MMIO and user copies over NT
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define __GFP_ZERO 0x100u
#define __GFP_NOWARN 0x200u
#define __GFP_RETRY_MAYFAIL 0x400u
#define __GFP_NORETRY 0x800u
#define __GFP_HIGHMEM 0x1000u
#define __GFP_DMA32 0x2000u
#define __GFP_COMP 0x4000u
#define __GFP_ACCOUNT 0x8000u
#define __GFP_NOFAIL 0x10000u
#define __GFP_MOVABLE 0x20000u
#define __GFP_IO 0x40000u
#define __GFP_FS 0x80000u
#define __GFP_DIRECT_RECLAIM 0x100000u
#define __GFP_KSWAPD_RECLAIM 0x200000u
#define __GFP_RECLAIM (__GFP_DIRECT_RECLAIM | __GFP_KSWAPD_RECLAIM)
#define __GFP_THISNODE 0x400000u
#define __GFP_NOMEMALLOC 0x800000u
#define GFP_KERNEL 0x1u
#define GFP_ATOMIC 0x2u
#define GFP_NOWAIT 0x4u
#define GFP_NOFS GFP_KERNEL
#define GFP_NOIO GFP_KERNEL
#define GFP_USER GFP_KERNEL
#define GFP_HIGHUSER GFP_KERNEL
#define GFP_HIGHUSER_MOVABLE (GFP_HIGHUSER | __GFP_MOVABLE)
#define GFP_TRANSHUGE_LIGHT (GFP_HIGHUSER_MOVABLE | __GFP_COMP | __GFP_NORETRY | __GFP_NOWARN)
#define GFP_DMA32 __GFP_DMA32
#define GFP_KERNEL_ACCOUNT GFP_KERNEL
#define MAX_PAGE_ORDER 10
#define MAX_ORDER (MAX_PAGE_ORDER + 1)
#define NR_PAGE_ORDERS (MAX_PAGE_ORDER + 1)
#define NUMA_NO_NODE (-1)

#define ZERO_SIZE_PTR ((void *)16)
#define ZERO_OR_NULL_PTR(x) ((uintptr_t)(x) <= (uintptr_t)ZERO_SIZE_PTR)
void *lc_kmalloc(size_t size, gfp_t flags);
void lc_set_page_allocation_limit(u64 highest_address);
u64 lc_get_page_allocation_limit(void);
void *lc_vmap_pfns(const u64 *pfns, unsigned int count, int cache);
void lc_kfree(const void *ptr);
size_t lc_ksize(const void *ptr);
void *lc_krealloc(const void *ptr, size_t size, gfp_t flags);
static inline void *kmalloc(size_t size, gfp_t flags) { return lc_kmalloc(size, flags); }
static inline void *kzalloc(size_t size, gfp_t flags) { return lc_kmalloc(size, flags | __GFP_ZERO); }
static inline void *kmalloc_array(size_t n, size_t size, gfp_t flags)
{
    size_t bytes;
    if (__builtin_mul_overflow(n, size, &bytes))
        return NULL;
    return lc_kmalloc(bytes, flags);
}
static inline void *kcalloc(size_t n, size_t size, gfp_t flags) { return kmalloc_array(n, size, flags | __GFP_ZERO); }
static inline void *krealloc(const void *p, size_t size, gfp_t flags) { return lc_krealloc(p, size, flags); }
static inline void *krealloc_array(void *p, size_t n, size_t size, gfp_t flags)
{
    size_t bytes;
    if (__builtin_mul_overflow(n, size, &bytes))
        return NULL;
    return lc_krealloc(p, bytes, flags);
}
static inline void kfree(const void *p) { lc_kfree(p); }
static inline void kfree_sensitive(const void *p) { lc_kfree(p); }
#define kvmalloc kmalloc
#define kvzalloc kzalloc
#define kvmalloc_array kmalloc_array
#define kvcalloc kcalloc
#define kvrealloc(p, size, flags) krealloc(p, size, flags)
#define kvfree kfree
#define vmalloc(size) kmalloc(size, GFP_KERNEL)
#define vzalloc(size) kzalloc(size, GFP_KERNEL)
#define vfree kfree
#define ksize lc_ksize
#define __lc_obj_gfp(...) __lc_obj_gfp_(__VA_ARGS__ __VA_OPT__(,) GFP_KERNEL)
#define __lc_obj_gfp_(gfp, ...) (gfp)
#define kmalloc_obj(v, ...) ((typeof(v) *)kmalloc(sizeof(v), __lc_obj_gfp(__VA_ARGS__)))
#define kzalloc_obj(v, ...) ((typeof(v) *)kzalloc(sizeof(v), __lc_obj_gfp(__VA_ARGS__)))
#define kmalloc_objs(v, n, ...) ((typeof(v) *)kmalloc_array(n, sizeof(v), __lc_obj_gfp(__VA_ARGS__)))
#define kzalloc_objs(v, n, ...) ((typeof(v) *)kcalloc(n, sizeof(v), __lc_obj_gfp(__VA_ARGS__)))
#define kvmalloc_objs(v, n, ...) ((typeof(v) *)kmalloc_array(n, sizeof(v), __lc_obj_gfp(__VA_ARGS__)))
#define kvzalloc_objs(v, n, ...) ((typeof(v) *)kcalloc(n, sizeof(v), __lc_obj_gfp(__VA_ARGS__)))
#define kzalloc_flex(v, member, n, ...) ((typeof(v) *)kzalloc(struct_size(&(v), member, n), __lc_obj_gfp(__VA_ARGS__)))
void *lc_kmemdup(const void *src, size_t len, gfp_t gfp);
char *lc_kstrdup(const char *s, gfp_t gfp);
char *lc_kasprintf(gfp_t gfp, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
char *lc_kvasprintf(gfp_t gfp, const char *fmt, va_list args);
#define kmemdup(s, l, g) lc_kmemdup(s, l, g)
#define kstrdup(s, g) lc_kstrdup(s, g)
#define kstrdup_const(s, g) lc_kstrdup(s, g)
#define kfree_const(p) kfree(p)
#define kasprintf(g, fmt, ...) lc_kasprintf(g, fmt, ##__VA_ARGS__)
#define kvasprintf(g, fmt, a) lc_kvasprintf(g, fmt, a)
#define kmemleak_alloc(p, s, m, g) do { } while (0)
#define kmemleak_free(p) do { } while (0)
#define kmemleak_ignore(p) do { } while (0)
#define kmemleak_update_trace(p) do { (void)(p); } while (0)
DEFINE_FREE(kfree, void *, if (_T) kfree(_T))
DEFINE_FREE(kvfree, void *, if (_T) kvfree(_T))

struct kmem_cache
{
    size_t size;
    const char *name;
};
struct kmem_cache *lc_kmem_cache_create(const char *name, size_t size);
void lc_kmem_cache_destroy(struct kmem_cache *cache);
#define KMEM_CACHE(s, flags) lc_kmem_cache_create(#s, sizeof(struct s))
#define kmem_cache_create(name, size, align, flags, ctor) lc_kmem_cache_create(name, size)
#define kmem_cache_destroy(c) lc_kmem_cache_destroy(c)
#define kmem_cache_alloc(c, g) kmalloc((c)->size, g)
#define kmem_cache_zalloc(c, g) kzalloc((c)->size, g)
#define kmem_cache_free(c, p) kfree(p)
#define SLAB_HWCACHE_ALIGN 0
#define SLAB_TYPESAFE_BY_RCU 0

struct address_space;
struct page
{
    u64 pfn;
    void *allocation;
    void *kva;
    void *map_cookie;
    struct list_head lru;
    struct address_space *mapping;
    uintptr_t private;
    unsigned int order;
    int cache;
};
#define page_private(page) ((page)->private)
#define set_page_private(page, v) ((page)->private = (v))
#define nth_page(page, n) ((page) + (n))
#define PageHighMem(page) ((void)(page), false)
#define PFN_PHYS(x) ((phys_addr_t)(x) << PAGE_SHIFT)
#define PHYS_PFN(x) ((unsigned long)((x) >> PAGE_SHIFT))
#define offset_in_page(p) ((unsigned long)(uintptr_t)(p) & ~PAGE_MASK)
typedef struct { int cache; } pgprot_t;
#define PAGE_KERNEL ((pgprot_t){ LC_NT_CACHE_CACHED })
#define PAGE_KERNEL_IO ((pgprot_t){ LC_NT_CACHE_UNCACHED })
static inline pgprot_t pgprot_writecombine(pgprot_t p) { (void)p; return (pgprot_t){ LC_NT_CACHE_WRITECOMBINED }; }
static inline pgprot_t pgprot_noncached(pgprot_t p) { (void)p; return (pgprot_t){ LC_NT_CACHE_UNCACHED }; }
static inline pgprot_t pgprot_decrypted(pgprot_t p) { return p; }
#define VM_MAP 0x4u
#define VM_IO 0x1u
#define VM_PFNMAP 0x2u
#define VM_DONTEXPAND 0x8u
#define VM_DONTDUMP 0x10u
#define VM_WRITE 0x20u
#define VM_READ 0x40u
#define VM_SHARED 0x80u
#define VM_MIXEDMAP 0x100u
#define VM_DONTCOPY 0x200u
#define VM_NORESERVE 0x400u
#define VM_MAYREAD 0x800u
#define VM_MAYWRITE 0x1000u
#define VM_EXEC 0x2000u
#define VM_ACCESS_FLAGS (VM_READ | VM_WRITE | VM_EXEC)
static inline unsigned long *bitmap_zalloc(unsigned int nbits, gfp_t flags)
{
    return kcalloc(BITS_TO_LONGS(nbits), sizeof(unsigned long), flags);
}
static inline void bitmap_free(const unsigned long *bitmap) { kfree(bitmap); }
static inline unsigned int num_possible_nodes(void) { return 1; }
static inline unsigned long untagged_addr(unsigned long addr) { return addr; }
static inline int arch_phys_wc_add(unsigned long base, unsigned long size) { (void)base; (void)size; return 0; }
static inline void arch_phys_wc_del(int handle) { (void)handle; }
struct page *lc_alloc_pages(gfp_t gfp, unsigned int order);
void lc_free_pages(struct page *page, unsigned int order);
#define alloc_page(g) lc_alloc_pages(g, 0)
#define alloc_pages(g, o) lc_alloc_pages(g, o)
#define alloc_pages_node(nid, g, o) ((void)(nid), lc_alloc_pages(g, o))
#define __free_page(p) lc_free_pages(p, 0)
#define __free_pages(p, o) lc_free_pages(p, o)
#define put_page(p) lc_free_pages(p, 0)
static inline phys_addr_t page_to_phys(const struct page *page) { return (phys_addr_t)page->pfn << PAGE_SHIFT; }
static inline unsigned long page_to_pfn(const struct page *page) { return (unsigned long)page->pfn; }
void *lc_vmap(struct page **pages, unsigned int count, unsigned long flags, pgprot_t prot);
void lc_vunmap(const void *addr);
void *lc_page_address(struct page *page);
#define vmap(p, c, f, prot) lc_vmap(p, c, f, prot)
#define vunmap(a) lc_vunmap(a)
#define page_address(p) lc_page_address(p)
#define page_to_virt(p) lc_page_address(p)
static inline void *kmap(struct page *page) { return lc_page_address(page); }
static inline void kunmap(struct page *page) { (void)page; }
static inline void *kmap_local_page(struct page *page) { return lc_page_address(page); }
static inline void *kmap_local_page_prot(struct page *page, pgprot_t prot)
{
    (void)prot;
    return lc_page_address(page);
}
static inline void kunmap_local(const void *addr) { (void)addr; }
static inline void *kmap_atomic(struct page *page) { return lc_page_address(page); }
static inline void kunmap_atomic(const void *addr) { (void)addr; }
static inline void clear_page(void *page) { memset(page, 0, PAGE_SIZE); }
static inline bool want_init_on_free(void) { return false; }
static inline bool is_vmalloc_addr(const void *x) { (void)x; return false; }
static inline struct page *vmalloc_to_page(const void *addr) { (void)addr; return NULL; }
static inline struct page *virt_to_page(const void *addr) { (void)addr; return NULL; }
static inline void set_page_dirty(struct page *page) { (void)page; }
static inline void mark_page_accessed(struct page *page) { (void)page; }
static inline void clear_highpage(struct page *page)
{
    void *kaddr = kmap_local_page(page);
    if (kaddr)
        memset(kaddr, 0, PAGE_SIZE);
    kunmap_local(kaddr);
}
static inline void copy_highpage(struct page *to, struct page *from)
{
    void *vfrom = kmap_local_page(from);
    void *vto = kmap_local_page(to);
    if (vfrom && vto)
        memcpy(vto, vfrom, PAGE_SIZE);
    kunmap_local(vto);
    kunmap_local(vfrom);
}
int lc_set_pages_cache(struct page *page, int numpages, int cache);
int lc_set_pages_array_cache(struct page **pages, int addrinarray, int cache);
static inline int set_pages_wb(struct page *page, int numpages) { return lc_set_pages_cache(page, numpages, LC_NT_CACHE_CACHED); }
static inline int set_pages_wc(struct page *page, int numpages) { return lc_set_pages_cache(page, numpages, LC_NT_CACHE_WRITECOMBINED); }
static inline int set_pages_uc(struct page *page, int numpages) { return lc_set_pages_cache(page, numpages, LC_NT_CACHE_UNCACHED); }
static inline int set_pages_array_wb(struct page **pages, int addrinarray) { return lc_set_pages_array_cache(pages, addrinarray, LC_NT_CACHE_CACHED); }
static inline int set_pages_array_wc(struct page **pages, int addrinarray) { return lc_set_pages_array_cache(pages, addrinarray, LC_NT_CACHE_WRITECOMBINED); }
static inline int set_pages_array_uc(struct page **pages, int addrinarray) { return lc_set_pages_array_cache(pages, addrinarray, LC_NT_CACHE_UNCACHED); }
static inline int set_memory_wb(unsigned long addr, int numpages) { (void)addr; (void)numpages; return 0; }
static inline int set_memory_wc(unsigned long addr, int numpages) { (void)addr; (void)numpages; return 0; }
static inline int set_memory_uc(unsigned long addr, int numpages) { (void)addr; (void)numpages; return 0; }

struct sysinfo
{
    unsigned long totalram;
    unsigned long freeram;
    unsigned long totalhigh;
    unsigned long freehigh;
    unsigned int mem_unit;
};
unsigned long lc_totalram_pages(void);
void lc_si_meminfo(struct sysinfo *val);
#define totalram_pages() lc_totalram_pages()
#define si_meminfo(v) lc_si_meminfo(v)

enum cc_attr
{
    CC_ATTR_MEM_ENCRYPT = 0,
    CC_ATTR_HOST_MEM_ENCRYPT = 1,
    CC_ATTR_GUEST_MEM_ENCRYPT = 2,
};
static inline bool cc_platform_has(enum cc_attr attr)
{
    (void)attr;
    return false;
}

#define SHRINK_STOP (~0UL)
#define SHRINK_EMPTY (~0UL - 1)
#define SHRINKER_NONSLAB 0
struct shrink_control
{
    gfp_t gfp_mask;
    unsigned long nr_to_scan;
    unsigned long nr_scanned;
    int nid;
};
struct shrinker
{
    unsigned long (*count_objects)(struct shrinker *, struct shrink_control *sc);
    unsigned long (*scan_objects)(struct shrinker *, struct shrink_control *sc);
    int seeks;
    void *private_data;
};
static inline struct shrinker *shrinker_alloc(unsigned int flags, const char *fmt, ...)
{
    (void)flags;
    (void)fmt;
    return kzalloc(sizeof(struct shrinker), GFP_KERNEL);
}
static inline void shrinker_register(struct shrinker *shrinker) { (void)shrinker; }
static inline void shrinker_free(struct shrinker *shrinker) { kfree(shrinker); }
static inline unsigned int memalloc_nofs_save(void) { return 0; }
static inline void memalloc_nofs_restore(unsigned int flags) { (void)flags; }
static inline unsigned int memalloc_noreclaim_save(void) { return 0; }
static inline void memalloc_noreclaim_restore(unsigned int flags) { (void)flags; }

struct scatterlist
{
    struct page *page;
    unsigned int offset;
    unsigned int length;
    dma_addr_t dma_address;
    unsigned int dma_length;
    bool last;
};
struct sg_table
{
    struct scatterlist *sgl;
    unsigned int nents;
    unsigned int orig_nents;
};
#define sg_dma_address(sg) ((sg)->dma_address)
#define sg_dma_len(sg) ((sg)->dma_length)
static inline struct page *sg_page(struct scatterlist *sg) { return sg->page; }
static inline struct scatterlist *sg_next(struct scatterlist *sg) { return sg->last ? NULL : sg + 1; }
static inline void sg_set_page(struct scatterlist *sg, struct page *page, unsigned int len, unsigned int offset)
{
    sg->page = page;
    sg->offset = offset;
    sg->length = len;
}
static inline phys_addr_t sg_phys(struct scatterlist *sg) { return page_to_phys(sg->page) + sg->offset; }
int lc_sg_alloc_table(struct sg_table *table, unsigned int nents, gfp_t gfp);
void lc_sg_free_table(struct sg_table *table);
static inline int sg_alloc_table_from_pages(struct sg_table *sgt, struct page **pages, unsigned int n_pages,
                                            unsigned int offset, unsigned long size, gfp_t gfp_mask)
{
    unsigned int i;
    int err;

    if (!sgt || !pages || !n_pages)
        return -EINVAL;
    err = lc_sg_alloc_table(sgt, n_pages, gfp_mask);
    if (err)
        return err;
    for (i = 0; i < n_pages; ++i)
    {
        unsigned int page_off = i == 0 ? offset : 0;
        unsigned int len = (unsigned int)min((unsigned long)(PAGE_SIZE - page_off), size);
        sg_set_page(&sgt->sgl[i], pages[i], len, page_off);
        size -= len;
    }
    return 0;
}
#define sg_alloc_table(t, n, g) lc_sg_alloc_table(t, n, g)
#define sg_free_table(t) lc_sg_free_table(t)
#define for_each_sg(sglist, sg, nr, i) for ((i) = 0, (sg) = (sglist); (i) < (nr); (i)++, (sg) = sg_next(sg))
#define for_each_sgtable_sg(sgt, sg, i) for_each_sg((sgt)->sgl, sg, (sgt)->orig_nents, i)
#define for_each_sgtable_dma_sg(sgt, sg, i) for_each_sg((sgt)->sgl, sg, (sgt)->nents, i)
struct sg_dma_page_iter
{
    struct scatterlist *sg;
    unsigned int sg_index;
    unsigned int nents;
    unsigned long page_offset;
};
static inline bool lc_sg_dma_page_iter_next(struct sg_dma_page_iter *it)
{
    while (it->sg)
    {
        unsigned long pages = (it->sg->dma_length + PAGE_SIZE - 1) >> PAGE_SHIFT;
        if (it->page_offset + 1 < pages)
        {
            it->page_offset++;
            return true;
        }
        if (++it->sg_index >= it->nents)
        {
            it->sg = NULL;
            return false;
        }
        it->sg = sg_next(it->sg);
        it->page_offset = 0;
        if (it->sg && it->sg->dma_length)
            return true;
    }
    return false;
}
static inline bool lc_sg_dma_page_iter_start(struct sg_dma_page_iter *it, struct sg_table *sgt, unsigned long pgoffset)
{
    it->sg = sgt->nents ? sgt->sgl : NULL;
    it->sg_index = 0;
    it->nents = sgt->nents;
    it->page_offset = 0;
    while (it->sg)
    {
        unsigned long pages = (it->sg->dma_length + PAGE_SIZE - 1) >> PAGE_SHIFT;
        if (pgoffset < pages)
        {
            it->page_offset = pgoffset;
            return true;
        }
        pgoffset -= pages;
        if (++it->sg_index >= it->nents)
            break;
        it->sg = sg_next(it->sg);
    }
    it->sg = NULL;
    return false;
}
#define for_each_sgtable_dma_page(sgt, dma_iter, pgoffset) \
    for (bool __lc_more = lc_sg_dma_page_iter_start(dma_iter, sgt, pgoffset); __lc_more; \
         __lc_more = lc_sg_dma_page_iter_next(dma_iter))
static inline dma_addr_t sg_page_iter_dma_address(struct sg_dma_page_iter *it)
{
    return it->sg->dma_address + ((dma_addr_t)it->page_offset << PAGE_SHIFT);
}

enum dma_data_direction
{
    DMA_BIDIRECTIONAL = 0,
    DMA_TO_DEVICE = 1,
    DMA_FROM_DEVICE = 2,
    DMA_NONE = 3,
};
#define DMA_BIT_MASK(n) (((n) == 64) ? ~0ULL : ((1ULL << (n)) - 1))
#define DMA_ATTR_WRITE_COMBINE (1UL << 2)
#define DMA_ATTR_NO_KERNEL_MAPPING (1UL << 4)
#define DMA_ATTR_SKIP_CPU_SYNC (1UL << 5)
#define DMA_ATTR_FORCE_CONTIGUOUS (1UL << 6)
#define DMA_ATTR_NO_WARN (1UL << 7)
#define DMA_MAPPING_ERROR (~(dma_addr_t)0)
struct device;
void *lc_dma_alloc_attrs(struct device *dev, size_t size, dma_addr_t *dma_handle, gfp_t flag, unsigned long attrs);
void lc_dma_free_attrs(struct device *dev, size_t size, void *cpu_addr, dma_addr_t dma_handle, unsigned long attrs);
dma_addr_t lc_dma_map_single(struct device *dev, void *ptr, size_t size, enum dma_data_direction dir);
dma_addr_t lc_dma_map_page(struct device *dev, struct page *page, size_t offset, size_t size, enum dma_data_direction dir);
int lc_dma_map_sgtable(struct device *dev, struct sg_table *sgt, enum dma_data_direction dir, unsigned long attrs);
int lc_dma_map_sg(struct device *dev, struct scatterlist *sg, int nents, enum dma_data_direction dir);
#define dma_alloc_attrs(d, s, h, g, a) lc_dma_alloc_attrs(d, s, h, g, a)
#define dma_free_attrs(d, s, c, h, a) lc_dma_free_attrs(d, s, c, h, a)
#define dma_alloc_coherent(d, s, h, g) lc_dma_alloc_attrs(d, s, h, g, 0)
#define dma_free_coherent(d, s, c, h) lc_dma_free_attrs(d, s, c, h, 0)
#define dma_map_single(d, p, s, dir) lc_dma_map_single(d, p, s, dir)
#define dma_unmap_single(d, a, s, dir) do { (void)(d); (void)(a); (void)(s); (void)(dir); } while (0)
#define dma_map_page(d, p, o, s, dir) lc_dma_map_page(d, p, o, s, dir)
#define dma_unmap_page(d, a, s, dir) do { (void)(d); (void)(a); (void)(s); (void)(dir); } while (0)
#define dma_map_resource(d, phys, s, dir, attrs) ((void)(d), (void)(s), (void)(dir), (void)(attrs), (dma_addr_t)(phys))
#define dma_unmap_resource(d, a, s, dir, attrs) do { (void)(d); (void)(a); (void)(s); (void)(dir); (void)(attrs); } while (0)
#define dma_mapping_error(d, a) ((void)(d), (a) == DMA_MAPPING_ERROR)
#define dma_map_sgtable(d, sgt, dir, attrs) lc_dma_map_sgtable(d, sgt, dir, attrs)
#define dma_unmap_sgtable(d, sgt, dir, attrs) do { (void)(d); (void)(sgt); (void)(dir); (void)(attrs); } while (0)
#define dma_map_sg(d, sg, n, dir) lc_dma_map_sg(d, sg, n, dir)
#define dma_unmap_sg(d, sg, n, dir) do { (void)(d); (void)(sg); (void)(n); (void)(dir); } while (0)
#define dma_sync_sgtable_for_cpu(d, sgt, dir) do { (void)(d); (void)(sgt); } while (0)
#define dma_sync_sgtable_for_device(d, sgt, dir) do { (void)(d); (void)(sgt); } while (0)
#define dma_sync_single_for_device(d, a, s, dir) do { (void)(d); (void)(a); } while (0)
#define dma_sync_single_for_cpu(d, a, s, dir) do { (void)(d); (void)(a); } while (0)
int lc_dma_set_mask(struct device *dev, u64 mask);
u64 lc_dma_get_mask(struct device *dev);
bool lc_dma_addressing_limited(struct device *dev);
#define dma_set_mask(d, m) lc_dma_set_mask(d, m)
#define dma_set_mask_and_coherent(d, m) lc_dma_set_mask(d, m)
#define dma_set_coherent_mask(d, m) lc_dma_set_mask(d, m)
#define dma_get_mask(d) lc_dma_get_mask(d)
#define dma_addressing_limited(d) lc_dma_addressing_limited(d)
#define dma_set_max_seg_size(d, s) do { (void)(d); (void)(s); } while (0)
#define dma_set_seg_boundary(d, m) ((void)(d), (void)(m), 0)

struct iosys_map
{
    union
    {
        void __iomem *vaddr_iomem;
        void *vaddr;
    };
    bool is_iomem;
};
#define IOSYS_MAP_INIT_VADDR(v) { { .vaddr = (v) }, .is_iomem = false }
#define IOSYS_MAP_INIT_VADDR_IOMEM(v) { { .vaddr_iomem = (v) }, .is_iomem = true }
static inline void iosys_map_set_vaddr(struct iosys_map *m, void *v) { m->vaddr = v; m->is_iomem = false; }
static inline void iosys_map_set_vaddr_iomem(struct iosys_map *m, void __iomem *v) { m->vaddr_iomem = v; m->is_iomem = true; }
static inline bool iosys_map_is_null(const struct iosys_map *m) { return !m->vaddr; }
static inline bool iosys_map_is_set(const struct iosys_map *m) { return m->vaddr != NULL; }
static inline void iosys_map_clear(struct iosys_map *m) { m->vaddr = NULL; m->is_iomem = false; }
static inline void iosys_map_incr(struct iosys_map *m, size_t incr)
{
    if (m->is_iomem)
        m->vaddr_iomem = (u8 __iomem *)m->vaddr_iomem + incr;
    else
        m->vaddr = (u8 *)m->vaddr + incr;
}
static inline void iosys_map_memcpy_to(struct iosys_map *dst, size_t dst_offset, const void *src, size_t len)
{
    if (dst->is_iomem)
        memcpy((u8 *)dst->vaddr_iomem + dst_offset, src, len);
    else
        memcpy((u8 *)dst->vaddr + dst_offset, src, len);
}
static inline void iosys_map_memcpy_from(void *dst, const struct iosys_map *src, size_t src_offset, size_t len)
{
    if (src->is_iomem)
        memcpy(dst, (const u8 *)src->vaddr_iomem + src_offset, len);
    else
        memcpy(dst, (const u8 *)src->vaddr + src_offset, len);
}
static inline void iosys_map_memset(struct iosys_map *dst, size_t offset, int value, size_t len)
{
    if (dst->is_iomem)
        memset((u8 *)dst->vaddr_iomem + offset, value, len);
    else
        memset((u8 *)dst->vaddr + offset, value, len);
}
#define iosys_map_rd(map__, offset__, type__) \
    ({ const struct iosys_map *__m = (map__); *(const volatile type__ *)((const u8 *)__m->vaddr + (offset__)); })
#define iosys_map_wr(map__, offset__, type__, val__) \
    do { struct iosys_map *__m = (map__); *(volatile type__ *)((u8 *)__m->vaddr + (offset__)) = (val__); } while (0)

static inline u8 readb(const volatile void __iomem *addr) { return lc_nt_read8((volatile void *)addr); }
static inline u16 readw(const volatile void __iomem *addr) { return lc_nt_read16((volatile void *)addr); }
static inline u32 readl(const volatile void __iomem *addr) { return lc_nt_read32((volatile void *)addr); }
static inline u64 readq(const volatile void __iomem *addr) { return lc_nt_read64((volatile void *)addr); }
static inline void writeb(u8 v, volatile void __iomem *addr) { lc_nt_write8(addr, v); }
static inline void writew(u16 v, volatile void __iomem *addr) { lc_nt_write16(addr, v); }
static inline void writel(u32 v, volatile void __iomem *addr) { lc_nt_write32(addr, v); }
static inline void writeq(u64 v, volatile void __iomem *addr) { lc_nt_write64(addr, v); }
#define readb_relaxed(a) readb(a)
#define readw_relaxed(a) readw(a)
#define readl_relaxed(a) readl(a)
#define readq_relaxed(a) readq(a)
#define writeb_relaxed(v, a) writeb(v, a)
#define writew_relaxed(v, a) writew(v, a)
#define writel_relaxed(v, a) writel(v, a)
#define writeq_relaxed(v, a) writeq(v, a)
#define ioread8(a) readb(a)
#define ioread16(a) readw(a)
#define ioread32(a) readl(a)
#define ioread64(a) readq(a)
#define iowrite8(v, a) writeb(v, a)
#define iowrite16(v, a) writew(v, a)
#define iowrite32(v, a) writel(v, a)
#define iowrite64(v, a) writeq(v, a)
static inline u8 inb(unsigned long port) { return lc_nt_io_read8((u16)port); }
static inline u16 inw(unsigned long port) { return lc_nt_io_read16((u16)port); }
static inline u32 inl(unsigned long port) { return lc_nt_io_read32((u16)port); }
static inline void outb(u8 v, unsigned long port) { lc_nt_io_write8((u16)port, v); }
static inline void outw(u16 v, unsigned long port) { lc_nt_io_write16((u16)port, v); }
static inline void outl(u32 v, unsigned long port) { lc_nt_io_write32((u16)port, v); }
#define memcpy_toio(d, s, n) memcpy((void *)(d), s, n)
#define memcpy_fromio(d, s, n) memcpy(d, (const void *)(s), n)
#define memset_io(d, c, n) memset((void *)(d), c, n)

unsigned long lc_copy_from_user(void *to, const void __user *from, unsigned long n);
unsigned long lc_copy_to_user(void __user *to, const void *from, unsigned long n);
unsigned long lc_clear_user(void __user *to, unsigned long n);
#define copy_from_user(to, from, n) lc_copy_from_user(to, from, n)
#define copy_to_user(to, from, n) lc_copy_to_user(to, from, n)
#define clear_user(to, n) lc_clear_user(to, n)
#define access_ok(p, n) ((void)(p), (void)(n), 1)
#define get_user(x, p) ({ typeof(*(p)) __lc_v; int __lc_e = lc_copy_from_user(&__lc_v, p, sizeof(__lc_v)) ? -EFAULT : 0; \
    if (!__lc_e) (x) = __lc_v; __lc_e; })
#define put_user(x, p) ({ typeof(*(p)) __lc_v = (x); lc_copy_to_user(p, &__lc_v, sizeof(__lc_v)) ? -EFAULT : 0; })
int lc_copy_struct_from_user(void *dst, size_t ksize, const void __user *src, size_t usize);
#define copy_struct_from_user(d, k, s, u) lc_copy_struct_from_user(d, k, s, u)
void *lc_memdup_user(const void __user *src, size_t len);
#define memdup_user(s, l) lc_memdup_user(s, l)
#define vmemdup_user(s, l) lc_memdup_user(s, l)
