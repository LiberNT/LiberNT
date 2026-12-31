/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel shims for the kernel-stack reservation regression test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef uint64_t ULONG64;
typedef uintptr_t ULONG_PTR;
typedef void VOID;
typedef void *PVOID;
typedef int BOOLEAN;
typedef size_t SIZE_T;

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_STACK_OVERFLOW ((NTSTATUS)0xC00000FDL)
#define PAGE_SIZE 4096ULL
#define PAGE_SHIFT 12
#ifndef TEST_KERNEL_STACK_SIZE
#define TEST_KERNEL_STACK_SIZE 0x6000ULL
#endif
#ifndef TEST_KERNEL_LARGE_STACK_SIZE
#define TEST_KERNEL_LARGE_STACK_SIZE 0x12000ULL
#endif
#define KERNEL_STACK_SIZE (TEST_KERNEL_STACK_SIZE)
#define KERNEL_LARGE_STACK_SIZE (TEST_KERNEL_LARGE_STACK_SIZE)
#define NTAPI
#define _In_
#define _Out_
#define _Inout_
#define ASSERT(x) do { if (!(x)) { fprintf(stderr, "ASSERT failed: %s:%d: %s\n", __FILE__, __LINE__, #x); __builtin_trap(); } } while (0)

typedef struct _KTHREAD
{
    ULONG_PTR StackLimit;
    PVOID StackBase;
    ULONG LargeStack;
    ULONG CalloutActive;
} KTHREAD, *PKTHREAD;

typedef struct _MI_SYSTEM
{
    int Unused;
} MI_SYSTEM, *PMI_SYSTEM;

static MI_SYSTEM MiSystem;
static SIZE_T MmLargeStackSize = KERNEL_LARGE_STACK_SIZE;
static KTHREAD CurrentThread;
static PKTHREAD KeGetCurrentThread(void)
{
    return &CurrentThread;
}

static ULONG64 ActualReservePages;
static ULONG64 InitialCommitPages;
static ULONG64 CommitCalls;
static ULONG64 OutsideCommits;
static ULONG64 LastReservePages;

static NTSTATUS
MiGrowKernelStack(PMI_SYSTEM System, ULONG64 StackTop, ULONG ReservePages, ULONG64 NewLimit)
{
    ULONG64 CommittedLimit = StackTop - InitialCommitPages * PAGE_SIZE;
    ULONG64 Lowest = StackTop - (ULONG64)ReservePages * PAGE_SIZE;
    ULONG64 ActualLowest = StackTop - ActualReservePages * PAGE_SIZE;
    ULONG64 Cursor;

    (void)System;
    LastReservePages = ReservePages;
    NewLimit &= ~(PAGE_SIZE - 1);
    if (NewLimit >= CommittedLimit) return STATUS_SUCCESS;
    if (NewLimit < Lowest) return STATUS_STACK_OVERFLOW;

    for (Cursor = NewLimit; Cursor < CommittedLimit; Cursor += PAGE_SIZE)
    {
        CommitCalls++;
        if (Cursor < ActualLowest || Cursor >= StackTop) OutsideCommits++;
    }
    return STATUS_SUCCESS;
}
