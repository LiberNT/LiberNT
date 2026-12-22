/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sort Linux lists for Radeon command submission
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <linux/list.h>

/* Simple in-place insertion sort for small kernel lists (e.g. radeon CS BO lists). */
static inline void list_sort(void *priv, struct list_head *head,
                             int (*cmp)(void *priv, const struct list_head *a, const struct list_head *b))
{
    struct list_head *curr, *next;

    if (!head || list_empty(head) || head->next->next == head)
        return;

    for (curr = head->next->next; curr != head; curr = next)
    {
        struct list_head *pos = curr->prev;
        next = curr->next;
        while (pos != head && cmp(priv, pos, curr) > 0)
            pos = pos->prev;
        if (pos != curr->prev)
            list_move(curr, pos);
    }
}
