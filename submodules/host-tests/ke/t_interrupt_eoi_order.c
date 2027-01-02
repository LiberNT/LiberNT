/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check local APIC acknowledgment before interrupt-priority restoration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

struct Interrupt {
    uintptr_t Lock, Next, Context;
    void (*Service)(void);
    unsigned char DispatchCode[8], SynchronizeIrql;
};
_Static_assert(offsetof(struct Interrupt, Next) == 8, "fixture list offset");
_Static_assert(offsetof(struct Interrupt, DispatchCode) == 32, "fixture code offset");
_Static_assert(offsetof(struct Interrupt, SynchronizeIrql) == 40, "fixture IRQL offset");

struct Event { uint32_t Kind, Value; } Events[24];
unsigned EventCount, InterruptCount;
unsigned char KiHvApicMsrs, KiX2ApicMsrs;
extern void Handler(void);
extern void InterruptDispatch(void *);

static int Check(const char *mode, unsigned hyperv, unsigned x2apic, unsigned int eoi, unsigned length)
{
    struct Interrupt first = {0, 0, 11, Handler, {0}, 5};
    struct Interrupt second = {0, 0, 22, Handler, {0}, 6};
    struct Event expected[] = {
        {1, 5}, {2, 0}, {3, 11}, {4, 0},
        {1, 6}, {2, 0}, {3, 22}, {4, 0},
        {5, eoi}, {1, 2},
    };
    unsigned handlers = 4 * length;
    unsigned tail = sizeof(expected) / sizeof(expected[0]) - 2;
    int failed = 0;

    KiHvApicMsrs = hyperv;
    KiX2ApicMsrs = x2apic;
    EventCount = InterruptCount = 0;
    first.Next = (uintptr_t)(length == 1 ? &first.Next : &second.Next);
    second.Next = (uintptr_t)&first.Next;
    InterruptDispatch(first.DispatchCode + 6);
    for (unsigned i = 0; i < EventCount; ++i)
    {
        unsigned index = i < handlers ? i : tail + i - handlers;
        if (index >= tail + 2 || Events[i].Kind != expected[index].Kind || Events[i].Value != expected[index].Value)
            failed = 1;
    }
    if (InterruptCount != 1 || EventCount != handlers + 2)
        failed = 1;
    if (failed)
    {
        fprintf(stderr, "%s, %u handler(s): expected EOI before restoring the interrupted priority; observed", mode, length);
        for (unsigned i = 0; i < EventCount; ++i)
            fprintf(stderr, " %u:%#x", Events[i].Kind, Events[i].Value);
        fputc('\n', stderr);
    }
    return failed;
}

int main(void)
{
    int failures = 0;
    for (unsigned length = 1; length <= 2; ++length)
    {
        failures += Check("MMIO", 0, 0, 0xb0, length);
        failures += Check("x2APIC", 0, 1, 0x80b, length);
        failures += Check("Hyper-V", 1, 1, 0x40000070, length);
    }
    printf("6 interrupt dispatch cases, %d failures\n", failures);
    return failures != 0;
}
