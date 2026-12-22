/*
 * PROJECT:     LiberNT Linux kernel compatibility library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Linux red-black tree, interval tree and xarray interfaces
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

struct rb_node
{
    uintptr_t __rb_parent_color;
    struct rb_node *rb_right;
    struct rb_node *rb_left;
} __attribute__((aligned(sizeof(long))));
struct rb_root { struct rb_node *rb_node; };
struct rb_root_cached
{
    struct rb_root rb_root;
    struct rb_node *rb_leftmost;
};
struct lc_rb_augment
{
    void (*propagate)(struct rb_node *node, struct rb_node *stop);
    void (*copy)(struct rb_node *old, struct rb_node *new_node);
    void (*rotate)(struct rb_node *old, struct rb_node *new_node);
};

#define RB_ROOT (struct rb_root){ NULL }
#define RB_ROOT_CACHED (struct rb_root_cached){ { NULL }, NULL }
#define rb_entry(ptr, type, member) container_of(ptr, type, member)
#define rb_entry_safe(ptr, type, member) ({ typeof(ptr) __lc_p = (ptr); __lc_p ? rb_entry(__lc_p, type, member) : NULL; })
#define rb_parent(r) ((struct rb_node *)((r)->__rb_parent_color & ~(uintptr_t)3))
#define RB_EMPTY_ROOT(root) (READ_ONCE((root)->rb_node) == NULL)
#define RB_EMPTY_NODE(node) ((node)->__rb_parent_color == (uintptr_t)(node))
#define RB_CLEAR_NODE(node) ((node)->__rb_parent_color = (uintptr_t)(node))
#define rb_first_cached(root) ((root)->rb_leftmost)

static inline void rb_link_node(struct rb_node *node, struct rb_node *parent, struct rb_node **link)
{
    node->__rb_parent_color = (uintptr_t)parent;
    node->rb_left = node->rb_right = NULL;
    *link = node;
}
void lc_rb_insert(struct rb_node *node, struct rb_root *root, const struct lc_rb_augment *aug);
void lc_rb_erase(struct rb_node *node, struct rb_root *root, const struct lc_rb_augment *aug);
struct rb_node *rb_first(const struct rb_root *root);
struct rb_node *rb_last(const struct rb_root *root);
struct rb_node *rb_next(const struct rb_node *node);
struct rb_node *rb_prev(const struct rb_node *node);
void rb_replace_node(struct rb_node *victim, struct rb_node *new_node, struct rb_root *root);
static inline void rb_insert_color(struct rb_node *node, struct rb_root *root) { lc_rb_insert(node, root, NULL); }
static inline void rb_erase(struct rb_node *node, struct rb_root *root) { lc_rb_erase(node, root, NULL); }
static inline void rb_insert_color_cached(struct rb_node *node, struct rb_root_cached *root, bool leftmost)
{
    if (leftmost)
        root->rb_leftmost = node;
    lc_rb_insert(node, &root->rb_root, NULL);
}
static inline struct rb_node *rb_erase_cached(struct rb_node *node, struct rb_root_cached *root)
{
    struct rb_node *leftmost = NULL;
    if (root->rb_leftmost == node)
        leftmost = root->rb_leftmost = rb_next(node);
    lc_rb_erase(node, &root->rb_root, NULL);
    return leftmost;
}
static inline struct rb_node *rb_add_cached(struct rb_node *node, struct rb_root_cached *tree,
                                            bool (*less)(struct rb_node *, const struct rb_node *))
{
    struct rb_node **link = &tree->rb_root.rb_node;
    struct rb_node *parent = NULL;
    bool leftmost = true;
    while (*link)
    {
        parent = *link;
        if (less(node, parent))
        {
            link = &parent->rb_left;
        }
        else
        {
            link = &parent->rb_right;
            leftmost = false;
        }
    }
    rb_link_node(node, parent, link);
    rb_insert_color_cached(node, tree, leftmost);
    return leftmost ? node : NULL;
}
static inline void rb_add(struct rb_node *node, struct rb_root *tree, bool (*less)(struct rb_node *, const struct rb_node *))
{
    struct rb_node **link = &tree->rb_node;
    struct rb_node *parent = NULL;
    while (*link)
    {
        parent = *link;
        link = less(node, parent) ? &parent->rb_left : &parent->rb_right;
    }
    rb_link_node(node, parent, link);
    rb_insert_color(node, tree);
}
static inline struct rb_node *rb_find(const void *key, const struct rb_root *tree, int (*cmp)(const void *key, const struct rb_node *))
{
    struct rb_node *node = tree->rb_node;
    while (node)
    {
        int c = cmp(key, node);
        if (c < 0)
            node = node->rb_left;
        else if (c > 0)
            node = node->rb_right;
        else
            return node;
    }
    return NULL;
}
#define rbtree_postorder_for_each_entry_safe(pos, n, root, field) \
    for (struct rb_node *__lc_n = lc_rb_first_postorder(root), *__lc_nx; \
         __lc_n && ((pos) = rb_entry(__lc_n, typeof(*(pos)), field), __lc_nx = lc_rb_next_postorder(__lc_n), \
                    (n) = __lc_nx ? rb_entry(__lc_nx, typeof(*(pos)), field) : NULL, 1); __lc_n = __lc_nx)
struct rb_node *lc_rb_first_postorder(const struct rb_root *root);
struct rb_node *lc_rb_next_postorder(const struct rb_node *node);

#define INTERVAL_TREE_DEFINE(ITSTRUCT, ITRB, ITTYPE, ITSUBTREE, ITSTART, ITLAST, ITSTATIC, ITPREFIX) \
static inline ITTYPE ITPREFIX##_lc_subtree(const ITSTRUCT *node)                                 \
{                                                                                                 \
    ITTYPE max = ITLAST(node), sub;                                                               \
    if (node->ITRB.rb_left) {                                                                     \
        sub = rb_entry(node->ITRB.rb_left, ITSTRUCT, ITRB)->ITSUBTREE;                            \
        if (sub > max)                                                                            \
            max = sub;                                                                            \
    }                                                                                             \
    if (node->ITRB.rb_right) {                                                                    \
        sub = rb_entry(node->ITRB.rb_right, ITSTRUCT, ITRB)->ITSUBTREE;                           \
        if (sub > max)                                                                            \
            max = sub;                                                                            \
    }                                                                                             \
    return max;                                                                                   \
}                                                                                                 \
static void ITPREFIX##_lc_propagate(struct rb_node *rb, struct rb_node *stop)                    \
{                                                                                                 \
    while (rb != stop) {                                                                          \
        ITSTRUCT *node = rb_entry(rb, ITSTRUCT, ITRB);                                            \
        node->ITSUBTREE = ITPREFIX##_lc_subtree(node);                                            \
        rb = rb_parent(&node->ITRB);                                                              \
    }                                                                                             \
}                                                                                                 \
static void ITPREFIX##_lc_copy(struct rb_node *old_rb, struct rb_node *new_rb)                   \
{                                                                                                 \
    rb_entry(new_rb, ITSTRUCT, ITRB)->ITSUBTREE = rb_entry(old_rb, ITSTRUCT, ITRB)->ITSUBTREE;   \
}                                                                                                 \
static void ITPREFIX##_lc_rotate(struct rb_node *old_rb, struct rb_node *new_rb)                 \
{                                                                                                 \
    ITSTRUCT *old_node = rb_entry(old_rb, ITSTRUCT, ITRB);                                        \
    ITSTRUCT *new_node = rb_entry(new_rb, ITSTRUCT, ITRB);                                        \
    new_node->ITSUBTREE = old_node->ITSUBTREE;                                                    \
    old_node->ITSUBTREE = ITPREFIX##_lc_subtree(old_node);                                        \
}                                                                                                 \
static const struct lc_rb_augment ITPREFIX##_lc_augment = {                                      \
    ITPREFIX##_lc_propagate, ITPREFIX##_lc_copy, ITPREFIX##_lc_rotate                             \
};                                                                                                \
ITSTATIC void ITPREFIX##_insert(ITSTRUCT *node, struct rb_root_cached *root)                     \
{                                                                                                 \
    struct rb_node **link = &root->rb_root.rb_node, *rb_parent_node = NULL;                       \
    ITTYPE start = ITSTART(node), last = ITLAST(node);                                            \
    ITSTRUCT *parent;                                                                             \
    bool leftmost = true;                                                                         \
    while (*link) {                                                                               \
        rb_parent_node = *link;                                                                   \
        parent = rb_entry(rb_parent_node, ITSTRUCT, ITRB);                                        \
        if (parent->ITSUBTREE < last)                                                             \
            parent->ITSUBTREE = last;                                                             \
        if (start < ITSTART(parent)) {                                                            \
            link = &parent->ITRB.rb_left;                                                         \
        } else {                                                                                  \
            link = &parent->ITRB.rb_right;                                                        \
            leftmost = false;                                                                     \
        }                                                                                         \
    }                                                                                             \
    node->ITSUBTREE = last;                                                                       \
    rb_link_node(&node->ITRB, rb_parent_node, link);                                              \
    if (leftmost)                                                                                 \
        root->rb_leftmost = &node->ITRB;                                                          \
    lc_rb_insert(&node->ITRB, &root->rb_root, &ITPREFIX##_lc_augment);                            \
}                                                                                                 \
ITSTATIC void ITPREFIX##_remove(ITSTRUCT *node, struct rb_root_cached *root)                     \
{                                                                                                 \
    if (root->rb_leftmost == &node->ITRB)                                                         \
        root->rb_leftmost = rb_next(&node->ITRB);                                                 \
    lc_rb_erase(&node->ITRB, &root->rb_root, &ITPREFIX##_lc_augment);                             \
}                                                                                                 \
static ITSTRUCT *ITPREFIX##_lc_subtree_search(ITSTRUCT *node, ITTYPE start, ITTYPE last)         \
{                                                                                                 \
    for (;;) {                                                                                    \
        if (node->ITRB.rb_left) {                                                                 \
            ITSTRUCT *left = rb_entry(node->ITRB.rb_left, ITSTRUCT, ITRB);                        \
            if (start <= left->ITSUBTREE) {                                                       \
                node = left;                                                                      \
                continue;                                                                         \
            }                                                                                     \
        }                                                                                         \
        if (ITSTART(node) <= last) {                                                              \
            if (start <= ITLAST(node))                                                            \
                return node;                                                                      \
            if (node->ITRB.rb_right) {                                                            \
                node = rb_entry(node->ITRB.rb_right, ITSTRUCT, ITRB);                             \
                if (start <= node->ITSUBTREE)                                                     \
                    continue;                                                                     \
            }                                                                                     \
        }                                                                                         \
        return NULL;                                                                              \
    }                                                                                             \
}                                                                                                 \
ITSTATIC ITSTRUCT *ITPREFIX##_iter_first(struct rb_root_cached *root, ITTYPE start, ITTYPE last) \
{                                                                                                 \
    ITSTRUCT *node, *leftmost;                                                                    \
    if (!root->rb_root.rb_node)                                                                   \
        return NULL;                                                                              \
    node = rb_entry(root->rb_root.rb_node, ITSTRUCT, ITRB);                                       \
    if (node->ITSUBTREE < start)                                                                  \
        return NULL;                                                                              \
    leftmost = rb_entry(root->rb_leftmost, ITSTRUCT, ITRB);                                       \
    if (ITSTART(leftmost) > last)                                                                 \
        return NULL;                                                                              \
    return ITPREFIX##_lc_subtree_search(node, start, last);                                       \
}                                                                                                 \
ITSTATIC ITSTRUCT *ITPREFIX##_iter_next(ITSTRUCT *node, ITTYPE start, ITTYPE last)               \
{                                                                                                 \
    struct rb_node *rb = node->ITRB.rb_right, *prev;                                              \
    for (;;) {                                                                                    \
        if (rb) {                                                                                 \
            ITSTRUCT *right = rb_entry(rb, ITSTRUCT, ITRB);                                       \
            if (start <= right->ITSUBTREE)                                                        \
                return ITPREFIX##_lc_subtree_search(right, start, last);                          \
        }                                                                                         \
        do {                                                                                      \
            rb = rb_parent(&node->ITRB);                                                          \
            if (!rb)                                                                              \
                return NULL;                                                                      \
            prev = &node->ITRB;                                                                   \
            node = rb_entry(rb, ITSTRUCT, ITRB);                                                  \
            rb = node->ITRB.rb_right;                                                             \
        } while (prev == rb);                                                                     \
        if (last < ITSTART(node))                                                                 \
            return NULL;                                                                          \
        if (start <= ITLAST(node))                                                                \
            return node;                                                                          \
    }                                                                                             \
}

#define XA_FLAGS_ALLOC (1U << 0)
#define XA_FLAGS_ALLOC1 (1U << 1)
#define XA_FLAGS_LOCK_IRQ 0
#define XA_PRESENT ((xa_mark_t)8U)
typedef unsigned int xa_mark_t;
struct xa_limit { u32 max; u32 min; };
#define XA_LIMIT(lo, hi) (struct xa_limit){ .min = (lo), .max = (hi) }
#define xa_limit_32b XA_LIMIT(0, UINT_MAX)
#define xa_limit_31b XA_LIMIT(0, INT_MAX)
#define xa_limit_16b XA_LIMIT(0, U16_MAX)
struct lc_xa_entry
{
    unsigned long index;
    void *entry;
};
struct xarray
{
    spinlock_t xa_lock;
    spinlock_t lc_lock;
    unsigned int xa_flags;
    struct lc_xa_entry *entries;
    unsigned int count;
    unsigned int capacity;
    u32 next;
};
#define XARRAY_INIT(name, flags) { __SPIN_LOCK_UNLOCKED(name), __SPIN_LOCK_UNLOCKED(name), flags, NULL, 0, 0, 0 }
#define DEFINE_XARRAY_FLAGS(name, flags) struct xarray name = XARRAY_INIT(name, flags)
#define DEFINE_XARRAY(name) DEFINE_XARRAY_FLAGS(name, 0)
#define DEFINE_XARRAY_ALLOC(name) DEFINE_XARRAY_FLAGS(name, XA_FLAGS_ALLOC)
#define DEFINE_XARRAY_ALLOC1(name) DEFINE_XARRAY_FLAGS(name, XA_FLAGS_ALLOC1)
void xa_init_flags(struct xarray *xa, unsigned int flags);
static inline void xa_init(struct xarray *xa) { xa_init_flags(xa, 0); }
void xa_destroy(struct xarray *xa);
void *xa_load(struct xarray *xa, unsigned long index);
void *__xa_store(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp);
void *xa_store(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp);
void *__xa_erase(struct xarray *xa, unsigned long index);
void *xa_erase(struct xarray *xa, unsigned long index);
#define xa_store_irq(xa, idx, entry, gfp) xa_store(xa, idx, entry, gfp)
#define xa_erase_irq(xa, idx) xa_erase(xa, idx)
int __xa_alloc(struct xarray *xa, u32 *id, void *entry, struct xa_limit limit, gfp_t gfp);
int xa_alloc(struct xarray *xa, u32 *id, void *entry, struct xa_limit limit, gfp_t gfp);
int xa_alloc_cyclic(struct xarray *xa, u32 *id, void *entry, struct xa_limit limit, u32 *next, gfp_t gfp);
int xa_insert(struct xarray *xa, unsigned long index, void *entry, gfp_t gfp);
void *xa_find(struct xarray *xa, unsigned long *index, unsigned long max, xa_mark_t filter);
void *xa_find_after(struct xarray *xa, unsigned long *index, unsigned long max, xa_mark_t filter);
static inline bool xa_empty(struct xarray *xa) { return READ_ONCE(xa->count) == 0; }
static inline bool xa_is_err(const void *entry) { return IS_ERR(entry); }
static inline int xa_err(void *entry) { return IS_ERR(entry) ? (int)PTR_ERR(entry) : 0; }
#define xa_lock(xa) spin_lock(&(xa)->xa_lock)
#define xa_unlock(xa) spin_unlock(&(xa)->xa_lock)
#define xa_lock_irq(xa) spin_lock(&(xa)->xa_lock)
#define xa_unlock_irq(xa) spin_unlock(&(xa)->xa_lock)
#define xa_lock_irqsave(xa, f) spin_lock_irqsave(&(xa)->xa_lock, f)
#define xa_unlock_irqrestore(xa, f) spin_unlock_irqrestore(&(xa)->xa_lock, f)
#define xa_for_each_range(xa, index, entry, start, last) \
    for (index = start, entry = xa_find(xa, &index, last, XA_PRESENT); entry; entry = xa_find_after(xa, &index, last, XA_PRESENT))
#define xa_for_each_start(xa, index, entry, start) xa_for_each_range(xa, index, entry, start, ULONG_MAX)
#define xa_for_each(xa, index, entry) xa_for_each_start(xa, index, entry, 0)

struct idr
{
    struct xarray idr_rt;
    unsigned int idr_base;
    unsigned int idr_next;
};
#define IDR_INIT_BASE(name, base) { .idr_rt = XARRAY_INIT(name, XA_FLAGS_ALLOC), .idr_base = (base), .idr_next = 0 }
#define IDR_INIT(name) IDR_INIT_BASE(name, 0)
#define DEFINE_IDR(name) struct idr name = IDR_INIT(name)
static inline void idr_init_base(struct idr *idr, int base)
{
    xa_init_flags(&idr->idr_rt, XA_FLAGS_ALLOC);
    idr->idr_base = (unsigned int)base;
    idr->idr_next = 0;
}
static inline void idr_init(struct idr *idr) { idr_init_base(idr, 0); }
static inline void idr_destroy(struct idr *idr) { xa_destroy(&idr->idr_rt); }
static inline bool idr_is_empty(const struct idr *idr) { return READ_ONCE(idr->idr_rt.count) == 0; }
#define XA_ZERO_ENTRY_PTR ((void *)2)
static inline int idr_alloc_u32(struct idr *idr, void *ptr, u32 *nextid, unsigned long max, gfp_t gfp)
{
    u32 id = nextid ? *nextid : idr->idr_base;
    u32 hi = max > UINT_MAX ? UINT_MAX : (u32)max;
    struct xa_limit lim = XA_LIMIT(id, hi);
    int err;

    if (!ptr)
        ptr = XA_ZERO_ENTRY_PTR;
    err = xa_alloc(&idr->idr_rt, &id, ptr, lim, gfp);
    if (!err && nextid)
        *nextid = id;
    return err;
}
static inline int idr_alloc(struct idr *idr, void *ptr, int start, int end, gfp_t gfp)
{
    u32 id = start > 0 ? (u32)start : 0;
    u32 hi = (end > 0) ? (u32)(end - 1) : (u32)INT_MAX;
    struct xa_limit lim = XA_LIMIT(id, hi);
    void *val = ptr ? ptr : XA_ZERO_ENTRY_PTR;
    int err = xa_alloc(&idr->idr_rt, &id, val, lim, gfp);
    return err ? err : (int)id;
}
static inline int idr_alloc_cyclic(struct idr *idr, void *ptr, int start, int end, gfp_t gfp)
{
    u32 id = 0;
    u32 lo = start > 0 ? (u32)start : 0;
    u32 hi = (end > 0) ? (u32)(end - 1) : (u32)INT_MAX;
    struct xa_limit lim = XA_LIMIT(lo, hi);
    void *val = ptr ? ptr : XA_ZERO_ENTRY_PTR;
    int err = xa_alloc_cyclic(&idr->idr_rt, &id, val, lim, &idr->idr_next, gfp);
    return err < 0 ? err : (int)id;
}
static inline void *idr_find(const struct idr *idr, unsigned long id)
{
    void *p = xa_load((struct xarray *)&idr->idr_rt, id);
    return p == XA_ZERO_ENTRY_PTR ? NULL : p;
}
static inline void *idr_remove(struct idr *idr, unsigned long id)
{
    void *p = xa_erase(&idr->idr_rt, id);
    return p == XA_ZERO_ENTRY_PTR ? NULL : p;
}
static inline void *idr_replace(struct idr *idr, void *ptr, unsigned long id)
{
    void *old;
    void *val = ptr ? ptr : XA_ZERO_ENTRY_PTR;
    if (!xa_load(&idr->idr_rt, id))
        return ERR_PTR(-ENOENT);
    old = xa_store(&idr->idr_rt, id, val, GFP_KERNEL);
    return old == XA_ZERO_ENTRY_PTR ? NULL : old;
}
static inline void *idr_get_next(struct idr *idr, int *nextid)
{
    unsigned long idx = *nextid > 0 ? (unsigned long)*nextid : 0;
    void *entry = xa_find(&idr->idr_rt, &idx, INT_MAX, XA_PRESENT);
    if (!entry)
        return NULL;
    *nextid = (int)idx;
    return entry == XA_ZERO_ENTRY_PTR ? NULL : entry;
}
static inline void *idr_get_next_ul(struct idr *idr, unsigned long *nextid)
{
    void *entry = xa_find(&idr->idr_rt, nextid, ULONG_MAX, XA_PRESENT);
    return entry == XA_ZERO_ENTRY_PTR ? NULL : entry;
}
#define idr_for_each_entry(idr, entry, id) \
    for ((id) = 0; ((entry) = idr_get_next((idr), &(id))) != NULL; ++(id))
#define idr_for_each_entry_continue(idr, entry, id) \
    for (; ((entry) = idr_get_next((idr), &(id))) != NULL; ++(id))
#define idr_for_each_entry_ul(idr, entry, id) \
    for ((id) = 0; ((entry) = idr_get_next_ul((idr), &(id))) != NULL; ++(id))
static inline int idr_for_each(const struct idr *idr, int (*fn)(int id, void *p, void *data), void *data)
{
    unsigned long idx;
    void *entry;
    int err = 0;
    xa_for_each((struct xarray *)&idr->idr_rt, idx, entry)
    {
        err = fn((int)idx, entry == XA_ZERO_ENTRY_PTR ? NULL : entry, data);
        if (err)
            break;
    }
    return err;
}

struct ida
{
    struct xarray xa;
};
#define IDA_INIT(name) { .xa = XARRAY_INIT(name, XA_FLAGS_ALLOC) }
#define DEFINE_IDA(name) struct ida name = IDA_INIT(name)
static inline void ida_init(struct ida *ida) { xa_init_flags(&ida->xa, XA_FLAGS_ALLOC); }
static inline void ida_destroy(struct ida *ida) { xa_destroy(&ida->xa); }
static inline bool ida_is_empty(const struct ida *ida) { return READ_ONCE(ida->xa.count) == 0; }
static inline int ida_alloc_range(struct ida *ida, unsigned int min, unsigned int max, gfp_t gfp)
{
    u32 id = 0;
    struct xa_limit lim = XA_LIMIT(min, max);
    int err = xa_alloc(&ida->xa, &id, XA_ZERO_ENTRY_PTR, lim, gfp);
    return err ? err : (int)id;
}
static inline int ida_alloc(struct ida *ida, gfp_t gfp) { return ida_alloc_range(ida, 0, INT_MAX, gfp); }
static inline int ida_alloc_min(struct ida *ida, unsigned int min, gfp_t gfp) { return ida_alloc_range(ida, min, INT_MAX, gfp); }
static inline int ida_alloc_max(struct ida *ida, unsigned int max, gfp_t gfp) { return ida_alloc_range(ida, 0, max, gfp); }
static inline void ida_free(struct ida *ida, unsigned int id) { (void)xa_erase(&ida->xa, id); }
static inline int ida_simple_get(struct ida *ida, unsigned int start, unsigned int end, gfp_t gfp)
{
    unsigned int max = end ? end - 1 : INT_MAX;
    return ida_alloc_range(ida, start, max, gfp);
}
static inline void ida_simple_remove(struct ida *ida, unsigned int id) { ida_free(ida, id); }

struct radix_tree_root
{
    struct xarray xa;
};
struct radix_tree_iter
{
    unsigned long index;
    unsigned long next_index;
};
#define INIT_RADIX_TREE(root, mask) xa_init(&(root)->xa)
static inline int radix_tree_insert(struct radix_tree_root *root, unsigned long index, void *item)
{
    return xa_insert(&root->xa, index, item, GFP_KERNEL);
}
static inline void *radix_tree_lookup(const struct radix_tree_root *root, unsigned long index)
{
    return xa_load((struct xarray *)&root->xa, index);
}
static inline void *radix_tree_delete(struct radix_tree_root *root, unsigned long index)
{
    return xa_erase(&root->xa, index);
}
