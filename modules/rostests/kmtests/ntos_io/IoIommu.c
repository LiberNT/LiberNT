/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DMA IOMMU interface parity tests with and without a hardware provider
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include <kmt_test.h>

/* A translated domain needs an IOMMU that is in use; every interface version gives the same answer */
static
VOID
CheckTranslatedDomain(
    _In_ NTSTATUS Status,
    _In_ PIOMMU_DMA_DOMAIN Domain,
    _In_ PIOMMU_DOMAIN_DELETE DeleteDomain,
    _In_ BOOLEAN Remapping)
{
    ok_eq_hex(Status, Remapping ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER);
    if (NT_SUCCESS(Status))
    {
        ok(Domain != NULL && Domain != (PIOMMU_DMA_DOMAIN)(ULONG_PTR)0xA5A5A5A5, "Domain = %p\n", Domain);
        ok_eq_hex(DeleteDomain(Domain), STATUS_SUCCESS);
        return;
    }
    ok_eq_pointer(Domain, (PIOMMU_DMA_DOMAIN)(ULONG_PTR)0xA5A5A5A5);
}

START_TEST(IoIommu)
{
    IOMMU_DMA_DOMAIN_CREATION_FLAGS DomainFlags = {0};
    DMA_IOMMU_INTERFACE LegacyInterface;
    DMA_IOMMU_INTERFACE_EX Interface;
    PIOMMU_SET_DEVICE_FAULT_REPORTING_EX FaultReporting;
    PIOMMU_DMA_DOMAIN Domain;
    PVOID *Routines;
    NTSTATUS Status;
    BOOLEAN Remapping = FALSE;
    ULONG Index;
    ULONG Version;

    RtlFillMemory(&LegacyInterface, sizeof(LegacyInterface), 0xA5);
    Status = IoGetIommuInterface(1, &LegacyInterface);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(LegacyInterface.Version, 1);
        Routines = (PVOID *)&LegacyInterface.CreateDomain;
        for (Index = 0; Index != 13; Index++)
            ok(Routines[Index] != NULL,
               "legacy IOMMU routine[%lu] is NULL\n", Index);
    }

    RtlFillMemory(&LegacyInterface, sizeof(LegacyInterface), 0xA5);
    Status = IoGetIommuInterface(0, &LegacyInterface);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_1);
    ok_eq_ulong(LegacyInterface.Version, 0xA5A5A5A5);

    RtlFillMemory(&Interface, sizeof(Interface), 0xA5);
    Status = IoGetIommuInterfaceEx(1, 0, &Interface);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_size(Interface.Size, FIELD_OFFSET(DMA_IOMMU_INTERFACE_EX, V1) + sizeof(Interface.V1));
        ok_eq_ulong(Interface.Version, 1);
        Routines = (PVOID *)&Interface.V1;
        for (Index = 0; Index != 13; Index++)
            ok(Routines[Index] != NULL,
               "IOMMU routine[%lu] is NULL\n", Index);

        Domain = (PIOMMU_DMA_DOMAIN)(ULONG_PTR)0xA5A5A5A5;
        Status = Interface.V1.CreateDomain(TRUE, &Domain);
        Remapping = NT_SUCCESS(Status);
        CheckTranslatedDomain(Status, Domain, Interface.V1.DeleteDomain, Remapping);

        Domain = (PIOMMU_DMA_DOMAIN)(ULONG_PTR)0xA5A5A5A5;
        Status = Interface.V1.CreateDomain(FALSE, &Domain);
        ok_eq_hex(Status, STATUS_NOT_SUPPORTED);
        ok_eq_pointer(Domain,
                      (PIOMMU_DMA_DOMAIN)(ULONG_PTR)0xA5A5A5A5);
    }

    for (Version = 0; Version <= 4; Version++)
    {
        if (Version == 1)
            continue;

        RtlFillMemory(&Interface, sizeof(Interface), 0xA5);
        Status = IoGetIommuInterfaceEx(Version, 0, &Interface);
        if ((Version == 0) || (Version == 4))
        {
            ok_eq_hex(Status, STATUS_INVALID_PARAMETER_1);
            ok_eq_size(Interface.Size,
                       (SIZE_T)0xA5A5A5A5A5A5A5A5ULL);
            continue;
        }

        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_size(Interface.Size, Version == 2 ? FIELD_OFFSET(DMA_IOMMU_INTERFACE_EX, V2) + sizeof(Interface.V2) :
                                                  FIELD_OFFSET(DMA_IOMMU_INTERFACE_EX, V3) + sizeof(Interface.V3));
        ok_eq_ulong(Interface.Version, Version);

        Routines = Version == 2 ? (PVOID *)&Interface.V2 :
                                  (PVOID *)&Interface.V3;
        for (Index = 0; Index != (Version == 2 ? 22 : 27); Index++)
            ok(Routines[Index] != NULL,
               "IOMMU V%lu routine[%lu] is NULL\n", Version, Index);

        Domain = (PIOMMU_DMA_DOMAIN)(ULONG_PTR)0xA5A5A5A5;
        if (Version == 2)
        {
            Status = Interface.V2.CreateDomainEx(DomainTypeTranslate,
                                                 DomainFlags,
                                                 NULL,
                                                 NULL,
                                                 &Domain);
        }
        else
        {
            Status = Interface.V3.CreateDomainEx(DomainTypeTranslate,
                                                 DomainFlags,
                                                 NULL,
                                                 NULL,
                                                 &Domain);
        }
        CheckTranslatedDomain(Status, Domain,
                              Version == 2 ? Interface.V2.DeleteDomain : Interface.V3.DeleteDomain, Remapping);

        Domain = (PIOMMU_DMA_DOMAIN)(ULONG_PTR)0xA5A5A5A5;
        if (Version == 2)
        {
            Status = Interface.V2.CreateDomainEx(DomainTypeUnmanaged,
                                                 DomainFlags,
                                                 NULL,
                                                 NULL,
                                                 &Domain);
        }
        else
        {
            Status = Interface.V3.CreateDomainEx(DomainTypeUnmanaged,
                                                 DomainFlags,
                                                 NULL,
                                                 NULL,
                                                 &Domain);
        }
        ok_eq_hex(Status, STATUS_NOT_SUPPORTED);
        ok_eq_pointer(Domain,
                      (PIOMMU_DMA_DOMAIN)(ULONG_PTR)0xA5A5A5A5);

        FaultReporting = Version == 2 ? Interface.V2.SetDeviceFaultReportingEx : Interface.V3.SetDeviceFaultReportingEx;
        ok_eq_hex(FaultReporting(NULL, 0, FALSE, NULL), STATUS_NOT_IMPLEMENTED);
        ok_eq_hex(FaultReporting(NULL, 0, TRUE, NULL), STATUS_NOT_IMPLEMENTED);
    }

    RtlFillMemory(&Interface, sizeof(Interface), 0xA5);
    Status = IoGetIommuInterfaceEx(1, 1, &Interface);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER_3);
    ok_eq_size(Interface.Size, (SIZE_T)0xA5A5A5A5A5A5A5A5ULL);
}
