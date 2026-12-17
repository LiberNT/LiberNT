/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel shims for the kernel-stack expansion validation test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef ULONG *PULONG;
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
#define NTAPI
#define _In_
#define _In_opt_
#define _Out_
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define ASSERT_IRQL_LESS_OR_EQUAL(x) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)
#define STATUS_INVALID_PARAMETER_3 ((NTSTATUS)0xC00000F1L)
#define PAGE_SIZE 4096ULL
#define KERNEL_LARGE_STACK_SIZE 0x12000ULL
#define MAXIMUM_EXPANSION_SIZE (KERNEL_LARGE_STACK_SIZE - (PAGE_SIZE / 2))

typedef struct _KTHREAD
{
    ULONG_PTR StackLimit;
} KTHREAD, *PKTHREAD;

static KTHREAD CurrentThread;
static PKTHREAD KeGetCurrentThread(void)
{
    return &CurrentThread;
}

typedef VOID (NTAPI *PEXPAND_STACK_CALLOUT)(PVOID Parameter);
static ULONG NewStackCalls;
static SIZE_T LastRequestedSize;
static ULONG CalloutCalls;

static NTSTATUS
KiCalloutOnNewStack(PEXPAND_STACK_CALLOUT Callout, PVOID Parameter, SIZE_T Size)
{
    NewStackCalls++;
    LastRequestedSize = Size;
    Callout(Parameter);
    return STATUS_SUCCESS;
}
