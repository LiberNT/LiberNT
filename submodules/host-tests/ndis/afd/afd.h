/*
 * PROJECT:     LiberNT host-native network tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test types for socket send window ownership
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef void VOID;
typedef char *PCHAR;
typedef uint32_t ULONG;
typedef int32_t NTSTATUS;
typedef struct {
    struct { PCHAR Window; ULONG Size, BytesUsed; } Send;
    struct { void *InFlightRequest; } SendIrp;
    PCHAR PendingSendWindow;
    ULONG PendingSendWindowSize;
} AFD_FCB, *PAFD_FCB;
#define STATUS_SUCCESS 0
#define STATUS_NO_MEMORY (-1)
#define RtlCopyMemory memcpy
#define ExAllocatePoolWithTag(Pool, Size, Tag) Allocate(Size)
#define ExFreePoolWithTag(Pointer, Tag) Release(Pointer)

PCHAR Allocate(size_t Size);
void Release(PCHAR Pointer);
NTSTATUS AfdSetSendWindowSize(PAFD_FCB Fcb, ULONG Size);
VOID AfdApplySendWindow(PAFD_FCB Fcb);
