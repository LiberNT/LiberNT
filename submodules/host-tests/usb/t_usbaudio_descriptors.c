/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs the kernel tests of the USB audio library with blocks that end at a page nobody may touch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostrt.h>
#include <sys/mman.h>
#include <unistd.h>

/* What kmt_test.h gives to a test */
#define _KMTEST_TEST_H_
#define START_TEST(Name) VOID Test_##Name(VOID)
#define trace(...) ((void)0)
#define ok(e, ...) HOST_CHECK_MSG(e, __VA_ARGS__)
#define ok_equal_(Value, Expected) HOST_CHECK((Value) == (Expected))
#define ok_eq_bool ok_equal_
#define ok_eq_hex ok_equal_
#define ok_eq_long ok_equal_
#define ok_eq_pointer ok_equal_
#define ok_eq_uint ok_equal_
#define ok_eq_ulong ok_equal_

static BOOLEAN Skip(BOOLEAN Passed)
{
    HOST_CHECK(Passed);
    return !Passed;
}
#define skip(e, ...) Skip((e) != 0)

#include "sdk/lib/drivers/usbaudio/descriptor.c"
#include "sdk/lib/drivers/usbaudio/control.c"
#include "sdk/lib/drivers/usbaudio/topology.c"
#include "sdk/lib/drivers/usbaudio/midi.c"
#include "sdk/lib/drivers/usbaudio/pace.c"
#include "modules/rostests/kmtests/usbaudio/UsbAudio.c"

#define HOST_PAGE ((SIZE_T)sysconf(_SC_PAGESIZE))

/* The blocks in use, to find the mapping that belongs to a pointer */
static struct { PVOID Pointer; PVOID Mapping; SIZE_T Size; } Blocks[256];

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    SIZE_T Data = (Size + HOST_PAGE - 1) / HOST_PAGE * HOST_PAGE;
    PUCHAR Mapping = mmap(NULL, Data + HOST_PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Blocks) && Blocks[i].Pointer != NULL; i++);
    if (Mapping == MAP_FAILED || i == RTL_NUMBER_OF(Blocks) || mprotect(Mapping + Data, HOST_PAGE, PROT_NONE) != 0)
        HostFail("no memory for a block of %lu bytes", (unsigned long)Size);
    memset(Mapping, 0xA5, Data);
    Blocks[i].Pointer = Mapping + Data - Size;
    Blocks[i].Mapping = Mapping;
    Blocks[i].Size = Data + HOST_PAGE;
    return Blocks[i].Pointer;
}

VOID NTAPI ExFreePoolWithTag(PVOID Pointer, ULONG Tag)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Blocks) && Blocks[i].Pointer != Pointer; i++);
    if (i == RTL_NUMBER_OF(Blocks))
        HostFail("%p is no block", Pointer);
    munmap(Blocks[i].Mapping, Blocks[i].Size);
    Blocks[i].Pointer = NULL;
}

int main(void)
{
    ULONG i;

    Test_UsbAudioFunction();
    Test_UsbAudioPace();
    Test_UsbAudioMidi();
    Test_UsbAudioTopology();
    for (i = 0; i < RTL_NUMBER_OF(Blocks); i++)
        HOST_CHECK(Blocks[i].Pointer == NULL);
    return HOST_CHECK_DONE();
}
