/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies that ARM64 generic timer reads and compare writes are synchronized
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define _Out_
#define FORCEINLINE static inline
#define TRUE 1
#define FALSE 0
typedef unsigned char BOOLEAN;
typedef unsigned short USHORT;
typedef uint64_t ULONG64, ULONGLONG;
typedef int64_t LONGLONG;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;

static unsigned Checks, Failures, Isb, Reads, Unordered, Writes;
static int Synchronized, Pending;
static char LastWrite[32];
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #e); } } while (0)

static ULONG64 ReadSysreg(const char *Name)
{
    if (!strcmp(Name, "CNTVCT_EL0") || !strcmp(Name, "CNTPCT_EL0"))
    {
        Reads++;
        Unordered += !Synchronized;
        Synchronized = 0;
        return 1000;
    }
    return 0;
}

static void Barrier(const char *Name)
{
    if (!strcmp(Name, "isb"))
    {
        Isb++;
        Synchronized = 1;
        Pending = 0;
    }
}

static void WriteSysreg(const char *Name, ULONG64 Value)
{
    (void)Value;
    Writes++;
    Pending = 1;
    snprintf(LastWrite, sizeof(LastWrite), "%s", Name);
}

static void Load(void) { Synchronized = 0; }

#define ARM64_READ_SYSREG(r) ReadSysreg(#r)
#define ARM64_WRITE_SYSREG(r, v) WriteSysreg(#r, (ULONG64)(v))
#define ARM64_ISB() Barrier("isb")
#define ARM64_DMB(x) Barrier(#x)

static BOOLEAN KiArm64UseVirtualTimer;
static struct { USHORT QpcData; ULONG64 QpcBias; ULONG64 QpcFrequency; } SharedUser = { 1, 5, 0 };
#define SharedUserData (&SharedUser)

#include "arm64_counter_hal.h"
#include "arm64_counter_kernel.h"
#include "arm64_counter_user.h"

int main(void)
{
    LARGE_INTEGER Counter;

    Load(); Reads = Unordered = 0;
    (void)HalpGenericTimerReadCounter();
    CHECK(Reads == 1 && Unordered == 0);

    KiArm64UseVirtualTimer = 1;
    Load(); Reads = Unordered = 0;
    (void)KiArm64ReadCounter();
    CHECK(Reads == 1 && Unordered == 0);
    KiArm64UseVirtualTimer = 0;
    Load(); Reads = Unordered = 0;
    (void)KiArm64ReadCounter();
    CHECK(Reads == 1 && Unordered == 0);

    KiArm64UseVirtualTimer = 1;
    Writes = 0;
    KiArm64WriteTimerCompare(1234);
    CHECK(Writes == 1 && !strcmp(LastWrite, "CNTV_CVAL_EL0") && Pending == 0);
    KiArm64UseVirtualTimer = 0;
    Writes = 0;
    KiArm64WriteTimerCompare(1234);
    CHECK(Writes == 1 && !strcmp(LastWrite, "CNTP_CVAL_EL0") && Pending == 0);

    Load(); Reads = Unordered = 0;
    CHECK(RtlpArchQueryPerformanceCounter(&Counter));
    CHECK(Reads == 1 && Unordered == 0 && Counter.QuadPart == 1005);

    printf("arm64-counter-read: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
