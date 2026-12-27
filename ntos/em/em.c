/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Errata manager clients and providers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define EMP_PROVIDER_TAG 'rPmE'

/*
 * FIXME: there is no errata database, so no rule, entry or callback is known:
 * every rule is unknown and only a provider that declares nothing registers.
 */

typedef struct _EMP_PROVIDER
{
    PDRIVER_OBJECT DriverObject;
} EMP_PROVIDER, *PEMP_PROVIDER;

NTSTATUS
NTAPI
EmProviderRegister(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_reads_opt_(NumberOfEntry) PCEM_ENTRY_REGISTRATION EntryRegistration,
    _In_ ULONG NumberOfEntry,
    _In_reads_opt_(NumberOfCallback) PCEM_CALLBACK_REGISTRATION CallbackRegistration,
    _In_ ULONG NumberOfCallback,
    _Out_ PVOID *ProviderHandle)
{
    PEMP_PROVIDER Provider;

    PAGED_CODE();

    if ((NumberOfEntry != 0 && EntryRegistration == NULL) || (NumberOfCallback != 0 && CallbackRegistration == NULL))
        return STATUS_INVALID_PARAMETER;

    if (NumberOfEntry != 0 || NumberOfCallback != 0)
        return STATUS_NOT_FOUND;

    Provider = ExAllocatePool2(POOL_FLAG_PAGED, sizeof(*Provider), EMP_PROVIDER_TAG);
    if (Provider == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Provider->DriverObject = DriverObject;
    *ProviderHandle = Provider;
    return STATUS_SUCCESS;
}

VOID
NTAPI
EmProviderDeregister(
    _In_ PVOID ProviderHandle)
{
    PAGED_CODE();
    ASSERT(ProviderHandle != NULL);

    ExFreePoolWithTag(ProviderHandle, EMP_PROVIDER_TAG);
}

NTSTATUS
NTAPI
EmProviderRegisterEntry(
    _In_ PVOID ProviderHandle,
    _In_ LPCGUID EntryId,
    _In_ PCEM_ENTRY_DATA EntryData,
    _Out_ PVOID *EntryHandle)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(EntryHandle);

    if (ProviderHandle == NULL || EntryId == NULL || EntryData == NULL)
        return STATUS_INVALID_PARAMETER;

    return STATUS_NOT_FOUND;
}

VOID
NTAPI
EmProviderDeregisterEntry(
    _In_ PVOID EntryHandle)
{
    PAGED_CODE();

    /* No entry can have been registered, so there is no handle to take back */
    ASSERT(EntryHandle == NULL);
}

NTSTATUS
NTAPI
EmClientQueryRuleState(
    _In_ LPCGUID RuleId,
    _Out_ PEM_RULE_STATE State)
{
    PAGED_CODE();

    if (RuleId == NULL || State == NULL)
        return STATUS_INVALID_PARAMETER;

    *State = STATE_UNKNOWN;
    return STATUS_NOT_FOUND;
}

NTSTATUS
NTAPI
EmClientRuleEvaluate(
    _In_ LPCGUID RuleId,
    _In_reads_(NumberOfEntries) EM_ENTRY_DATA **InputEntries,
    _In_ ULONG NumberOfEntries,
    _Out_ PEM_RULE_STATE State)
{
    PAGED_CODE();

    if (RuleId == NULL || InputEntries == NULL || NumberOfEntries == 0 || State == NULL)
        return STATUS_INVALID_PARAMETER;

    *State = STATE_UNKNOWN;
    return STATUS_NOT_FOUND;
}

NTSTATUS
NTAPI
EmClientRuleRegisterNotification(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_reads_(NumberOfNotificatoinRegistration) PEM_CLIENT_NOTIFICATION_REGISTRATION RuleNotificationsRegistration,
    _In_ ULONG NumberOfNotificatoinRegistration,
    _Out_ PVOID *NotificationHandle)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(NotificationHandle);

    if (RuleNotificationsRegistration == NULL || NumberOfNotificatoinRegistration == 0)
        return STATUS_INVALID_PARAMETER;

    return STATUS_NOT_FOUND;
}

VOID
NTAPI
EmClientRuleDeregisterNotification(
    _In_ PVOID NotificationHandle)
{
    PAGED_CODE();

    /* No notification can have been registered, so there is no handle to take back */
    ASSERT(NotificationHandle == NULL);
}
