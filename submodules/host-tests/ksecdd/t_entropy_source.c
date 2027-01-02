/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that the first data of an entropy source reseeds the kernel generator and raises RNGSeedVersion
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <ntifs.h>
#include <ndk/exfuncs.h>
#include <ndk/ketypes.h>
#include <pseh/pseh2.h>
#include <ntstrsafe.h>
#include <tomcrypt.h>
#if defined(_M_ARM64)
#include <libernt/arm64/sysreg.h>
#undef ARM64_READ_SYSREG
#define ARM64_READ_SYSREG(Register) 0x1122334455667788ULL
#endif
extern int mprotect(void *Address, size_t Length, int Protection);
static __attribute__((aligned(65536))) UCHAR Pageable[65536];

static void HostLock(PKSPIN_LOCK Lock, PKIRQL OldIrql)
{
    *OldIrql = PASSIVE_LEVEL;
    mprotect(Pageable, sizeof(Pageable), 0);
}

static void HostUnlock(PKSPIN_LOCK Lock, KIRQL OldIrql)
{
    mprotect(Pageable, sizeof(Pageable), 3);
}

#undef KeAcquireSpinLock
#undef KeReleaseSpinLock
#define KeAcquireSpinLock HostLock
#define KeReleaseSpinLock HostUnlock
#include "drivers/crypto/ksecdd/random.c"
#include <hostrt.h>
#include <string.h>

static ULONGLONG Published;
static ULONG Publications;

LARGE_INTEGER KeQueryPerformanceCounter(PLARGE_INTEGER Frequency)
{
    LARGE_INTEGER Value;

    if (Frequency)
        Frequency->QuadPart = 24000000;
    Value.QuadPart = 1000;
    return Value;
}

NTSTATUS NTAPI RtlSetSystemGlobalData(RTL_SYSTEM_GLOBAL_DATA_ID DataId, PVOID Buffer, ULONG Size)
{
    HOST_CHECK(DataId == GlobalDataIdRngSeedVersion && Size == sizeof(ULONGLONG));
    HOST_CHECK(*(PULONGLONG)Buffer == Published + 1);
    Published = *(PULONGLONG)Buffer;
    ++Publications;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQuerySystemInformation(SYSTEM_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length, PULONG ReturnLength)
{
    memset(Buffer, Class, Length);
    return STATUS_SUCCESS;
}

static ULONG SavedKey[8], SavedPool[16];
static ULONG64 SavedCounter;

static void Save(void)
{
    memcpy(SavedKey, KsecRandomKey, sizeof(SavedKey));
    memcpy(SavedPool, KsecRandomPool, sizeof(SavedPool));
    SavedCounter = KsecRandomBlockCounter;
}

static void Restore(void)
{
    memcpy(KsecRandomKey, SavedKey, sizeof(SavedKey));
    memcpy(KsecRandomPool, SavedPool, sizeof(SavedPool));
    KsecRandomBlockCounter = SavedCounter;
}

static void Draw(UCHAR Bytes[32])
{
    HOST_CHECK(KsecGenRandom(Bytes, 32) == STATUS_SUCCESS);
}

int main(void)
{
    UCHAR HostA[64], HostB[64], First[32], Second[32], Third[32];
    ENTROPY_SOURCE_HANDLE Source, Other;

    memset(HostA, 0xA5, sizeof(HostA));
    memset(HostB, 0xA5, sizeof(HostB));
    HostB[63] ^= 1;

    KsecInitializeRandomSupport();
    HOST_CHECK(Published == 1);

    /* Two copies of one machine state at the same counter value repeat each other */
    Save();
    Draw(First);
    Restore();
    Draw(Second);
    HOST_CHECK(!memcmp(First, Second, 32));

    /* Data from the host separates them, whatever single bit of it differs */
    Restore();
    HOST_CHECK(EntropyRegisterSource(&Source, ENTROPY_SOURCE_TYPE_HIGH_PUSH, L"test") == STATUS_SUCCESS);
    HOST_CHECK(Publications == 1);
    HOST_CHECK(EntropyProvideData(Source, HostA, sizeof(HostA), sizeof(HostA) * 8000) == STATUS_SUCCESS);
    HOST_CHECK(Published == 2);
    Draw(First);

    Restore();
    HOST_CHECK(EntropyRegisterSource(&Other, ENTROPY_SOURCE_TYPE_HIGH_PUSH, L"test") == STATUS_SUCCESS);
    HOST_CHECK(EntropyProvideData(Other, HostB, sizeof(HostB), sizeof(HostB) * 8000) == STATUS_SUCCESS);
    HOST_CHECK(Published == 3);
    Draw(Second);
    HOST_CHECK(memcmp(First, Second, 32));

    /* The state before the reseed still counts */
    Restore();
    KsecRandomKey[0] ^= 1;
    HOST_CHECK(EntropyUnregisterSource(Other) == STATUS_SUCCESS);
    HOST_CHECK(EntropyRegisterSource(&Other, ENTROPY_SOURCE_TYPE_HIGH_PUSH, L"test") == STATUS_SUCCESS);
    HOST_CHECK(EntropyProvideData(Other, HostB, sizeof(HostB), sizeof(HostB) * 8000) == STATUS_SUCCESS);
    Draw(Third);
    HOST_CHECK(memcmp(Second, Third, 32));

    /* Later data of a source waits for the next reseed */
    Save();
    HOST_CHECK(EntropyProvideData(Source, HostA, sizeof(HostA), 0) == STATUS_SUCCESS);
    HOST_CHECK(Published == 4);
    Draw(First);
    Restore();
    Draw(Second);
    HOST_CHECK(!memcmp(First, Second, 32));

    Restore();
    HOST_CHECK(EntropyProvideData(Source, HostA, sizeof(HostA), 0) == STATUS_SUCCESS);
    HOST_CHECK(EntropyUnregisterSource(Other) == STATUS_SUCCESS);
    HOST_CHECK(EntropyRegisterSource(&Other, ENTROPY_SOURCE_TYPE_HIGH_PUSH, L"test") == STATUS_SUCCESS);
    HOST_CHECK(EntropyProvideData(Other, HostB, sizeof(HostB), 0) == STATUS_SUCCESS);
    Draw(First);
    HOST_CHECK(EntropyUnregisterSource(Other) == STATUS_SUCCESS);
    Restore();
    HOST_CHECK(EntropyRegisterSource(&Other, ENTROPY_SOURCE_TYPE_HIGH_PUSH, L"test") == STATUS_SUCCESS);
    HOST_CHECK(EntropyProvideData(Other, HostB, sizeof(HostB), 0) == STATUS_SUCCESS);
    Draw(Second);
    HOST_CHECK(memcmp(First, Second, 32));

    HOST_CHECK(EntropyUnregisterSource(Source) == STATUS_SUCCESS);
    HOST_CHECK(EntropyUnregisterSource(Other) == STATUS_SUCCESS);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);

    HOST_CHECK(EntropyRegisterSource(&Source, (ENTROPY_SOURCE_TYPE)0, L"test") == STATUS_INVALID_PARAMETER);
    HOST_CHECK(EntropyRegisterSource(&Source, (ENTROPY_SOURCE_TYPE)4, L"test") == STATUS_INVALID_PARAMETER);
    HOST_CHECK(EntropyRegisterSource(&Source, (ENTROPY_SOURCE_TYPE)1, L"test") == STATUS_SUCCESS);
    /* The caller's buffer may be pageable */
    memset(Pageable, 0x5A, sizeof(Pageable));
    HOST_CHECK(EntropyProvideData(Source, Pageable, sizeof(Pageable), 0) == STATUS_SUCCESS);
    HOST_CHECK(EntropyUnregisterSource(Source) == STATUS_SUCCESS);

    HostPoolFailAfter = 0;
    HOST_CHECK(EntropyRegisterSource(&Source, ENTROPY_SOURCE_TYPE_HIGH_PUSH, L"test") == STATUS_INSUFFICIENT_RESOURCES);
    return HOST_CHECK_DONE();
}
