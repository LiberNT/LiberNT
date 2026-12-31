/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LDAP sessions with a domain controller, up to creating a computer account
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winldap.h>
#include <rpc.h>

#define NAME_SIZE 256

static WCHAR Server[NAME_SIZE], Domain[NAME_SIZE], User[NAME_SIZE], Password[NAME_SIZE];
static WCHAR BaseDn[NAME_SIZE];

static
LDAP *
Connect(VOID)
{
    ULONG Version = LDAP_VERSION3, Error;
    LDAP *Session = ldap_initW(Server, LDAP_PORT);

    ok(Session != NULL, "ldap_init failed: %lu\n", LdapGetLastError());
    if (!Session)
        return NULL;
    Error = ldap_set_optionW(Session, LDAP_OPT_PROTOCOL_VERSION, &Version);
    ok(Error == LDAP_SUCCESS, "setting the version: %lu\n", Error);
    Error = ldap_set_optionW(Session, LDAP_OPT_REFERRALS, LDAP_OPT_OFF);
    ok(Error == LDAP_SUCCESS, "turning referrals off: %lu\n", Error);
    return Session;
}

static
ULONG
Bind(
    _In_ LDAP *Session,
    _In_ PCWSTR Secret)
{
    SEC_WINNT_AUTH_IDENTITY_W Identity = { 0 };

    Identity.User = User;
    Identity.UserLength = (ULONG)wcslen(User);
    Identity.Domain = Domain;
    Identity.DomainLength = (ULONG)wcslen(Domain);
    Identity.Password = (PWSTR)Secret;
    Identity.PasswordLength = (ULONG)wcslen(Secret);
    Identity.Flags = SEC_WINNT_AUTH_IDENTITY_UNICODE;
    return ldap_bind_sW(Session, NULL, (PWSTR)&Identity, LDAP_AUTH_NEGOTIATE);
}

static
VOID
CheckSecurity(
    _In_ PCSTR Label,
    _In_ LDAP *Session,
    _In_ ULONG Sign,
    _In_ ULONG Encrypt)
{
    ULONG Value = 0x55, Error;

    Error = ldap_get_optionW(Session, LDAP_OPT_SIGN, &Value);
    ok(Error == LDAP_SUCCESS, "%s: reading the signing: %lu\n", Label, Error);
    ok(Value == Sign, "%s: signing %lu\n", Label, Value);
    Value = 0x55;
    Error = ldap_get_optionW(Session, LDAP_OPT_ENCRYPT, &Value);
    ok(Error == LDAP_SUCCESS, "%s: reading the encryption: %lu\n", Label, Error);
    ok(Value == Encrypt, "%s: encryption %lu\n", Label, Value);
}

static
ULONG
ReadString(
    _In_ LDAP *Session,
    _In_ PCWSTR Dn,
    _In_ PCWSTR Attribute,
    _Out_writes_(NAME_SIZE) PWSTR Value)
{
    PWSTR Attributes[] = { (PWSTR)Attribute, NULL };
    LDAPMessage *Result = NULL, *Entry;
    PWSTR *Values;
    ULONG Error;

    Value[0] = UNICODE_NULL;
    Error = ldap_search_sW(Session, (PWSTR)Dn, LDAP_SCOPE_BASE, L"(objectClass=*)", Attributes, FALSE, &Result);
    if (Error == LDAP_SUCCESS && (Entry = ldap_first_entry(Session, Result)) != NULL &&
        (Values = ldap_get_valuesW(Session, Entry, (PWSTR)Attribute)) != NULL)
    {
        if (Values[0])
            lstrcpynW(Value, Values[0], NAME_SIZE);
        ldap_value_freeW(Values);
    }
    if (Result)
        ldap_msgfree(Result);
    return Error;
}

static
VOID
TestAnonymous(VOID)
{
    WCHAR Value[NAME_SIZE];
    LDAP *Session = Connect();
    ULONG Error;

    if (!Session)
        return;
    Error = ReadString(Session, L"", L"defaultNamingContext", BaseDn);
    ok(Error == LDAP_SUCCESS, "reading the root: %lu\n", Error);
    ok(!_wcsnicmp(BaseDn, L"DC=", 3), "base %ls\n", BaseDn);
    Error = ReadString(Session, BaseDn, L"objectClass", Value);
    ok(Error == LDAP_OPERATIONS_ERROR, "reading the domain without a bind: %lu\n", Error);
    ldap_unbind(Session);
}

static
VOID
TestWrongPassword(VOID)
{
    LDAP *Session = Connect();
    ULONG Error;

    if (!Session)
        return;
    Error = Bind(Session, L"not the password");
    ok(Error == LDAP_INVALID_CREDENTIALS, "wrong password: %lu\n", Error);
    CheckSecurity("wrong password", Session, 0, 0);
    ldap_unbind(Session);
}

static
VOID
TestAccount(
    _In_ LDAP *Session)
{
    WCHAR Dn[2 * NAME_SIZE], Value[NAME_SIZE], Secret[] = L"\"Computer!pass-20261222\"";
    PWSTR Class[] = { L"computer", NULL }, Name[] = { L"LDAPAPITEST$", NULL }, Control[] = { L"4096", NULL };
    struct berval SecretValue = { sizeof(Secret) - sizeof(WCHAR), (PCHAR)Secret };
    struct berval *Secrets[] = { &SecretValue, NULL };
    LDAPModW ClassMod = { LDAP_MOD_ADD, L"objectClass", { Class } };
    LDAPModW NameMod = { LDAP_MOD_ADD, L"sAMAccountName", { Name } };
    LDAPModW ControlMod = { LDAP_MOD_ADD, L"userAccountControl", { Control } };
    LDAPModW SecretMod = { LDAP_MOD_ADD | LDAP_MOD_BVALUES, L"unicodePwd" };
    LDAPModW *Mods[] = { &ClassMod, &NameMod, &ControlMod, &SecretMod, NULL };
    ULONG Error;

    SecretMod.mod_vals.modv_bvals = Secrets;
    swprintf(Dn, ARRAYSIZE(Dn), L"CN=LDAPAPITEST,CN=Computers,%ls", BaseDn);
    ldap_delete_sW(Session, Dn);

    Error = ldap_add_sW(Session, Dn, Mods);
    ok(Error == LDAP_SUCCESS, "creating the account: %lu\n", Error);
    if (Error != LDAP_SUCCESS)
        return;
    Error = ReadString(Session, Dn, L"sAMAccountName", Value);
    ok(Error == LDAP_SUCCESS, "reading the account: %lu\n", Error);
    ok(!wcscmp(Value, Name[0]), "name %ls\n", Value);
    Error = ldap_add_sW(Session, Dn, Mods);
    ok(Error == LDAP_ALREADY_EXISTS, "creating it again: %lu\n", Error);
    Error = ldap_delete_sW(Session, Dn);
    ok(Error == LDAP_SUCCESS, "deleting the account: %lu\n", Error);
    Error = ReadString(Session, Dn, L"sAMAccountName", Value);
    ok(Error == LDAP_NO_SUCH_OBJECT, "reading the deleted account: %lu\n", Error);
}

static
VOID
TestSession(
    _In_ PCSTR Label,
    _In_ int Option,
    _In_ void *Setting)
{
    WCHAR Value[NAME_SIZE];
    LDAP *Session = Connect();
    ULONG Error;

    if (!Session)
        return;
    if (Option)
    {
        Error = ldap_set_optionW(Session, Option, Setting);
        ok(Error == LDAP_SUCCESS, "%s: setting the option: %lu\n", Label, Error);
    }
    CheckSecurity(Label, Session, Option == LDAP_OPT_SIGN && Setting == LDAP_OPT_ON,
                  Option == LDAP_OPT_ENCRYPT && Setting == LDAP_OPT_ON);

    Error = Bind(Session, Password);
    ok(Error == LDAP_SUCCESS, "%s: bind: %lu\n", Label, Error);
    if (Error == LDAP_SUCCESS)
    {
        CheckSecurity(Label, Session, 1, 1);
        Error = ReadString(Session, BaseDn, L"distinguishedName", Value);
        ok(Error == LDAP_SUCCESS, "%s: reading the domain: %lu\n", Label, Error);
        ok(!_wcsicmp(Value, BaseDn), "%s: name %ls\n", Label, Value);
        if (Option == LDAP_OPT_ENCRYPT && Setting == LDAP_OPT_ON)
            TestAccount(Session);
    }
    ldap_unbind(Session);
}

START_TEST(DomainBind)
{
    if (!GetEnvironmentVariableW(L"LDAPTEST_SERVER", Server, ARRAYSIZE(Server)) ||
        !GetEnvironmentVariableW(L"LDAPTEST_DOMAIN", Domain, ARRAYSIZE(Domain)) ||
        !GetEnvironmentVariableW(L"LDAPTEST_USER", User, ARRAYSIZE(User)) ||
        !GetEnvironmentVariableW(L"LDAPTEST_PASSWORD", Password, ARRAYSIZE(Password)))
    {
        skip("Set LDAPTEST_SERVER, LDAPTEST_DOMAIN, LDAPTEST_USER and LDAPTEST_PASSWORD to a domain administrator\n");
        return;
    }

    TestAnonymous();
    TestWrongPassword();
    TestSession("no option", 0, NULL);
    TestSession("signing off", LDAP_OPT_SIGN, LDAP_OPT_OFF);
    TestSession("encryption off", LDAP_OPT_ENCRYPT, LDAP_OPT_OFF);
    TestSession("signing on", LDAP_OPT_SIGN, LDAP_OPT_ON);
    TestSession("encryption on", LDAP_OPT_ENCRYPT, LDAP_OPT_ON);
}
