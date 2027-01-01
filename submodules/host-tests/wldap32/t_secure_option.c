/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Switching the secure option off keeps TLS on the ports that always use it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _strnicmp strncasecmp
#include <stdlib.h>
#include <string.h>
#include <strings.h>
typedef struct _SOCKET_ADDRESS *PSOCKET_ADDRESS;
#include "dll/win32/wldap32/option.c"
#include <hostcheck.h>

static char Uri[256];

int ldap_get_option(LDAP *Context, int Option, void *Value)
{
    (void)Context;
    HOST_CHECK(Option == LDAP_OPT_URI);
    *(char **)Value = strdup(Uri);
    return LDAP_SUCCESS;
}

int ldap_set_option(LDAP *Context, int Option, const void *Value)
{
    (void)Context;
    HOST_CHECK(Option == LDAP_OPT_URI);
    snprintf(Uri, sizeof(Uri), "%s", (const char *)Value);
    return LDAP_SUCCESS;
}

void ldap_memfree(void *Block)
{
    free(Block);
}

int ldap_url_parse(const char *Url, LDAPURLDesc **Description)
{
    const char *Port = strrchr(Url, ':');

    *Description = calloc(1, sizeof(**Description));
    (*Description)->lud_port = atoi(Port + 1);
    return LDAP_SUCCESS;
}

void ldap_free_urldesc(LDAPURLDesc *Description)
{
    free(Description);
}

ULONG map_error(int Error)
{
    return Error;
}

static VOID CheckOption(const char *Before, void *Value, const char *Expected)
{
    LDAP Session;
    ULONG Error;

    memset(&Session, 0, sizeof(Session));
    snprintf(Uri, sizeof(Uri), "%s", Before);
    Error = ldap_set_optionW(&Session, WLDAP32_LDAP_OPT_SSL, Value);
    HOST_CHECK_MSG(Error == LDAP_SUCCESS && !strcmp(Uri, Expected), "%s: error %u, became %s, expected %s", Before, Error, Uri, Expected);
}

int main(void)
{
    CheckOption("ldap://server:389", WLDAP32_LDAP_OPT_ON, "ldaps://server:389");
    CheckOption("ldaps://server:389", WLDAP32_LDAP_OPT_OFF, "ldap://server:389");
    CheckOption("ldaps://server:3268", WLDAP32_LDAP_OPT_OFF, "ldap://server:3268");
    CheckOption("ldaps://server:636", WLDAP32_LDAP_OPT_OFF, "ldaps://server:636");
    CheckOption("ldaps://server:3269", WLDAP32_LDAP_OPT_OFF, "ldaps://server:3269");
    CheckOption("ldaps://first:389 ldaps://second:3269", WLDAP32_LDAP_OPT_OFF, "ldap://first:389 ldaps://second:3269");
    return HOST_CHECK_DONE();
}
