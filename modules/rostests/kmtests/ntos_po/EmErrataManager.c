/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Errata manager client and provider behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef enum { TEST_STATE_FALSE, TEST_STATE_UNKNOWN, TEST_STATE_TRUE } TEST_RULE_STATE;

typedef struct _TEST_ENTRY_DATA { PVOID Data; ULONG DataLength; } TEST_ENTRY_DATA, *PTEST_ENTRY_DATA;
typedef struct _TEST_ENTRY_REGISTRATION { LPCGUID EntryGuid; PVOID LazyEntryCallback; PVOID LazyCallbackContext; } TEST_ENTRY_REGISTRATION;
typedef struct _TEST_CALLBACK_REGISTRATION { LPCGUID CallbackGuid; PVOID CallbackFunction; PVOID Context; } TEST_CALLBACK_REGISTRATION;
typedef struct _TEST_NOTIFICATION_REGISTRATION { LPCGUID RuleId; PVOID RuleNotifyCallback; PVOID Context; } TEST_NOTIFICATION_REGISTRATION;

typedef NTSTATUS (NTAPI *PQUERY)(LPCGUID, TEST_RULE_STATE *);
typedef NTSTATUS (NTAPI *PEVALUATE)(LPCGUID, PTEST_ENTRY_DATA *, ULONG, TEST_RULE_STATE *);
typedef NTSTATUS (NTAPI *PPROVIDER_REGISTER)(PDRIVER_OBJECT, const TEST_ENTRY_REGISTRATION *, ULONG,
                                             const TEST_CALLBACK_REGISTRATION *, ULONG, PVOID *);
typedef VOID (NTAPI *PDEREGISTER)(PVOID);
typedef NTSTATUS (NTAPI *PREGISTER_ENTRY)(PVOID, LPCGUID, const TEST_ENTRY_DATA *, PVOID *);
typedef NTSTATUS (NTAPI *PREGISTER_NOTIFICATION)(PDRIVER_OBJECT, TEST_NOTIFICATION_REGISTRATION *, ULONG, PVOID *);

static const GUID RuleGuid = { 0x6c0f3a1e, 0x1111, 0x4a4a, { 0x91, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 } };
static const GUID EntryGuid = { 0x6c0f3a1e, 0x2222, 0x4a4a, { 0x91, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 } };
static const GUID CallbackGuid = { 0x6c0f3a1e, 0x3333, 0x4a4a, { 0x91, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 } };
static volatile LONG Notified;

static
VOID
NTAPI
Notify(
    _In_ TEST_RULE_STATE State,
    _In_ LPCGUID RuleId,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(RuleId);
    UNREFERENCED_PARAMETER(Context);
    InterlockedIncrement(&Notified);
}

static
TEST_RULE_STATE
NTAPI
Callback(
    _In_ PTEST_ENTRY_DATA *InputEntries, _In_ ULONG NumberOfEntries, _In_ PCSTR *InputStrings,
    _In_ ULONG NumberOfStrings, _In_ PULONG InputNumerics, _In_ ULONG NumberOfNumerics, _In_opt_ PVOID Context)
{
    return TEST_STATE_TRUE;
}

static PVOID Lookup(PCWSTR Routine)
{
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Routine);
    return MmGetSystemRoutineAddress(&Name);
}

START_TEST(EmErrataManager)
{
    PQUERY pQuery = Lookup(L"EmClientQueryRuleState");
    PEVALUATE pEvaluate = Lookup(L"EmClientRuleEvaluate");
    PPROVIDER_REGISTER pProviderRegister = Lookup(L"EmProviderRegister");
    PDEREGISTER pProviderDeregister = Lookup(L"EmProviderDeregister");
    PREGISTER_ENTRY pRegisterEntry = Lookup(L"EmProviderRegisterEntry");
    PDEREGISTER pDeregisterEntry = Lookup(L"EmProviderDeregisterEntry");
    PREGISTER_NOTIFICATION pRegisterNotification = Lookup(L"EmClientRuleRegisterNotification");
    PDEREGISTER pDeregisterNotification = Lookup(L"EmClientRuleDeregisterNotification");
    TEST_ENTRY_REGISTRATION EntryRegistration = { &EntryGuid, NULL, NULL };
    TEST_CALLBACK_REGISTRATION CallbackRegistration = { &CallbackGuid, (PVOID)Callback, NULL };
    TEST_NOTIFICATION_REGISTRATION NotificationRegistration = { &RuleGuid, (PVOID)Notify, (PVOID)0x55 };
    TEST_ENTRY_DATA EntryData;
    ULONG Value = 0x1234;
    TEST_RULE_STATE State;
    PVOID Provider = NULL, Entry = NULL, Notification = NULL;
    NTSTATUS Status;

    if (!pQuery || !pEvaluate || !pProviderRegister || !pProviderDeregister || !pRegisterEntry || !pDeregisterEntry ||
        !pRegisterNotification || !pDeregisterNotification)
    {
        skip(FALSE, "errata manager routines missing\n");
        return;
    }

    State = (TEST_RULE_STATE)0x55;
    Status = pQuery(&RuleGuid, &State);
    ok_eq_hex(Status, STATUS_NOT_FOUND);
    ok_eq_int(State, TEST_STATE_UNKNOWN);
    State = (TEST_RULE_STATE)0x55;
    Status = pEvaluate(&RuleGuid, NULL, 0, &State);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_int(State, 0x55);
    {
        PTEST_ENTRY_DATA Entries[1];

        EntryData.Data = &Value;
        EntryData.DataLength = sizeof(Value);
        Entries[0] = &EntryData;
        State = (TEST_RULE_STATE)0x55;
        Status = pEvaluate(&RuleGuid, Entries, 1, &State);
        ok_eq_hex(Status, STATUS_NOT_FOUND);
        ok_eq_int(State, TEST_STATE_UNKNOWN);
        State = (TEST_RULE_STATE)0x55;
        Status = pQuery(NULL, &State);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        ok_eq_int(State, 0x55);
    }

    Status = pProviderRegister(KmtDriverObject, &EntryRegistration, 1, &CallbackRegistration, 1, &Provider);
    ok_eq_hex(Status, STATUS_NOT_FOUND);
    ok_eq_pointer(Provider, NULL);
    if (NT_SUCCESS(Status))
    {
        EntryData.Data = &Value;
        EntryData.DataLength = sizeof(Value);
        Status = pRegisterEntry(Provider, &EntryGuid, &EntryData, &Entry);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            pDeregisterEntry(Entry);
        Status = pProviderRegister(KmtDriverObject, &EntryRegistration, 1, NULL, 0, &Entry);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            pProviderDeregister(Entry);
        pProviderDeregister(Provider);
    }
    Status = pProviderRegister(KmtDriverObject, NULL, 0, NULL, 0, &Provider);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Provider != NULL, "no provider handle\n");
    if (NT_SUCCESS(Status))
    {
        EntryData.Data = &Value;
        EntryData.DataLength = sizeof(Value);
        Entry = (PVOID)1;
        ok_eq_hex(pRegisterEntry(Provider, &EntryGuid, &EntryData, &Entry), STATUS_NOT_FOUND);
        ok_eq_pointer(Entry, (PVOID)1);
        pProviderDeregister(Provider);
    }
    Status = pProviderRegister(KmtDriverObject, NULL, 0, &CallbackRegistration, 1, &Provider);
    ok_eq_hex(Status, STATUS_NOT_FOUND);
    if (NT_SUCCESS(Status))
        pProviderDeregister(Provider);

    Status = pRegisterNotification(KmtDriverObject, &NotificationRegistration, 1, &Notification);
    ok_eq_hex(Status, STATUS_NOT_FOUND);
    ok_eq_pointer(Notification, NULL);
    ok_eq_long(Notified, 0L);
    if (NT_SUCCESS(Status))
        pDeregisterNotification(Notification);
    Status = pRegisterNotification(KmtDriverObject, &NotificationRegistration, 0, &Notification);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    if (NT_SUCCESS(Status))
        pDeregisterNotification(Notification);
}
