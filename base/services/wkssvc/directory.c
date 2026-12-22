/*
 * PROJECT:     LiberNT Workstation Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the domain and write the computer account through LDAP
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winldap.h>
#include <wincred.h>
#include <lmaccess.h>
#include <rpc.h>
#include <stdlib.h>
#include <strsafe.h>
#include "joindomain.h"

#define DN_LENGTH 1024
#define COMPUTERS_CONTAINER L"<WKGUID=aa312825768811d1aded00c04fd8d5cd,%s>"
#define ANY_OBJECT L"(objectClass=*)"

struct _DIRECTORY_SESSION
{
    LDAP *Ldap;
    WCHAR DomainDn[DN_LENGTH];
    WCHAR ConfigurationDn[DN_LENGTH];
    WCHAR ForestDn[DN_LENGTH];
};

static
NET_API_STATUS
MapLdapError(
    _In_ ULONG Error)
{
    switch (Error)
    {
        case LDAP_SUCCESS:
            return NERR_Success;
        case LDAP_NO_SUCH_OBJECT:
            return ERROR_FILE_NOT_FOUND;
        case LDAP_INVALID_DN_SYNTAX:
            return ERROR_INVALID_PARAMETER;
        case LDAP_INVALID_CREDENTIALS:
            return ERROR_LOGON_FAILURE;
        case LDAP_INSUFFICIENT_RIGHTS:
            return ERROR_ACCESS_DENIED;
        default:
            return LdapMapErrorToWin32(Error);
    }
}

static
NET_API_STATUS
Search(
    _In_ PDIRECTORY_SESSION Session,
    _In_ PCWSTR Base,
    _In_ ULONG Scope,
    _In_ PCWSTR Filter,
    _In_opt_ PCWSTR Attribute,
    _Outptr_ LDAPMessage **Result,
    _Outptr_result_maybenull_ LDAPMessage **Entry)
{
    PWSTR Attributes[] = { (PWSTR)(Attribute ? Attribute : L"distinguishedName"), NULL };
    ULONG Error;

    *Entry = NULL;
    *Result = NULL;
    Error = ldap_search_sW(Session->Ldap, (PWSTR)Base, Scope, (PWSTR)Filter, Attributes, FALSE, Result);
    if (Error == LDAP_SUCCESS)
    {
        *Entry = ldap_first_entry(Session->Ldap, *Result);
        return NERR_Success;
    }
    if (*Result)
        ldap_msgfree(*Result);
    *Result = NULL;
    return MapLdapError(Error);
}

static
NET_API_STATUS
ReadText(
    _In_ PDIRECTORY_SESSION Session,
    _In_ PCWSTR Base,
    _In_ ULONG Scope,
    _In_ PCWSTR Filter,
    _In_opt_ PCWSTR Attribute,
    _Out_writes_z_(Length) PWSTR Text,
    _In_ size_t Length)
{
    LDAPMessage *Result, *Entry;
    NET_API_STATUS Error;
    PWSTR *Values, Dn;

    Text[0] = UNICODE_NULL;
    Error = Search(Session, Base, Scope, Filter, Attribute, &Result, &Entry);
    if (Error != NERR_Success)
        return Error;

    Error = ERROR_NONE_MAPPED;
    if (Entry && !Attribute)
    {
        Dn = ldap_get_dnW(Session->Ldap, Entry);
        if (Dn)
        {
            Error = SUCCEEDED(StringCchCopyW(Text, Length, Dn)) ? NERR_Success : ERROR_BUFFER_OVERFLOW;
            ldap_memfreeW(Dn);
        }
    }
    else if (Entry)
    {
        Values = ldap_get_valuesW(Session->Ldap, Entry, (PWSTR)Attribute);
        if (Values && Values[0])
            Error = SUCCEEDED(StringCchCopyW(Text, Length, Values[0])) ? NERR_Success : ERROR_BUFFER_OVERFLOW;
        if (Values)
            ldap_value_freeW(Values);
    }
    ldap_msgfree(Result);
    return Error;
}

static
NET_API_STATUS
ReadBinary(
    _In_ PDIRECTORY_SESSION Session,
    _In_ PCWSTR Dn,
    _In_ PCWSTR Attribute,
    _Out_writes_bytes_to_(Size, *Used) PVOID Data,
    _In_ ULONG Size,
    _Out_ PULONG Used)
{
    LDAPMessage *Result, *Entry;
    struct berval **Values;
    NET_API_STATUS Error;

    *Used = 0;
    Error = Search(Session, Dn, LDAP_SCOPE_BASE, ANY_OBJECT, Attribute, &Result, &Entry);
    if (Error != NERR_Success)
        return Error;

    Error = ERROR_INVALID_DATA;
    Values = Entry ? ldap_get_values_lenW(Session->Ldap, Entry, (PWSTR)Attribute) : NULL;
    if (Values && Values[0] && Values[0]->bv_len <= Size)
    {
        *Used = Values[0]->bv_len;
        CopyMemory(Data, Values[0]->bv_val, *Used);
        Error = NERR_Success;
    }
    if (Values)
        ldap_value_free_len(Values);
    ldap_msgfree(Result);
    return Error;
}

static
HRESULT
EscapeFilter(
    _Out_writes_z_(Length) PWSTR Escaped,
    _In_ size_t Length,
    _In_ PCWSTR Text)
{
    HRESULT Result = StringCchCopyW(Escaped, Length, L"");

    for (; *Text && SUCCEEDED(Result); Text++)
    {
        if (wcschr(L"\\*()", *Text))
            Result = StringCchPrintfExW(Escaped, Length, &Escaped, &Length, 0, L"\\%02x", *Text);
        else
            Result = StringCchPrintfExW(Escaped, Length, &Escaped, &Length, 0, L"%c", *Text);
    }
    return Result;
}

static
HRESULT
EscapeName(
    _Out_writes_z_(Length) PWSTR Escaped,
    _In_ size_t Length,
    _In_ PCWSTR Text)
{
    HRESULT Result = StringCchCopyW(Escaped, Length, L"");

    for (; *Text && SUCCEEDED(Result); Text++)
    {
        Result = StringCchPrintfExW(Escaped, Length, &Escaped, &Length, 0,
                                    wcschr(L",+\"\\<>;=#", *Text) ? L"\\%c" : L"%c", *Text);
    }
    return Result;
}

static
NET_API_STATUS
Bind(
    _In_ LDAP *Ldap,
    _In_ PCWSTR DomainName,
    _In_opt_ PCWSTR AccountName,
    _In_opt_ PCWSTR Password)
{
    WCHAR Account[CRED_MAX_USERNAME_LENGTH + 1];
    SEC_WINNT_AUTH_IDENTITY_W Identity = { 0 };
    PWSTR Separator;

    /* TODO: Use the credentials of the caller when no account is given */
    if (!AccountName)
        return ERROR_LOGON_FAILURE;
    if (!*AccountName || FAILED(StringCchCopyW(Account, ARRAYSIZE(Account), AccountName)))
        return ERROR_BAD_USERNAME;

    Identity.User = Account;
    Identity.Domain = (PWSTR)DomainName;
    Separator = wcschr(Account, L'\\');
    if (Separator)
    {
        *Separator = UNICODE_NULL;
        Identity.Domain = Account;
        Identity.User = Separator + 1;
    }
    else if (wcschr(Account, L'@'))
    {
        Identity.Domain = L"";
    }
    Identity.Password = (PWSTR)(Password ? Password : L"");
    Identity.UserLength = (ULONG)wcslen(Identity.User);
    Identity.DomainLength = (ULONG)wcslen(Identity.Domain);
    Identity.PasswordLength = (ULONG)wcslen(Identity.Password);
    Identity.Flags = SEC_WINNT_AUTH_IDENTITY_UNICODE;
    return MapLdapError(ldap_bind_sW(Ldap, NULL, (PWSTR)&Identity, LDAP_AUTH_NEGOTIATE));
}

NET_API_STATUS
OpenDirectory(
    _In_ PCWSTR Controller,
    _In_ PCWSTR DomainName,
    _In_opt_ PCWSTR AccountName,
    _In_opt_ PCWSTR Password,
    _Outptr_ PDIRECTORY_SESSION *Session)
{
    ULONG Version = LDAP_VERSION3, LdapError;
    PDIRECTORY_SESSION New;
    NET_API_STATUS Error;

    *Session = NULL;
    New = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*New));
    if (!New)
        return ERROR_NOT_ENOUGH_MEMORY;

    New->Ldap = ldap_initW((PWSTR)Controller, LDAP_PORT);
    if (!New->Ldap)
    {
        Error = MapLdapError(LdapGetLastError());
        HeapFree(GetProcessHeap(), 0, New);
        return Error;
    }

    LdapError = ldap_set_optionW(New->Ldap, LDAP_OPT_PROTOCOL_VERSION, &Version);
    if (LdapError == LDAP_SUCCESS)
        LdapError = ldap_set_optionW(New->Ldap, LDAP_OPT_REFERRALS, LDAP_OPT_OFF);
    if (LdapError == LDAP_SUCCESS)
        LdapError = ldap_set_optionW(New->Ldap, LDAP_OPT_ENCRYPT, LDAP_OPT_ON);
    Error = MapLdapError(LdapError);
    if (Error == NERR_Success)
        Error = Bind(New->Ldap, DomainName, AccountName, Password);
    if (Error == NERR_Success)
        Error = ReadText(New, L"", LDAP_SCOPE_BASE, ANY_OBJECT, L"defaultNamingContext",
                         New->DomainDn, ARRAYSIZE(New->DomainDn));
    if (Error == NERR_Success)
        Error = ReadText(New, L"", LDAP_SCOPE_BASE, ANY_OBJECT, L"configurationNamingContext",
                         New->ConfigurationDn, ARRAYSIZE(New->ConfigurationDn));
    if (Error == NERR_Success)
        Error = ReadText(New, L"", LDAP_SCOPE_BASE, ANY_OBJECT, L"rootDomainNamingContext",
                         New->ForestDn, ARRAYSIZE(New->ForestDn));
    if (Error == NERR_Success)
        *Session = New;
    else
        CloseDirectory(New);
    return Error;
}

VOID
CloseDirectory(
    _In_ PDIRECTORY_SESSION Session)
{
    ldap_unbind(Session->Ldap);
    HeapFree(GetProcessHeap(), 0, Session);
}

static
NET_API_STATUS
ReadCrossReference(
    _In_ PDIRECTORY_SESSION Session,
    _In_ PCWSTR NamingContext,
    _In_ PCWSTR Attribute,
    _Out_writes_z_(DIRECTORY_NAME_LENGTH) PWSTR Text)
{
    WCHAR Base[DN_LENGTH + 32], Escaped[2 * DN_LENGTH], Filter[2 * DN_LENGTH + 64];

    if (FAILED(EscapeFilter(Escaped, ARRAYSIZE(Escaped), NamingContext)) ||
        FAILED(StringCchPrintfW(Filter, ARRAYSIZE(Filter), L"(&(objectClass=crossRef)(nCName=%s))", Escaped)) ||
        FAILED(StringCchPrintfW(Base, ARRAYSIZE(Base), L"CN=Partitions,%s", Session->ConfigurationDn)))
    {
        return ERROR_BUFFER_OVERFLOW;
    }
    return ReadText(Session, Base, LDAP_SCOPE_ONELEVEL, Filter, Attribute, Text, DIRECTORY_NAME_LENGTH);
}

NET_API_STATUS
QueryDirectoryDomain(
    _In_ PDIRECTORY_SESSION Session,
    _Out_ PDIRECTORY_DOMAIN Domain)
{
    NET_API_STATUS Error;
    ULONG Size;

    ZeroMemory(Domain, sizeof(*Domain));
    Error = ReadCrossReference(Session, Session->DomainDn, L"nETBIOSName", Domain->FlatName);
    if (Error == NERR_Success)
        Error = ReadCrossReference(Session, Session->DomainDn, L"dnsRoot", Domain->DnsName);
    if (Error == NERR_Success)
        Error = ReadCrossReference(Session, Session->ForestDn, L"dnsRoot", Domain->ForestName);
    if (Error == NERR_Success)
        Error = ReadBinary(Session, Session->DomainDn, L"objectGUID", &Domain->Guid, sizeof(Domain->Guid), &Size);
    if (Error == NERR_Success && Size != sizeof(Domain->Guid))
        Error = ERROR_INVALID_DATA;
    if (Error == NERR_Success)
        Error = ReadBinary(Session, Session->DomainDn, L"objectSid",
                           Domain->SidBuffer, sizeof(Domain->SidBuffer), &Size);
    if (Error == NERR_Success &&
        (Size < sizeof(SID) || !IsValidSid(&Domain->Sid) || GetLengthSid(&Domain->Sid) != Size))
    {
        Error = ERROR_INVALID_SID;
    }
    return Error;
}

static
NET_API_STATUS
FindAccount(
    _In_ PDIRECTORY_SESSION Session,
    _In_ PCWSTR FlatName,
    _Out_writes_z_(DN_LENGTH) PWSTR Dn)
{
    WCHAR Escaped[3 * DIRECTORY_NAME_LENGTH], Filter[4 * DIRECTORY_NAME_LENGTH];

    if (FAILED(EscapeFilter(Escaped, ARRAYSIZE(Escaped), FlatName)) ||
        FAILED(StringCchPrintfW(Filter, ARRAYSIZE(Filter), L"(sAMAccountName=%s$)", Escaped)))
    {
        return ERROR_BUFFER_OVERFLOW;
    }
    return ReadText(Session, Session->DomainDn, LDAP_SCOPE_SUBTREE, Filter, NULL, Dn, DN_LENGTH);
}

static
BOOL
IsChildOf(
    _In_ PCWSTR Dn,
    _In_ PCWSTR Container)
{
    for (; *Dn && *Dn != L','; Dn++)
    {
        if (*Dn == L'\\' && Dn[1])
            Dn++;
    }
    return *Dn && !_wcsicmp(Dn + 1, Container);
}

NET_API_STATUS
SetDirectoryAccount(
    _In_ PDIRECTORY_SESSION Session,
    _In_ const DIRECTORY_ACCOUNT *Account,
    _In_opt_ PCWSTR OrganizationalUnit,
    _In_ ULONG Options)
{
    WCHAR Dn[DN_LENGTH], Container[DN_LENGTH], Base[DN_LENGTH + 64], Name[2 * DIRECTORY_NAME_LENGTH];
    WCHAR SamName[DIRECTORY_NAME_LENGTH + 1], Secret[MACHINE_PASSWORD_LENGTH + 3], Spn[4][DIRECTORY_NAME_LENGTH + 32];
    PWSTR Class[] = { L"computer", NULL }, Sam[] = { SamName, NULL }, Control[] = { L"4096", NULL };
    PWSTR Host[] = { (PWSTR)Account->DnsName, NULL }, Spns[] = { Spn[0], Spn[1], Spn[2], Spn[3], NULL };
    struct berval SecretValue = { 0, (PCHAR)Secret }, *Secrets[] = { &SecretValue, NULL };
    LDAPModW ClassMod = { LDAP_MOD_ADD, L"objectClass", { Class } };
    LDAPModW SamMod = { LDAP_MOD_ADD, L"sAMAccountName", { Sam } };
    LDAPModW ControlMod = { LDAP_MOD_REPLACE, L"userAccountControl", { Control } };
    LDAPModW SecretMod = { LDAP_MOD_REPLACE | LDAP_MOD_BVALUES, L"unicodePwd" };
    LDAPModW HostMod = { LDAP_MOD_REPLACE, L"dNSHostName", { Host } };
    LDAPModW SpnMod = { LDAP_MOD_REPLACE, L"servicePrincipalName", { Spns } };
    LDAPModW *Mods[7];
    NET_API_STATUS Error;
    ULONG Count = 0;
    BOOL Create;

    if (OrganizationalUnit && !wcschr(OrganizationalUnit, L'='))
        return ERROR_INVALID_PARAMETER;
    if (FAILED(StringCchPrintfW(Base, ARRAYSIZE(Base), OrganizationalUnit ? L"%s" : COMPUTERS_CONTAINER,
                                OrganizationalUnit ? OrganizationalUnit : Session->DomainDn)) ||
        FAILED(StringCchPrintfW(SamName, ARRAYSIZE(SamName), L"%s$", Account->FlatName)) ||
        FAILED(StringCchPrintfW(Spn[0], ARRAYSIZE(Spn[0]), L"HOST/%s", Account->DnsName)) ||
        FAILED(StringCchPrintfW(Spn[1], ARRAYSIZE(Spn[1]), L"RestrictedKrbHost/%s", Account->DnsName)) ||
        FAILED(StringCchPrintfW(Spn[2], ARRAYSIZE(Spn[2]), L"HOST/%s", Account->FlatName)) ||
        FAILED(StringCchPrintfW(Spn[3], ARRAYSIZE(Spn[3]), L"RestrictedKrbHost/%s", Account->FlatName)))
    {
        return ERROR_BUFFER_OVERFLOW;
    }

    Error = ReadText(Session, Base, LDAP_SCOPE_BASE, ANY_OBJECT, NULL, Container, ARRAYSIZE(Container));
    if (Error != NERR_Success)
        return Error;

    Error = FindAccount(Session, Account->FlatName, Dn);
    if (Error != NERR_Success && Error != ERROR_NONE_MAPPED)
        return Error;
    Create = Error == ERROR_NONE_MAPPED;
    if (Create && !(Options & NETSETUP_ACCT_CREATE))
        return Error;
    if (!Create && OrganizationalUnit && (Options & NETSETUP_ACCT_CREATE) && !IsChildOf(Dn, Container))
        return NERR_UserExists;

    if (Create)
    {
        if (FAILED(EscapeName(Name, ARRAYSIZE(Name), Account->FlatName)) ||
            FAILED(StringCchPrintfW(Dn, ARRAYSIZE(Dn), L"CN=%s,%s", Name, Container)))
        {
            return ERROR_BUFFER_OVERFLOW;
        }
        Mods[Count++] = &ClassMod;
        Mods[Count++] = &SamMod;
        ControlMod.mod_op = SecretMod.mod_op = HostMod.mod_op = SpnMod.mod_op = LDAP_MOD_ADD;
        SecretMod.mod_op |= LDAP_MOD_BVALUES;
    }
    Mods[Count++] = &ControlMod;
    Mods[Count++] = &SecretMod;
    if (!(Options & NETSETUP_DEFER_SPN_SET))
    {
        Mods[Count++] = &HostMod;
        Mods[Count++] = &SpnMod;
    }
    Mods[Count] = NULL;

    if (FAILED(StringCchPrintfW(Secret, ARRAYSIZE(Secret), L"\"%s\"", Account->Password)))
        return ERROR_BUFFER_OVERFLOW;
    SecretValue.bv_len = (ULONG)(wcslen(Secret) * sizeof(WCHAR));
    SecretMod.mod_vals.modv_bvals = Secrets;
    Error = MapLdapError(Create ? ldap_add_sW(Session->Ldap, Dn, Mods) : ldap_modify_sW(Session->Ldap, Dn, Mods));
    SecureZeroMemory(Secret, sizeof(Secret));
    return Error;
}

NET_API_STATUS
DisableDirectoryAccount(
    _In_ PDIRECTORY_SESSION Session,
    _In_ PCWSTR FlatName)
{
    WCHAR Dn[DN_LENGTH], Text[16];
    PWSTR Values[] = { Text, NULL };
    LDAPModW Mod = { LDAP_MOD_REPLACE, L"userAccountControl", { Values } }, *Mods[] = { &Mod, NULL };
    NET_API_STATUS Error;

    Error = FindAccount(Session, FlatName, Dn);
    if (Error == NERR_Success)
        Error = ReadText(Session, Dn, LDAP_SCOPE_BASE, ANY_OBJECT, L"userAccountControl", Text, ARRAYSIZE(Text));
    if (Error != NERR_Success)
        return Error;
    StringCchPrintfW(Text, ARRAYSIZE(Text), L"%lu", wcstoul(Text, NULL, 10) | UF_ACCOUNTDISABLE);
    return MapLdapError(ldap_modify_sW(Session->Ldap, Dn, Mods));
}
