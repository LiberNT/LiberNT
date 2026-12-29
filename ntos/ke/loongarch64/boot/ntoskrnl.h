/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Kernel interfaces available during LoongArch64 memory bootstrap
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>
#include <ntifs.h>
#include <ndk/exfuncs.h>
#include <arc/arc.h>
#include <mm/arch/loongarch64/bootmap.h>

C_ASSERT(MI_LA_BOOT_SHARED_DATA == KI_USER_SHARED_DATA);
#define MiLaBootSharedData ((const KUSER_SHARED_DATA *)KI_USER_SHARED_DATA)

extern PFN_COUNT MmNumberOfPhysicalPages;
extern PFN_NUMBER MmLowestPhysicalPage;
extern PFN_NUMBER MmHighestPhysicalPage;

VOID FASTCALL KeZeroPages(PVOID Address, ULONG Size);
VOID KiSetBootTime(LARGE_INTEGER Time);
VOID KiArmBootClock(VOID);
BOOLEAN KiDispatchBootClock(VOID);
BOOLEAN KiCheckBootClock(VOID);
BOOLEAN KiInitializeBootProcessor(ULONG Number);
ULONG64 KiQueryProcessorBlock(VOID);
struct _POOL_HEAP;
struct _POOL_HEAP *MiLaBootPool(VOID);
struct _MI_PROCESS;
struct _MI_PROCESS_MANAGER;
struct _MI_PROCESS *MiLaBootProcess(VOID);
struct _MI_PROCESS_MANAGER *MiLaBootProcessManager(VOID);
BOOLEAN MiLaSwitchBootProcess(struct _MI_PROCESS *Process);
NTSTATUS MiLaResolveUserFault(ULONG Reason, ULONG64 Address);
BOOLEAN MiLaInitializeMemory(PLOADER_PARAMETER_BLOCK Block, PULONG64 StackTop);
