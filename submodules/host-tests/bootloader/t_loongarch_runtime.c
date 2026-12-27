/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check LoongArch runtime descriptor translation and extent tracking
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostrt.h>
#include "la64_runtime_limits.h"

#define LOONGARCH64_PAGE_SIZE LOONGARCH64_LOADER_PAGE_SIZE
#define LOONGARCH64_PAGE_SHIFT LOONGARCH64_LOADER_PAGE_SHIFT
#define ERR(...) ((void)0)
static struct
{
    BOOLEAN SetupSucceeded;
    ULONG64 PhysicalLimit;
    ULONG64 HighestMappedPhysicalAddress;
} La64LoaderState;

#include "la64_runtime.h"

static void Reject(ULONG64 Start, ULONG64 Pages)
{
    ULONGLONG Va = 1;
    ULONG64 Previous = La64LoaderState.HighestMappedPhysicalAddress;

    HOST_CHECK(!LoongArch64MapFirmwareRuntime(Start, Pages, FALSE, TRUE, &Va));
    HOST_CHECK(Va == 0);
    HOST_CHECK(La64LoaderState.HighestMappedPhysicalAddress == Previous);
}

int main(void)
{
    ULONGLONG Va;
    ULONG Width;

    for (Width = 47; Width <= 48; Width++)
    {
        ULONG64 Limit = 1ULL << Width;
        La64LoaderState.PhysicalLimit = Limit;
        La64LoaderState.HighestMappedPhysicalAddress = 0;
        La64LoaderState.SetupSucceeded = FALSE;
        Reject(0x1000, 1);
        La64LoaderState.SetupSucceeded = TRUE;
        Reject(0x1234, 1);
        Reject(0, 0);
        Reject(Limit, 1);
        Reject(Limit - 4096, 2);
        Reject(0x1000, (1ULL << 52) + 1);
        HOST_CHECK(LoongArch64MapFirmwareRuntime(0x2000, 2, FALSE, TRUE, &Va));
        HOST_CHECK(Va == 0x8000000000002000ULL);
        HOST_CHECK(La64LoaderState.HighestMappedPhysicalAddress == 0x3fff);
        HOST_CHECK(LoongArch64MapFirmwareRuntime(0, 1, FALSE, FALSE, &Va));
        HOST_CHECK(Va == 0x8000000000000000ULL);
        HOST_CHECK(La64LoaderState.HighestMappedPhysicalAddress == 0x3fff);
        HOST_CHECK(LoongArch64MapFirmwareRuntime(Limit - 4096, 1, TRUE, FALSE, &Va));
        HOST_CHECK(Va == 0x8000000000000000ULL + Limit - 4096);
        HOST_CHECK(La64LoaderState.HighestMappedPhysicalAddress == Limit - 1);
    }
    return HOST_CHECK_DONE();
}
