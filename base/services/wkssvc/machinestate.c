/*
 * PROJECT:     LiberNT Workstation Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Store on this computer which domain it is a member of
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lmaccess.h>
#include "joindomain.h"

#define TCPIP_PARAMETERS L"SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters"
#define TIME_PARAMETERS L"SYSTEM\\CurrentControlSet\\Services\\W32Time\\Parameters"

static WCHAR MachineSecret[] = L"$MACHINE.ACC";
static LSA_UNICODE_STRING MachineSecretName =
{
    sizeof(MachineSecret) - sizeof(WCHAR), sizeof(MachineSecret), MachineSecret
};

NET_API_STATUS
OpenJoinPolicy(
    _Out_ PLSA_HANDLE Policy)
{
    LSA_OBJECT_ATTRIBUTES Attributes = { sizeof(Attributes) };

    return LsaNtStatusToWinError(LsaOpenPolicy(NULL, &Attributes,
                                               POLICY_VIEW_LOCAL_INFORMATION | POLICY_GET_PRIVATE_INFORMATION |
                                               POLICY_TRUST_ADMIN | POLICY_CREATE_SECRET, Policy));
}

NET_API_STATUS
QueryJoinedDomain(
    _In_ LSA_HANDLE Policy,
    _Outptr_ PPOLICY_DNS_DOMAIN_INFO *Domain)
{
    return LsaNtStatusToWinError(LsaQueryInformationPolicy(Policy, PolicyDnsDomainInformation, (PVOID *)Domain));
}

static
NET_API_STATUS
SetMembership(
    _In_ WELL_KNOWN_SID_TYPE Alias,
    _In_ PSID DomainSid,
    _In_ WELL_KNOWN_SID_TYPE Group,
    _In_ BOOL Member)
{
    UCHAR AliasSid[SECURITY_MAX_SID_SIZE], GroupSid[SECURITY_MAX_SID_SIZE];
    ULONG AliasSize = sizeof(AliasSid), GroupSize = sizeof(GroupSid);
    WCHAR Name[GNLEN + 1], Domain[DNLEN + 1];
    ULONG NameLength = ARRAYSIZE(Name), DomainLength = ARRAYSIZE(Domain);
    LOCALGROUP_MEMBERS_INFO_0 Info = { GroupSid };
    NET_API_STATUS Error;
    SID_NAME_USE Use;

    if (!CreateWellKnownSid(Alias, NULL, AliasSid, &AliasSize) ||
        !CreateWellKnownSid(Group, DomainSid, GroupSid, &GroupSize) ||
        !LookupAccountSidW(NULL, AliasSid, Name, &NameLength, Domain, &DomainLength, &Use))
    {
        return GetLastError();
    }

    if (Member)
    {
        Error = NetLocalGroupAddMembers(NULL, Name, 0, (PBYTE)&Info, 1);
        return Error == ERROR_MEMBER_IN_ALIAS ? NERR_Success : Error;
    }
    Error = NetLocalGroupDelMembers(NULL, Name, 0, (PBYTE)&Info, 1);
    return Error == ERROR_MEMBER_NOT_IN_ALIAS ? NERR_Success : Error;
}

static
NET_API_STATUS
SetGroups(
    _In_ PSID DomainSid,
    _In_ BOOL Member)
{
    NET_API_STATUS Error;

    Error = SetMembership(WinBuiltinAdministratorsSid, DomainSid, WinAccountDomainAdminsSid, Member);
    if (Error == NERR_Success)
        Error = SetMembership(WinBuiltinUsersSid, DomainSid, WinAccountDomainUsersSid, Member);
    return Error;
}

static
NET_API_STATUS
SetText(
    _In_ PCWSTR Key,
    _In_ PCWSTR Value,
    _In_reads_bytes_(Length) PCWSTR Text,
    _In_ ULONG Length)
{
    WCHAR Buffer[DIRECTORY_NAME_LENGTH];

    if (Length >= sizeof(Buffer))
        return ERROR_BUFFER_OVERFLOW;
    CopyMemory(Buffer, Text, Length);
    Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, Value, REG_SZ, Buffer, Length + sizeof(WCHAR));
}

static
NET_API_STATUS
SetLogonService(
    _In_ BOOL Joined)
{
    ULONG StartType = Joined ? SERVICE_AUTO_START : SERVICE_DEMAND_START;
    NET_API_STATUS Error = NERR_Success;
    SC_HANDLE Manager, Service;
    SERVICE_STATUS Status;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!Manager)
        return GetLastError();
    Service = OpenServiceW(Manager, L"Netlogon", SERVICE_CHANGE_CONFIG | SERVICE_START | SERVICE_STOP);
    if (!Service || !ChangeServiceConfigW(Service, SERVICE_NO_CHANGE, StartType, SERVICE_NO_CHANGE,
                                          NULL, NULL, NULL, NULL, NULL, NULL, NULL))
    {
        Error = GetLastError();
    }
    if (Error == NERR_Success && !(Joined ? StartServiceW(Service, 0, NULL)
                                          : ControlService(Service, SERVICE_CONTROL_STOP, &Status)))
    {
        Error = GetLastError();
        if (Error == (Joined ? ERROR_SERVICE_ALREADY_RUNNING : ERROR_SERVICE_NOT_ACTIVE))
            Error = NERR_Success;
    }
    if (Service)
        CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
    return Error;
}

static
NET_API_STATUS
Apply(
    _In_ LSA_HANDLE Policy,
    _In_ const POLICY_DNS_DOMAIN_INFO *Old,
    _In_ const POLICY_DNS_DOMAIN_INFO *New,
    _In_opt_ PLSA_UNICODE_STRING Secret)
{
    PCWSTR TimeSource = New->Sid ? L"NT5DS" : L"NTP";
    NET_API_STATUS Error;
    NTSTATUS Status;

    Status = LsaStorePrivateData(Policy, &MachineSecretName, Secret);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND && !Secret)
        Status = STATUS_SUCCESS;
    if (NT_SUCCESS(Status))
        Status = LsaSetInformationPolicy(Policy, PolicyDnsDomainInformation, (PVOID)New);
    Error = LsaNtStatusToWinError(Status);
    if (Error == NERR_Success && Old->Sid && (!New->Sid || !EqualSid(Old->Sid, New->Sid)))
        Error = SetGroups(Old->Sid, FALSE);
    if (Error == NERR_Success && New->Sid)
        Error = SetGroups(New->Sid, TRUE);
    if (Error == NERR_Success)
        Error = SetText(TCPIP_PARAMETERS, L"NV Domain", New->DnsDomainName.Buffer, New->DnsDomainName.Length);
    if (Error == NERR_Success && New->Sid)
        Error = SetText(TCPIP_PARAMETERS, L"Domain", New->DnsDomainName.Buffer, New->DnsDomainName.Length);
    if (Error == NERR_Success)
        Error = SetText(TIME_PARAMETERS, L"Type", TimeSource, (ULONG)(wcslen(TimeSource) * sizeof(WCHAR)));
    if (Error == NERR_Success)
        Error = SetLogonService(New->Sid != NULL);
    return Error;
}

NET_API_STATUS
SetJoinedDomain(
    _In_ LSA_HANDLE Policy,
    _In_ const POLICY_DNS_DOMAIN_INFO *Current,
    _In_ const POLICY_DNS_DOMAIN_INFO *New,
    _In_opt_ PCWSTR MachinePassword)
{
    PLSA_UNICODE_STRING OldSecret = NULL;
    LSA_UNICODE_STRING Secret;
    NET_API_STATUS Error;
    NTSTATUS Status;

    Status = LsaRetrievePrivateData(Policy, &MachineSecretName, &OldSecret);
    if (!NT_SUCCESS(Status) && Status != STATUS_OBJECT_NAME_NOT_FOUND)
        return LsaNtStatusToWinError(Status);

    if (MachinePassword)
        RtlInitUnicodeString(&Secret, MachinePassword);
    Error = Apply(Policy, Current, New, MachinePassword ? &Secret : NULL);
    if (Error != NERR_Success)
        Apply(Policy, New, Current, OldSecret);

    if (OldSecret)
    {
        if (OldSecret->Buffer)
            SecureZeroMemory(OldSecret->Buffer, OldSecret->Length);
        LsaFreeMemory(OldSecret);
    }
    return Error;
}
