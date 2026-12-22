/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     A device with a start dependency starts after its provider is known and started
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <ntstrsafe.h>
#include "../ntos_po/PoFxState_pnp.h"

typedef NTSTATUS (NTAPI *PRESERVE_DEPENDENCY)(PDEVICE_OBJECT, PCUNICODE_STRING, ULONG);
typedef NTSTATUS (NTAPI *PRESOLVE_DEPENDENCY)(PCUNICODE_STRING, PDEVICE_OBJECT);
typedef NTSTATUS (NTAPI *PTEST_DEPENDENCY)(PDEVICE_OBJECT, PDEVICE_OBJECT, PULONG, PULONG);

/* A name answered once stays answered, so every run reserves a name of its own */
static WCHAR ProviderNameBuffer[48];
static UNICODE_STRING ProviderName;

/* Kept across the two kernel halves of the test; the device node keeps its PDO while it is disabled */
static PDEVICE_OBJECT DependentPdo;

static
PVOID
Routine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

START_TEST(IoStartDependencyReserve)
{
    PRESERVE_DEPENDENCY pReserve = Routine(L"IoReserveDependency");
    PTEST_DEPENDENCY pTest = Routine(L"IoTestDependency");
    PDEVICE_OBJECT Fdo, Pdo;
    ULONG Path = 0xA5, Types = 0xA5;

    if (!pReserve || !pTest)
    {
        skip(FALSE, "dependency routines missing\n");
        return;
    }

    Fdo = KmtPoFxAcquireDevice(&Pdo);
    ok(Fdo != NULL, "the test device did not start\n");
    if (Fdo == NULL)
        return;

    RtlInitEmptyUnicodeString(&ProviderName, ProviderNameBuffer, sizeof(ProviderNameBuffer));
    ok_eq_hex(RtlUnicodeStringPrintf(&ProviderName, L"KmtStartProvider%I64x", KeQueryInterruptTime()), STATUS_SUCCESS);

    ok_eq_hex(pReserve(Pdo, &ProviderName, 2), STATUS_SUCCESS);
    ok_eq_hex(pTest(Pdo, KmtDriverObject->DeviceObject, &Path, &Types), STATUS_SUCCESS);
    ok_eq_ulong(Path, 0UL);
    ok_eq_ulong(Types, 0UL);

    DependentPdo = Pdo;
    KmtPoFxClearStarted();
    KmtPoFxReleaseDevice(Fdo);
}

START_TEST(IoStartDependencyResolve)
{
    PRESOLVE_DEPENDENCY pResolve = Routine(L"IoResolveDependency");
    PTEST_DEPENDENCY pTest = Routine(L"IoTestDependency");
    PDEVICE_OBJECT Fdo, Pdo;
    ULONG Path = 0xA5, Types = 0xA5;

    if (!pResolve || !pTest || DependentPdo == NULL)
    {
        skip(FALSE, "dependency routines missing or nothing was reserved\n");
        return;
    }

    ok_eq_bool(KmtPoFxIsStarted(), FALSE);

    ok_eq_hex(pResolve(&ProviderName, KmtDriverObject->DeviceObject), STATUS_SUCCESS);

    Fdo = KmtPoFxAcquireDevice(&Pdo);
    ok(Fdo != NULL, "the device did not start once its provider was known\n");
    if (Fdo == NULL)
        return;

    ok_eq_pointer(Pdo, DependentPdo);
    ok_eq_hex(pTest(Pdo, KmtDriverObject->DeviceObject, &Path, &Types), STATUS_SUCCESS);
    ok_eq_ulong(Path, 1UL);
    ok_eq_ulong(Types, 2UL);

    KmtPoFxReleaseDevice(Fdo);
}
