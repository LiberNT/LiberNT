/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Join the domain named in the JOINTEST_DOMAIN environment variable and leave it again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <winsock2.h>
#include <ntstatus.h>
#include <lm.h>
#include <lmjoin.h>
#include <ntsecapi.h>
#include <winldap.h>
#include <dsgetdc.h>
#include <rpc.h>
#include <strsafe.h>

#define NAME_LENGTH 256
#define TCPIP_PARAMETERS L"SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters"
#define JOIN_AND_CREATE (NETSETUP_JOIN_DOMAIN | NETSETUP_ACCT_CREATE)

static WCHAR Domain[NAME_LENGTH], User[NAME_LENGTH], Password[NAME_LENGTH];
static WCHAR ComputerName[NAME_LENGTH], FlatDomain[NAME_LENGTH], DomainDn[NAME_LENGTH];
static UCHAR DomainSid[SECURITY_MAX_SID_SIZE];

static
VOID
CheckText(
    _In_ PCSTR Label,
    _In_ PCWSTR Key,
    _In_ PCWSTR Value,
    _In_ PCWSTR Expected)
{
    WCHAR Text[NAME_LENGTH] = L"?";
    ULONG Size = sizeof(Text);
    LONG Error = RegGetValueW(HKEY_LOCAL_MACHINE, Key, Value, RRF_RT_REG_SZ, NULL, Text, &Size);

    ok(Error == ERROR_SUCCESS, "%s: reading %ls: %ld\n", Label, Value, Error);
    ok(!_wcsicmp(Text, Expected), "%s: %ls is %ls, expected %ls\n", Label, Value, Text, Expected);
}

static
BOOL
IsMember(
    _In_ WELL_KNOWN_SID_TYPE Alias,
    _In_ WELL_KNOWN_SID_TYPE Group)
{
    UCHAR AliasSid[SECURITY_MAX_SID_SIZE], GroupSid[SECURITY_MAX_SID_SIZE];
    ULONG AliasSize = sizeof(AliasSid), GroupSize = sizeof(GroupSid);
    WCHAR Name[GNLEN + 1], Reference[NAME_LENGTH];
    ULONG NameLength = ARRAYSIZE(Name), ReferenceLength = ARRAYSIZE(Reference), Count = 0, Total, Index;
    PLOCALGROUP_MEMBERS_INFO_0 Members = NULL;
    BOOL Found = FALSE;
    SID_NAME_USE Use;
    NET_API_STATUS Error;

    ok(CreateWellKnownSid(Alias, NULL, AliasSid, &AliasSize) &&
       CreateWellKnownSid(Group, DomainSid, GroupSid, &GroupSize) &&
       LookupAccountSidW(NULL, AliasSid, Name, &NameLength, Reference, &ReferenceLength, &Use),
       "got %lu\n", GetLastError());
    Error = NetLocalGroupGetMembers(NULL, Name, 0, (PBYTE *)&Members, MAX_PREFERRED_LENGTH, &Count, &Total, NULL);
    ok(Error == NERR_Success, "%ls: got %lu\n", Name, Error);
    for (Index = 0; Index < Count; Index++)
        Found = Found || EqualSid(Members[Index].lgrmi0_sid, GroupSid);
    if (Members)
        NetApiBufferFree(Members);
    return Found;
}

static
VOID
CheckPolicy(
    _In_ PCSTR Label,
    _In_ BOOL Joined)
{
    static WCHAR SecretName[] = L"$MACHINE.ACC";
    LSA_UNICODE_STRING Name = { sizeof(SecretName) - sizeof(WCHAR), sizeof(SecretName), SecretName };
    LSA_OBJECT_ATTRIBUTES Attributes = { 0 };
    PLSA_UNICODE_STRING Secret = NULL;
    PPOLICY_DNS_DOMAIN_INFO Info;
    static const GUID NoGuid;
    LSA_HANDLE Policy;
    NTSTATUS Status;

    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_VIEW_LOCAL_INFORMATION | POLICY_GET_PRIVATE_INFORMATION, &Policy);
    ok(Status == STATUS_SUCCESS, "%s: got 0x%lx\n", Label, Status);
    if (Status != STATUS_SUCCESS)
        return;

    Status = LsaQueryInformationPolicy(Policy, PolicyDnsDomainInformation, (PVOID *)&Info);
    ok(Status == STATUS_SUCCESS, "%s: got 0x%lx\n", Label, Status);
    if (Status == STATUS_SUCCESS)
    {
        ok((Info->Sid != NULL) == Joined, "%s: SID %p\n", Label, Info->Sid);
        ok(!IsEqualGUID(&Info->DomainGuid, &NoGuid) == Joined, "%s: GUID %08lx\n", Label, Info->DomainGuid.Data1);
        ok(Joined ? Info->DnsDomainName.Length == wcslen(Domain) * sizeof(WCHAR) &&
                    !_wcsnicmp(Info->DnsDomainName.Buffer, Domain, wcslen(Domain))
                  : Info->DnsDomainName.Length == 0,
           "%s: DNS name %.*ls\n", Label, Info->DnsDomainName.Length / 2, Info->DnsDomainName.Buffer);
        ok((Info->DnsForestName.Length != 0) == Joined, "%s: forest name %u\n", Label, Info->DnsForestName.Length);
        if (Info->Sid)
        {
            CopySid(sizeof(DomainSid), DomainSid, Info->Sid);
            StringCchCopyNW(FlatDomain, ARRAYSIZE(FlatDomain), Info->Name.Buffer, Info->Name.Length / sizeof(WCHAR));
        }
        LsaFreeMemory(Info);
    }

    Status = LsaRetrievePrivateData(Policy, &Name, &Secret);
    ok(Status == (Joined ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND), "%s: secret 0x%lx\n", Label, Status);
    if (Status == STATUS_SUCCESS)
    {
        ok(Secret->Length > 0, "%s: empty secret\n", Label);
        LsaFreeMemory(Secret);
    }
    LsaClose(Policy);
}

static
VOID
WaitForState(
    _In_ PCSTR Label,
    _In_ SC_HANDLE Service,
    _In_ ULONG Pending,
    _In_ ULONG Expected)
{
    SERVICE_STATUS Status = { 0 };

    do
    {
        if (!QueryServiceStatus(Service, &Status))
            break;
    } while (Status.dwCurrentState == Pending);
    ok(Status.dwCurrentState == Expected, "%s: Netlogon state %lu, expected %lu, exit code %lu\n",
       Label, Status.dwCurrentState, Expected, Status.dwWin32ExitCode);
}

static
VOID
CheckLogonService(
    _In_ PCSTR Label,
    _In_ BOOL Joined)
{
    SC_HANDLE Manager, Service;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    Service = OpenServiceW(Manager, L"Netlogon", SERVICE_QUERY_STATUS);
    WaitForState(Label, Service, Joined ? SERVICE_START_PENDING : SERVICE_STOP_PENDING,
                 Joined ? SERVICE_RUNNING : SERVICE_STOPPED);
    CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
}

static
VOID
CheckComputer(
    _In_ PCSTR Label,
    _In_ BOOL Joined)
{
    NETSETUP_JOIN_STATUS Type = NetSetupUnknownStatus;
    ULONG Start = 0, Size = sizeof(Start);
    NET_API_STATUS Error;
    PWSTR Name = NULL;

    CheckPolicy(Label, Joined);
    Error = NetGetJoinInformation(NULL, &Name, &Type);
    ok(Error == NERR_Success, "%s: got %lu\n", Label, Error);
    ok(Type == (Joined ? NetSetupDomainName : NetSetupWorkgroupName), "%s: type %d\n", Label, Type);
    ok(Name && !wcscmp(Name, FlatDomain), "%s: name %ls\n", Label, Name ? Name : L"(null)");
    if (Name)
        NetApiBufferFree(Name);

    ok(IsMember(WinBuiltinAdministratorsSid, WinAccountDomainAdminsSid) == Joined, "%s: Domain Admins\n", Label);
    ok(IsMember(WinBuiltinUsersSid, WinAccountDomainUsersSid) == Joined, "%s: Domain Users\n", Label);
    CheckText(Label, TCPIP_PARAMETERS, L"NV Domain", Joined ? Domain : L"");
    CheckText(Label, TCPIP_PARAMETERS, L"Domain", Domain);
    CheckText(Label, L"SYSTEM\\CurrentControlSet\\Services\\W32Time\\Parameters", L"Type", Joined ? L"NT5DS" : L"NTP");
    Error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\Netlogon", L"Start",
                         RRF_RT_REG_DWORD, NULL, &Start, &Size);
    ok(Error == ERROR_SUCCESS, "%s: got %lu\n", Label, Error);
    ok(Start == (Joined ? SERVICE_AUTO_START : SERVICE_DEMAND_START), "%s: Netlogon start %lu\n", Label, Start);
    CheckLogonService(Label, Joined);
}

static
LDAP *
Connect(VOID)
{
    PWSTR Attributes[] = { L"defaultNamingContext", NULL }, *Values;
    SEC_WINNT_AUTH_IDENTITY_W Identity = { 0 };
    ULONG Version = LDAP_VERSION3, Error;
    LDAPMessage *Result = NULL;
    LDAP *Session;

    Session = ldap_initW(Domain, LDAP_PORT);
    if (!Session)
        return NULL;
    Identity.User = User;
    Identity.UserLength = (ULONG)wcslen(User);
    Identity.Domain = Domain;
    Identity.DomainLength = (ULONG)wcslen(Domain);
    Identity.Password = Password;
    Identity.PasswordLength = (ULONG)wcslen(Password);
    Identity.Flags = SEC_WINNT_AUTH_IDENTITY_UNICODE;
    ldap_set_optionW(Session, LDAP_OPT_PROTOCOL_VERSION, &Version);
    ldap_set_optionW(Session, LDAP_OPT_REFERRALS, LDAP_OPT_OFF);
    Error = ldap_bind_sW(Session, NULL, (PWSTR)&Identity, LDAP_AUTH_NEGOTIATE);
    if (Error == LDAP_SUCCESS)
        Error = ldap_search_sW(Session, L"", LDAP_SCOPE_BASE, L"(objectClass=*)", Attributes, FALSE, &Result);
    ok(Error == LDAP_SUCCESS, "directory: %lu\n", Error);
    if (Error == LDAP_SUCCESS)
    {
        Values = ldap_get_valuesW(Session, ldap_first_entry(Session, Result), Attributes[0]);
        if (Values)
        {
            StringCchCopyW(DomainDn, ARRAYSIZE(DomainDn), Values[0]);
            ldap_value_freeW(Values);
        }
        ldap_msgfree(Result);
        return Session;
    }
    ldap_unbind(Session);
    return NULL;
}

static
VOID
CheckAccount(
    _In_ PCSTR Label,
    _In_ PCWSTR ExpectedControl)
{
    PWSTR Attributes[] = { L"userAccountControl", L"dNSHostName", L"servicePrincipalName", NULL };
    PWSTR *Control, *Host, *Names;
    WCHAR Filter[NAME_LENGTH + 32], ExpectedHost[2 * NAME_LENGTH];
    LDAPMessage *Result = NULL, *Entry;
    LDAP *Session = Connect();
    ULONG Error;

    if (!Session)
        return;
    StringCchPrintfW(Filter, ARRAYSIZE(Filter), L"(sAMAccountName=%ls$)", ComputerName);
    StringCchPrintfW(ExpectedHost, ARRAYSIZE(ExpectedHost), L"%ls.%ls", ComputerName, Domain);
    Error = ldap_search_sW(Session, DomainDn, LDAP_SCOPE_SUBTREE, Filter, Attributes, FALSE, &Result);
    ok(Error == LDAP_SUCCESS, "%s: got %lu\n", Label, Error);
    Entry = Error == LDAP_SUCCESS ? ldap_first_entry(Session, Result) : NULL;
    ok(Entry != NULL, "%s: no account\n", Label);
    if (Entry)
    {
        Control = ldap_get_valuesW(Session, Entry, Attributes[0]);
        Host = ldap_get_valuesW(Session, Entry, Attributes[1]);
        Names = ldap_get_valuesW(Session, Entry, Attributes[2]);
        ok(Control && !wcscmp(Control[0], ExpectedControl), "%s: control %ls\n", Label, Control ? Control[0] : L"");
        ok(Host && !_wcsicmp(Host[0], ExpectedHost), "%s: host %ls\n", Label, Host ? Host[0] : L"(null)");
        ok(ldap_count_valuesW(Names) == 4, "%s: %lu names\n", Label, ldap_count_valuesW(Names));
        ldap_value_freeW(Control);
        ldap_value_freeW(Host);
        ldap_value_freeW(Names);
    }
    if (Result)
        ldap_msgfree(Result);
    ldap_unbind(Session);
}

static
VOID
DeleteAccount(VOID)
{
    WCHAR Dn[2 * NAME_LENGTH];
    LDAP *Session = Connect();
    ULONG Error;

    if (!Session)
        return;
    StringCchPrintfW(Dn, ARRAYSIZE(Dn), L"CN=%ls,CN=Computers,%ls", ComputerName, DomainDn);
    Error = ldap_delete_sW(Session, Dn);
    ok(Error == LDAP_SUCCESS || Error == LDAP_NO_SUCH_OBJECT, "deleting the account: %lu\n", Error);
    ldap_unbind(Session);
}

static
VOID
Join(
    _In_ PCSTR Label,
    _In_ PCWSTR Name,
    _In_opt_ PCWSTR Unit,
    _In_opt_ PCWSTR Account,
    _In_opt_ PCWSTR Secret,
    _In_ ULONG Options,
    _In_ NET_API_STATUS Expected)
{
    NET_API_STATUS Error = NetJoinDomain(NULL, Name, Unit, Account, Secret, Options);

    ok(Error == Expected, "%s: got %lu, expected %lu\n", Label, Error, Expected);
    if (Error == NERR_Success && Expected != NERR_Success && Expected != NERR_SetupAlreadyJoined)
        NetUnjoinDomain(NULL, NULL, NULL, 0);
}

static
VOID
Leave(
    _In_ PCSTR Label,
    _In_opt_ PCWSTR Account,
    _In_opt_ PCWSTR Secret,
    _In_ ULONG Options,
    _In_ NET_API_STATUS Expected)
{
    NET_API_STATUS Error = NetUnjoinDomain(NULL, Account, Secret, Options);

    ok(Error == Expected, "%s: got %lu, expected %lu\n", Label, Error, Expected);
}

static
VOID
TestFailures(
    _In_ PCWSTR Account)
{
    WCHAR Unit[2 * NAME_LENGTH];

    Join("wrong password", Domain, NULL, Account, L"wrong", JOIN_AND_CREATE, ERROR_LOGON_FAILURE);
    Join("no account name", Domain, NULL, NULL, NULL, JOIN_AND_CREATE, ERROR_LOGON_FAILURE);
    Join("no password", Domain, NULL, Account, NULL, JOIN_AND_CREATE, ERROR_LOGON_FAILURE);
    Join("empty account name", Domain, NULL, L"", Password, JOIN_AND_CREATE, ERROR_BAD_USERNAME);
    Join("no computer account", Domain, NULL, Account, Password, NETSETUP_JOIN_DOMAIN, ERROR_NONE_MAPPED);
    Join("bad unit", Domain, L"nosuch", Account, Password, JOIN_AND_CREATE, ERROR_INVALID_PARAMETER);
    Join("empty unit", Domain, L"", Account, Password, JOIN_AND_CREATE, ERROR_INVALID_PARAMETER);
    StringCchPrintfW(Unit, ARRAYSIZE(Unit), L"OU=nosuch,%ls", DomainDn);
    Join("unknown unit", Domain, Unit, Account, Password, JOIN_AND_CREATE, ERROR_FILE_NOT_FOUND);
}

static
VOID
TestJoined(
    _In_ PCWSTR Account)
{
    ULONG Bit;

    Join("again", Domain, NULL, Account, Password, JOIN_AND_CREATE, NERR_SetupAlreadyJoined);
    Join("bad name while joined", L"a b", NULL, Account, Password, JOIN_AND_CREATE, NERR_SetupAlreadyJoined);
    Join("workgroup while joined", L"WORKGROUP", NULL, NULL, NULL, 0, NERR_SetupAlreadyJoined);
    Leave("wrong password", Account, L"wrong", NETSETUP_ACCT_DELETE, ERROR_ACCESS_DENIED);
    Leave("no account name", NULL, NULL, NETSETUP_ACCT_DELETE, ERROR_ACCESS_DENIED);
    for (Bit = 0; Bit < 32; Bit++)
    {
        if (!((1u << Bit) & (NETSETUP_ACCT_DELETE | NETSETUP_JOIN_DC_ACCOUNT | NETSETUP_IGNORE_UNSUPPORTED_FLAGS)))
            Leave("bad option", NULL, NULL, 1u << Bit, ERROR_INVALID_FLAGS);
    }
    CheckComputer("still joined", TRUE);
}

static
VOID
CheckInBuffer(
    _In_ PCSTR Label,
    _In_ PVOID Buffer,
    _In_opt_ PCWSTR Text)
{
    ULONG_PTR Start = (ULONG_PTR)Buffer;
    DWORD Size = 0;

    ok(NetApiBufferSize(Buffer, &Size) == NERR_Success, "%s: no size\n", Label);
    ok(!Text || ((ULONG_PTR)Text >= Start && (ULONG_PTR)(Text + wcslen(Text) + 1) <= Start + Size),
       "%s: %ls is outside of the buffer\n", Label, Text);
}

static
VOID
CheckController(
    _In_ PCSTR Label,
    _In_opt_ PCWSTR Name,
    _In_ ULONG Flags,
    _In_ PCWSTR ExpectedDomain)
{
    PDOMAIN_CONTROLLER_INFOW Info = NULL;
    DWORD Error = DsGetDcNameW(NULL, Name, NULL, NULL, Flags, &Info);

    ok(Error == ERROR_SUCCESS, "%s: got %lu\n", Label, Error);
    if (Error != ERROR_SUCCESS)
        return;
    ok(!_wcsicmp(Info->DomainName, ExpectedDomain), "%s: domain %ls\n", Label, Info->DomainName);
    ok(!wcsncmp(Info->DomainControllerName, L"\\\\", 2), "%s: controller %ls\n", Label, Info->DomainControllerName);
    CheckInBuffer(Label, Info, Info->DomainControllerName);
    CheckInBuffer(Label, Info, Info->DomainControllerAddress);
    CheckInBuffer(Label, Info, Info->DomainName);
    CheckInBuffer(Label, Info, Info->DnsForestName);
    CheckInBuffer(Label, Info, Info->DcSiteName);
    CheckInBuffer(Label, Info, Info->ClientSiteName);
    NetApiBufferFree(Info);
}

static
VOID
CheckControllers(
    _In_ PCSTR Label)
{
    CheckController(Label, Domain, 0, Domain);
    CheckController(Label, Domain, DS_FORCE_REDISCOVERY | DS_RETURN_FLAT_NAME, FlatDomain);
    CheckController(Label, FlatDomain, DS_RETURN_DNS_NAME, Domain);
    CheckController(Label, FlatDomain, DS_FORCE_REDISCOVERY, FlatDomain);
    CheckController(Label, FlatDomain, DS_FORCE_REDISCOVERY | DS_IS_FLAT_NAME | DS_RETURN_DNS_NAME, Domain);
    CheckController(Label, NULL, DS_RETURN_DNS_NAME, Domain);
    CheckController(Label, NULL, DS_RETURN_FLAT_NAME, FlatDomain);
    CheckController(Label, L"", DS_FORCE_REDISCOVERY | DS_RETURN_DNS_NAME, Domain);
}

static
VOID
CheckControllerName(
    _In_ PCSTR Label,
    _In_ NET_API_STATUS Error,
    _In_opt_ PWSTR Name,
    _In_ NET_API_STATUS ExpectedError,
    _In_ PCWSTR ExpectedName)
{
    ok(Error == ExpectedError, "%s: got %lu, expected %lu\n", Label, Error, ExpectedError);
    if (Error == NERR_Success)
    {
        ok(Name && !_wcsicmp(Name, ExpectedName), "%s: name %ls\n", Label, Name ? Name : L"(null)");
        NetApiBufferFree(Name);
    }
    else
    {
        ok(Name == NULL, "%s: name %p\n", Label, Name);
    }
}

static
VOID
TestTrusts(VOID)
{
    static const ULONG Flags[] =
    {
        DS_DOMAIN_PRIMARY, DS_DOMAIN_IN_FOREST, DS_DOMAIN_VALID_FLAGS, DS_DOMAIN_DIRECT_OUTBOUND
    };
    PDS_DOMAIN_TRUSTSW Trusts;
    ULONG Count, Index;
    DWORD Error;

    for (Index = 0; Index < ARRAYSIZE(Flags); Index++)
    {
        BOOL Listed = Flags[Index] != DS_DOMAIN_DIRECT_OUTBOUND;

        Trusts = (PDS_DOMAIN_TRUSTSW)(ULONG_PTR)0x5555;
        Count = 0x5555;
        Error = DsEnumerateDomainTrustsW(NULL, Flags[Index], &Trusts, &Count);
        ok(Error == ERROR_SUCCESS, "trusts %lx: got %lu\n", Flags[Index], Error);
        ok(Count == Listed, "trusts %lx: count %lu\n", Flags[Index], Count);
        ok((Trusts != NULL) == Listed, "trusts %lx: %p\n", Flags[Index], Trusts);
        if (Error != ERROR_SUCCESS || !Listed || !Trusts || !Count)
            continue;
        ok(!wcscmp(Trusts->NetbiosDomainName, FlatDomain), "flat name %ls\n", Trusts->NetbiosDomainName);
        ok(!_wcsicmp(Trusts->DnsDomainName, Domain), "DNS name %ls\n", Trusts->DnsDomainName);
        ok(Trusts->Flags == (DS_DOMAIN_IN_FOREST | DS_DOMAIN_TREE_ROOT | DS_DOMAIN_PRIMARY | DS_DOMAIN_NATIVE_MODE),
           "flags %lx\n", Trusts->Flags);
        ok(Trusts->ParentIndex == 0, "parent %lu\n", Trusts->ParentIndex);
        ok(Trusts->TrustType == TRUST_TYPE_UPLEVEL, "type %lu\n", Trusts->TrustType);
        ok(Trusts->TrustAttributes == 0, "attributes %lx\n", Trusts->TrustAttributes);
        ok(Trusts->DomainSid && EqualSid(Trusts->DomainSid, DomainSid), "SID %p\n", Trusts->DomainSid);
        CheckInBuffer("trusts", Trusts, Trusts->NetbiosDomainName);
        CheckInBuffer("trusts", Trusts, Trusts->DnsDomainName);
        NetApiBufferFree(Trusts);
    }
    Error = DsEnumerateDomainTrustsW(NULL, 0, &Trusts, &Count);
    ok(Error == ERROR_INVALID_FLAGS, "trusts without flags: got %lu\n", Error);
}

static
VOID
TestRunningLogonService(VOID)
{
    static const struct
    {
        PCWSTR Name;
        NET_API_STATUS AnyError, PrimaryError;
    } Tests[] =
    {
        { NULL, NERR_Success, NERR_Success },
        { L"", NERR_Success, NERR_Success },
        { FlatDomain, NERR_Success, NERR_Success },
        { Domain, NERR_Success, NERR_DCNotFound },
        { L"nosuch", ERROR_NO_SUCH_DOMAIN, NERR_DCNotFound },
    };
    PDOMAIN_CONTROLLER_INFOW Info = NULL;
    PWSTR *Sites, *Subnets, Name = NULL;
    SOCKADDR_IN Address = { AF_INET };
    SOCKET_ADDRESS SocketAddress = { (PSOCKADDR)&Address, sizeof(Address) };
    NET_API_STATUS Error;
    ULONG Index, Count;

    Error = DsGetDcNameW(NULL, NULL, NULL, NULL, DS_RETURN_FLAT_NAME, &Info);
    ok(Error == NERR_Success, "got %lu\n", Error);
    if (Error != NERR_Success)
        return;
    Error = DsGetSiteNameW(NULL, &Name);
    CheckControllerName("site", Error, Name, NERR_Success, Info->ClientSiteName);
    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        Name = NULL;
        Error = NetGetAnyDCName(NULL, Tests[Index].Name, (PBYTE *)&Name);
        CheckControllerName("any controller", Error, Name, Tests[Index].AnyError, Info->DomainControllerName);
        Name = NULL;
        Error = NetGetDCName(NULL, Tests[Index].Name, (PBYTE *)&Name);
        CheckControllerName("primary controller", Error, Name, Tests[Index].PrimaryError, Info->DomainControllerName);
    }
    NetApiBufferFree(Info);
    TestTrusts();

    Error = DsGetDcSiteCoverageW(NULL, &Count, &Sites);
    ok(Error == ERROR_NOT_SUPPORTED, "site coverage: got %lu\n", Error);
    Error = DsAddressToSiteNamesW(NULL, 1, &SocketAddress, &Sites);
    ok(Error == ERROR_NOT_SUPPORTED, "address: got %lu\n", Error);
    Error = DsAddressToSiteNamesExW(NULL, 1, &SocketAddress, &Sites, &Subnets);
    ok(Error == ERROR_NOT_SUPPORTED, "address and subnet: got %lu\n", Error);
    Error = DsDeregisterDnsHostRecordsW(NULL, NULL, NULL, NULL, L"nosuch.invalid");
    ok(Error == ERROR_NOT_SUPPORTED, "host records: got %lu\n", Error);
}

static
VOID
TestLogonService(VOID)
{
    PDOMAIN_CONTROLLER_INFOW Info = NULL;
    SC_HANDLE Manager, Service;
    SERVICE_STATUS Status;
    DWORD Error;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    Service = OpenServiceW(Manager, L"Netlogon", SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS);
    ok(Service != NULL, "got %lu\n", GetLastError());
    if (Service)
    {
        ok(StartServiceW(Service, 0, NULL) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING,
           "got %lu\n", GetLastError());
        WaitForState("service running", Service, SERVICE_START_PENDING, SERVICE_RUNNING);
        CheckControllers("service running");
        TestRunningLogonService();
        Error = DsGetDcNameW(NULL, L"nosuch.invalid", NULL, NULL, 0, &Info);
        ok(Error == ERROR_NO_SUCH_DOMAIN, "unknown domain: got %lu\n", Error);

        ok(ControlService(Service, SERVICE_CONTROL_STOP, &Status), "got %lu\n", GetLastError());
        WaitForState("service stopped", Service, SERVICE_STOP_PENDING, SERVICE_STOPPED);
        CheckControllers("service stopped");
        CheckPolicy("service stopped", TRUE);

        ok(StartServiceW(Service, 0, NULL), "got %lu\n", GetLastError());
        WaitForState("service started again", Service, SERVICE_START_PENDING, SERVICE_RUNNING);
        CheckControllers("service started again");
        CheckComputer("service started again", TRUE);
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
}

static
VOID
TestStoppedLogonService(VOID)
{
    PDS_DOMAIN_TRUSTSW Trusts = NULL;
    PDOMAIN_CONTROLLER_INFOW Info = NULL;
    PWSTR *Sites = NULL, Name = NULL;
    ULONG Count = 0;
    DWORD Error;

    Error = DsGetDcNameW(NULL, NULL, NULL, NULL, 0, &Info);
    ok(Error == ERROR_NO_SUCH_DOMAIN, "own domain: got %lu\n", Error);
    Error = DsGetSiteNameW(NULL, &Name);
    ok(Error == ERROR_NO_SITENAME, "site: got %lu\n", Error);
    Error = DsEnumerateDomainTrustsW(NULL, DS_DOMAIN_PRIMARY, &Trusts, &Count);
    ok(Error == RPC_S_UNKNOWN_IF, "trusts: got %lu\n", Error);
    Error = DsGetDcSiteCoverageW(NULL, &Count, &Sites);
    ok(Error == RPC_S_UNKNOWN_IF, "site coverage: got %lu\n", Error);
    Error = NetGetAnyDCName(NULL, NULL, (PBYTE *)&Name);
    ok(Error == RPC_S_UNKNOWN_IF, "any controller: got %lu\n", Error);
}

static
VOID
TestAccountNames(VOID)
{
    WCHAR Account[2 * NAME_LENGTH], Unit[2 * NAME_LENGTH];

    StringCchPrintfW(Account, ARRAYSIZE(Account), L"%ls@%ls", User, Domain);
    Join("user@domain", Domain, NULL, Account, Password, JOIN_AND_CREATE, NERR_Success);
    Leave("user@domain", Account, Password, NETSETUP_ACCT_DELETE, NERR_Success);
    Join("user", Domain, NULL, User, Password, JOIN_AND_CREATE, NERR_Success);
    Leave("user", User, Password, NETSETUP_ACCT_DELETE, NERR_Success);
    StringCchPrintfW(Account, ARRAYSIZE(Account), L"%ls\\%ls", FlatDomain, User);
    StringCchPrintfW(Unit, ARRAYSIZE(Unit), L"CN=Computers,%ls", DomainDn);
    Join("unit", Domain, Unit, Account, Password, JOIN_AND_CREATE, NERR_Success);
    Leave("unit", NULL, NULL, 0, NERR_Success);
    StringCchPrintfW(Unit, ARRAYSIZE(Unit), L"CN=Users,%ls", DomainDn);
    Join("another unit", Domain, Unit, Account, Password, JOIN_AND_CREATE, NERR_UserExists);
}

static
VOID
TestDomain(VOID)
{
    WCHAR Account[2 * NAME_LENGTH];

    StringCchPrintfW(Account, ARRAYSIZE(Account), L"%ls\\%ls", Domain, User);
    DeleteAccount();
    TestFailures(Account);

    Join("create", Domain, NULL, Account, Password, JOIN_AND_CREATE, NERR_Success);
    CheckComputer("create", TRUE);
    CheckAccount("create", L"4096");
    TestJoined(Account);
    Join("rejoin", Domain, NULL, Account, Password, JOIN_AND_CREATE | NETSETUP_DOMAIN_JOIN_IF_JOINED, NERR_Success);
    CheckComputer("rejoin", TRUE);

    Leave("disable", Account, Password, NETSETUP_ACCT_DELETE, NERR_Success);
    CheckComputer("disable", FALSE);
    CheckAccount("disable", L"4098");
    Leave("not joined", NULL, NULL, 0, NERR_SetupNotJoined);

    Join("existing account", Domain, NULL, Account, Password, NETSETUP_JOIN_DOMAIN, NERR_Success);
    CheckComputer("existing account", TRUE);
    CheckAccount("existing account", L"4096");
    TestLogonService();
    Leave("keep", NULL, NULL, 0, NERR_Success);
    CheckComputer("keep", FALSE);
    CheckAccount("keep", L"4096");
    TestStoppedLogonService();

    TestAccountNames();
    DeleteAccount();
}

START_TEST(NetJoinDomain)
{
    WCHAR SavedDomain[NAME_LENGTH] = L"";
    ULONG Length = ARRAYSIZE(ComputerName), Size = sizeof(SavedDomain);
    NETSETUP_JOIN_STATUS Type = NetSetupUnknownStatus;
    PWSTR Workgroup = NULL;
    NET_API_STATUS Error;

    if (!GetEnvironmentVariableW(L"JOINTEST_DOMAIN", Domain, ARRAYSIZE(Domain)) ||
        !GetEnvironmentVariableW(L"JOINTEST_USER", User, ARRAYSIZE(User)) ||
        !GetEnvironmentVariableW(L"JOINTEST_PASSWORD", Password, ARRAYSIZE(Password)))
    {
        skip("Set JOINTEST_DOMAIN, JOINTEST_USER and JOINTEST_PASSWORD to a test domain and its administrator\n");
        return;
    }

    Error = NetGetJoinInformation(NULL, &Workgroup, &Type);
    ok(Error == NERR_Success, "got %lu\n", Error);
    if (Type != NetSetupWorkgroupName || !GetComputerNameW(ComputerName, &Length))
    {
        skip("The computer is not in a workgroup\n");
    }
    else
    {
        RegGetValueW(HKEY_LOCAL_MACHINE, TCPIP_PARAMETERS, L"Domain", RRF_RT_REG_SZ, NULL, SavedDomain, &Size);
        TestDomain();
        RegSetKeyValueW(HKEY_LOCAL_MACHINE, TCPIP_PARAMETERS, L"Domain", REG_SZ, SavedDomain,
                        (ULONG)(wcslen(SavedDomain) + 1) * sizeof(WCHAR));
        Join("back to the workgroup", Workgroup, NULL, NULL, NULL, 0, NERR_Success);
    }
    if (Workgroup)
        NetApiBufferFree(Workgroup);
}
