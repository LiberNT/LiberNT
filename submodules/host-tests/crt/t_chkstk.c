/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ARM64 __chkstk touches every page of the new frame in order and preserves x15 and sp
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define PAGE 0x1000UL
#define STACK_PAGES 64
#define MAX_FAULTS 64

static uintptr_t Region;
static uintptr_t HostPage;
static uintptr_t Faults[MAX_FAULTS];
static volatile unsigned FaultCount;
static unsigned Checks, Failures;

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #e); } } while (0)

static void
OnFault(int Signal, siginfo_t *Info, void *Context)
{
    uintptr_t Page = (uintptr_t)Info->si_addr & ~(HostPage - 1);

    (void)Signal;
    (void)Context;
    if (Page < Region || Page >= Region + STACK_PAGES * HostPage || FaultCount >= MAX_FAULTS)
        abort();
    Faults[FaultCount++] = Page;
    mprotect((void *)Page, HostPage, PROT_READ | PROT_WRITE);
}

static void
Probe(uint64_t Units, uint64_t *X15After, uintptr_t *SpBefore, uintptr_t *SpAfter)
{
    uint64_t X15;
    uintptr_t Before, After;

    __asm__ volatile("mov x15, %3\n\t"
                     "mov %1, sp\n\t"
                     "bl __chkstk\n\t"
                     "mov %2, sp\n\t"
                     "mov %0, x15"
                     : "=&r"(X15), "=&r"(Before), "=&r"(After)
                     : "r"(Units)
                     : "x15", "x16", "x17", "x30", "memory", "cc");
    *X15After = X15;
    *SpBefore = Before;
    *SpAfter = After;
}

static void
ProbeTo(uintptr_t Target, uint64_t *X15After, uintptr_t *SpBefore, uintptr_t *SpAfter)
{
    uint64_t X15;
    uintptr_t Before, After;

    __asm__ volatile("mov %1, sp\n\t"
                     "sub x15, %1, %3\n\t"
                     "lsr x15, x15, #4\n\t"
                     "bl __chkstk\n\t"
                     "mov %2, sp\n\t"
                     "mov %0, x15"
                     : "=&r"(X15), "=&r"(Before), "=&r"(After)
                     : "r"(Target)
                     : "x15", "x16", "x17", "x30", "memory", "cc");
    *X15After = X15;
    *SpBefore = Before;
    *SpAfter = After;
}

static void
RunCase(uint64_t Bytes, int AlignBottom)
{
    uintptr_t Sp, SpAfter, Bottom, Boundary, Page, Last;
    uint64_t X15;
    unsigned Expected = 0;
    unsigned i;

    __asm__ volatile("mov %0, sp" : "=r"(Sp));
    Boundary = (Sp & ~(HostPage - 1)) - HostPage;
    mprotect((void *)Region, Boundary - Region, PROT_NONE);
    FaultCount = 0;

    if (AlignBottom)
    {
        ProbeTo((Sp - Bytes) & ~(HostPage - 1), &X15, &Sp, &SpAfter);
        Bytes = Sp - ((Sp - Bytes) & ~(HostPage - 1));
    }
    else
    {
        Probe(Bytes / 16, &X15, &Sp, &SpAfter);
    }

    mprotect((void *)Region, STACK_PAGES * HostPage, PROT_READ | PROT_WRITE);
    CHECK(X15 == Bytes / 16);
    CHECK(SpAfter == Sp);
    CHECK(Sp - Bytes >= Region);
    Bottom = Sp - Bytes;
    Last = Bottom & ~(HostPage - 1);
    for (Page = (Sp - PAGE) & ~(HostPage - 1); Page >= Last; Page -= HostPage)
    {
        if (Page < Boundary)
        {
            CHECK(Expected < FaultCount && Faults[Expected] == Page);
            Expected++;
        }
        if (Page == Last)
            break;
    }
    CHECK(FaultCount == Expected);
    for (i = 0; i < FaultCount; i++)
        CHECK(Faults[i] >= Last);
}

static void *
Worker(void *Parameter)
{
    static const uint64_t Sizes[] = { 0x1000, 0x1010, 0x1800, 0x2000, 0x2ff0, 0x5010, 0x10000, 0x20000, 0x80010 };
    stack_t Alt;
    unsigned i;

    (void)Parameter;
    Alt.ss_sp = malloc(SIGSTKSZ * 4);
    Alt.ss_size = SIGSTKSZ * 4;
    Alt.ss_flags = 0;
    sigaltstack(&Alt, NULL);
    for (i = 0; i < sizeof(Sizes) / sizeof(Sizes[0]); i++)
    {
        RunCase(Sizes[i], 0);
        RunCase(Sizes[i] + 2 * HostPage, 1);
    }
    return NULL;
}

int
main(void)
{
    struct sigaction Action;
    pthread_attr_t Attributes;
    pthread_t Thread;
    void *Stack;

    HostPage = (uintptr_t)sysconf(_SC_PAGESIZE);
    if (HostPage < PAGE || (HostPage & (HostPage - 1)) != 0)
        return 2;
    Stack = mmap(NULL, STACK_PAGES * HostPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (Stack == MAP_FAILED)
        return 2;
    Region = (uintptr_t)Stack;

    memset(&Action, 0, sizeof(Action));
    Action.sa_sigaction = OnFault;
    Action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &Action, NULL);
    sigaction(SIGBUS, &Action, NULL);

    pthread_attr_init(&Attributes);
    pthread_attr_setstack(&Attributes, Stack, STACK_PAGES * HostPage);
    if (pthread_create(&Thread, &Attributes, Worker, NULL) != 0)
        return 2;
    pthread_join(Thread, NULL);

    printf("chkstk: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
