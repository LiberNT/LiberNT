/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Signing and encryption options of LDAP sessions that are not connected
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winldap.h>

static
ULONG
Read(
    _In_ LDAP *Session,
    _In_ int Option)
{
    ULONG Value = 0x55, Error;

    Error = ldap_get_optionW(Session, Option, &Value);
    ok(Error == LDAP_SUCCESS, "reading %x: %lu\n", Option, Error);
    return Value;
}

static
VOID
TestOption(
    _In_ int Option,
    _In_ int Other)
{
    LDAP *Session = ldap_initW(L"localhost", LDAP_PORT);
    ULONG Error, Value, i;
    static const ULONG Values[] = { 1, 0, 2, 0xffffffff, 0 };

    ok(Session != NULL, "ldap_init failed: %lu\n", LdapGetLastError());
    if (!Session)
        return;
    ok(Read(Session, Option) == 0, "%x is on at first\n", Option);
    Error = ldap_set_optionW(Session, Option, LDAP_OPT_ON);
    ok(Error == LDAP_SUCCESS, "%x: LDAP_OPT_ON: %lu\n", Option, Error);
    ok(Read(Session, Option) == 1, "%x is off after LDAP_OPT_ON\n", Option);
    ok(Read(Session, Other) == 0, "%x turned %x on\n", Option, Other);
    Error = ldap_set_optionW(Session, Option, LDAP_OPT_OFF);
    ok(Error == LDAP_SUCCESS, "%x: LDAP_OPT_OFF: %lu\n", Option, Error);
    ok(Read(Session, Option) == 0, "%x is on after LDAP_OPT_OFF\n", Option);
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        Value = Values[i];
        Error = ldap_set_optionW(Session, Option, &Value);
        ok(Error == (Value > 1 ? LDAP_PARAM_ERROR : LDAP_SUCCESS), "%x: pointer to %lx: %lu\n", Option, Value, Error);
        ok(Read(Session, Option) == (Value == 1), "%x: wrong value after a pointer to %lx\n", Option, Value);
    }
    Value = 1;
    Error = ldap_set_optionA(Session, Option, &Value);
    ok(Error == LDAP_SUCCESS, "%x: ANSI: %lu\n", Option, Error);
    Value = 0x55;
    Error = ldap_get_optionA(Session, Option, &Value);
    ok(Error == LDAP_SUCCESS, "%x: ANSI: %lu\n", Option, Error);
    ok(Value == 1, "%x: ANSI value %lu\n", Option, Value);
    Error = ldap_get_optionW(Session, Option, NULL);
    ok(Error == LDAP_PARAM_ERROR, "%x: reading to NULL: %lu\n", Option, Error);
    ldap_unbind(Session);
}

START_TEST(SecurityOptions)
{
    TestOption(LDAP_OPT_SIGN, LDAP_OPT_ENCRYPT);
    TestOption(LDAP_OPT_ENCRYPT, LDAP_OPT_SIGN);
}
