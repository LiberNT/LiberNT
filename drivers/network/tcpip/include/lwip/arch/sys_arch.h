/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel synchronization types for lwIP
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
/* ReactOS-Specific lwIP binding header - by Cameron Gutman */

#pragma once

typedef struct _NET_SEMAPHORE
{
    KEVENT Event;
    BOOLEAN Valid;
} sys_sem_t;

typedef struct _NET_MAILBOX
{
    KSPIN_LOCK Lock;
    KSEMAPHORE Available;
    KSEMAPHORE Space;
    ULONG Head;
    ULONG Tail;
    ULONG Capacity;
    PVOID Messages[PAGE_SIZE / sizeof(PVOID)];
} sys_mbox_t;

typedef u32_t sys_prot_t;
typedef HANDLE sys_thread_t;

#define sys_jiffies() sys_now()
#define sys_mbox_trypost_fromisr sys_mbox_trypost
#define SYS_MBOX_NULL NULL
#define SYS_SEM_NULL NULL
#define SYS_ARCH_NULL NULL

void sys_arch_protect(sys_prot_t *Level);
void sys_arch_unprotect(sys_prot_t Level);
