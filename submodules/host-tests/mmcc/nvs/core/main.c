/*
 * PROJECT:     LiberNT host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/core/main.c
 * PURPOSE:     Memory manager host-test areas
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "mmharness.h"

typedef struct _TEST_ENTRY
{
    const char *Name;
    void (*Routine)(void);
    int Bench;
} TEST_ENTRY;

static const TEST_ENTRY Tests[] =
{
    { "pfn", TestPfn, 0 },
    { "pagetable", TestPageTable, 0 },
    { "vad", TestVad, 0 },
    { "vm", TestVm, 0 },
    { "large", TestLarge, 0 },
    { "lockrun", TestLockRun, 0 },
    { "awe", TestAwe, 0 },
    { "clone", TestClone, 0 },
    { "session", TestSession, 0 },
    { "fault", TestFault, 0 },
    { "fault_smp", TestFaultSmp, 0 },
    { "paging", TestPaging, 0 },
    { "section", TestSection, 0 },
    { "image", TestImage, 0 },
    { "fixup", TestFixup, 0 },
    { "viewcharge", TestViewCharge, 0 },
    { "imagecache", TestImageCache, 0 },
    { "noexec", TestNoExecImage, 0 },
    { "stress", TestStress, 0 },
    { "ccmm", TestCcOnMm, 0 },
    { "ntfile", TestNtFile, 0 },
    { "writeback", TestWriteback, 0 },
    { "ntpaging", TestNtPaging, 0 },
    { "async", TestAsync, 0 },
    { "sys", TestSys, 0 },
    { "process", TestProcess, 0 },
    { "reclaim", TestReclaim, 0 },
    { "highmem", TestHighMem, 0 },
    { "benchsys", TestBenchSys, 1 },
    { "benchvm", TestBenchVm, 1 },
    { "benchcc", TestBenchCcDirty, 1 },
    { "bench", TestBenchCore, 1 },
};

int
main(int argc, char **argv)
{
    size_t i;
    int Ran = 0;

    for (i = 0; i < sizeof(Tests) / sizeof(Tests[0]); i++)
    {
        if (argc > 1 && strcmp(argv[1], Tests[i].Name) != 0)
            continue;
        if (argc <= 1 && Tests[i].Bench)
            continue;

        Tests[i].Routine();
        CHECK(WorldIsIdle());
        Ran++;
    }

    printf("%s [%s]: %d checks, %d failures\n", argc > 1 ? argv[1] : "all", MiArchDescribe()->Name,
           TestChecks, TestFailures);
    return (TestFailures != 0 || Ran == 0) ? 1 : 0;
}
