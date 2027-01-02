/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A host set as an option, or found for a domain, keeps the port and TLS of its session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The host C library has wide characters of another size and no _strnicmp */
#define wcsdup wldap32_wcsdup
#define _strnicmp strncasecmp
#include <stdlib.h>
#include <string.h>
#include <strings.h>
wchar_t *wldap32_wcsdup(const wchar_t *Text);
typedef struct _SOCKET_ADDRESS *PSOCKET_ADDRESS;
#include "dll/win32/wldap32/init.c"
#include <hostcheck.h>

static char Uri[512];
static char Connected[512];
static int Session;
static WCHAR *Controller;
static WCHAR Domain[64];
static ULONG BuffersFreed;

wchar_t *wldap32_wcsdup(const wchar_t *Text)
{
    size_t Length = 0;
    wchar_t *Copy;

    while (Text[Length])
        Length++;
    Copy = malloc((Length + 1) * sizeof(*Copy));
    memcpy(Copy, Text, (Length + 1) * sizeof(*Copy));
    return Copy;
}

INT WINAPI WideCharToMultiByte(UINT CodePage, DWORD Flags, LPCWCH Source, INT SourceLength, LPSTR Target, INT TargetLength,
                               LPCCH DefaultChar, LPBOOL UsedDefaultChar)
{
    INT Length = 0;

    (void)CodePage; (void)Flags; (void)SourceLength; (void)DefaultChar; (void)UsedDefaultChar;
    do
    {
        if (Target && Length < TargetLength)
            Target[Length] = (char)Source[Length];
    } while (Source[Length++]);
    return Length;
}

int ldap_initialize(LDAP **Context, const char *Text)
{
    snprintf(Uri, sizeof(Uri), "%s", Text ? Text : "ldap://localhost:389");
    *Context = (LDAP *)&Session;
    return LDAP_SUCCESS;
}

int ldap_get_option(LDAP *Context, int Option, void *Value)
{
    (void)Context;
    HOST_CHECK(Option == LDAP_OPT_URI);
    *(char **)Value = strdup(Uri);
    return LDAP_SUCCESS;
}

/* The library gives each host without a port the scheme ldap and port 389 */
static void SetHosts(const char *Hosts)
{
    char Copy[256], *Host, *Next;

    snprintf(Copy, sizeof(Copy), "%s", Hosts);
    Uri[0] = 0;
    for (Host = strtok_r(Copy, " ", &Next); Host; Host = strtok_r(NULL, " ", &Next))
    {
        snprintf(Uri + strlen(Uri), sizeof(Uri) - strlen(Uri), "%sldap://%s%s", Uri[0] ? " " : "", Host,
                 strchr(Host, ':') ? "" : ":389");
    }
}

int ldap_set_option(LDAP *Context, int Option, const void *Value)
{
    (void)Context;
    if (Option == LDAP_OPT_URI)
        snprintf(Uri, sizeof(Uri), "%s", (const char *)Value);
    else if (Option == LDAP_OPT_HOST_NAME)
        SetHosts(Value);
    else
        HOST_CHECK(Option == LDAP_OPT_PROTOCOL_VERSION);
    return LDAP_SUCCESS;
}

void ldap_memfree(void *Block)
{
    free(Block);
}

int ldap_url_parse(const char *Url, LDAPURLDesc **Description)
{
    *Description = calloc(1, sizeof(**Description));
    (*Description)->lud_port = atoi(strrchr(Url, ':') + 1);
    return LDAP_SUCCESS;
}

void ldap_free_urldesc(LDAPURLDesc *Description)
{
    free(Description);
}

int ldap_connect(LDAP *Context)
{
    (void)Context;
    snprintf(Connected, sizeof(Connected), "%s", Uri);
    return LDAP_SUCCESS;
}

ULONG map_error(int Error)
{
    return Error;
}

DWORD WINAPI DsGetDcNameW(LPCWSTR Computer, LPCWSTR Name, GUID *Guid, LPCWSTR Site, ULONG Flags,
                          PDOMAIN_CONTROLLER_INFOW *Information)
{
    ULONG Length = 0;

    HOST_CHECK(!Computer && !Guid && !Site && Flags == DS_RETURN_DNS_NAME);
    Domain[0] = 0;
    while (Name && Name[Length] && Length < 63)
    {
        Domain[Length] = Name[Length];
        Domain[++Length] = 0;
    }
    if (!Controller)
        return ERROR_NO_SUCH_DOMAIN;
    *Information = calloc(1, sizeof(**Information));
    (*Information)->DomainControllerName = Controller;
    return ERROR_SUCCESS;
}

NET_API_STATUS WINAPI NetApiBufferFree(LPVOID Buffer)
{
    BuffersFreed++;
    free(Buffer);
    return 0;
}

static void Close(LDAP *Connection)
{
    free(Connection->ld_host);
    free(Connection);
}

static LDAP *Open(WCHAR *Host, ULONG Port, int Secure)
{
    LDAP *Connection = Secure < 0 ? ldap_openW(Host, Port) : ldap_sslinitW(Host, Port, Secure);

    HOST_CHECK(Connection != NULL);
    return Connection;
}

static void CheckOption(int Line, WCHAR *Host, ULONG Port, int Secure, WCHAR *NewHost, const char *Expected)
{
    LDAP *Connection = Open(Host, Port, Secure);
    ULONG Result = ldap_set_optionW(Connection, WLDAP32_LDAP_OPT_HOST_NAME, &NewHost);

    HOST_CHECK_MSG(Result == WLDAP32_LDAP_SUCCESS, "line %d: result 0x%x", Line, Result);
    HOST_CHECK_MSG(!strcmp(Uri, Expected), "line %d: the session is for '%s', expected '%s'", Line, Uri, Expected);
    Close(Connection);
}

static void CheckDomain(int Line, WCHAR *Host, ULONG Port, int Secure, const char *Expected)
{
    static WCHAR Name[] = L"\\\\dc.example";
    LDAP *Connection = Open(Host, Port, Secure);
    ULONG Result, Freed = BuffersFreed;

    Controller = Name;
    Connected[0] = 0;
    Result = WLDAP32_ldap_connect(Connection, NULL);
    HOST_CHECK_MSG(Result == WLDAP32_LDAP_SUCCESS, "line %d: result 0x%x", Line, Result);
    HOST_CHECK_MSG(!strcmp(Connected, Expected), "line %d: connected to '%s', expected '%s'", Line, Connected, Expected);
    HOST_CHECK_MSG(BuffersFreed == Freed + 1, "line %d: %u buffers freed", Line, BuffersFreed - Freed);
    Controller = NULL;
    Close(Connection);
}

static void CheckNoDomain(int Line, WCHAR *Host, ULONG Port, int Secure, const char *Expected)
{
    LDAP *Connection = Open(Host, Port, Secure);

    Connected[0] = 0;
    HOST_CHECK_MSG(WLDAP32_ldap_connect(Connection, NULL) == WLDAP32_LDAP_SUCCESS, "line %d: no connection", Line);
    HOST_CHECK_MSG(!strcmp(Connected, Expected), "line %d: connected to '%s', expected '%s'", Line, Connected, Expected);
    Close(Connection);
}

static void CheckNoHost(WCHAR *NewHost)
{
    LDAP *Connection = Open(NULL, 3268, 0);
    ULONG Result;

    if (NewHost)
        HOST_CHECK(ldap_set_optionW(Connection, WLDAP32_LDAP_OPT_HOST_NAME, &NewHost) == WLDAP32_LDAP_SUCCESS);
    Connected[0] = 0;
    Result = WLDAP32_ldap_connect(Connection, NULL);
    HOST_CHECK_MSG(Result == WLDAP32_LDAP_SERVER_DOWN, "no host, option %d: result 0x%x", NewHost != NULL, Result);
    HOST_CHECK_MSG(!Connected[0], "no host, option %d: connected to '%s'", NewHost != NULL, Connected);
    Close(Connection);
}

static void CheckSecureSwitch(int Line, WCHAR *Host, ULONG Port, int Secure, void *Value, WCHAR *NewHost,
                              const char *Switched, const char *Expected)
{
    LDAP *Connection = Open(Host, Port, Secure);

    HOST_CHECK_MSG(ldap_set_optionW(Connection, WLDAP32_LDAP_OPT_SSL, Value) == WLDAP32_LDAP_SUCCESS, "line %d", Line);
    HOST_CHECK_MSG(!strcmp(Uri, Switched), "line %d: the session is for '%s', expected '%s'", Line, Uri, Switched);
    HOST_CHECK_MSG(ldap_set_optionW(Connection, WLDAP32_LDAP_OPT_HOST_NAME, &NewHost) == WLDAP32_LDAP_SUCCESS, "line %d",
                   Line);
    HOST_CHECK_MSG(!strcmp(Uri, Expected), "line %d: the session is for '%s', expected '%s'", Line, Uri, Expected);
    Close(Connection);
}

int main(void)
{
    static WCHAR Old[] = L"old", OldSecure[] = L"old:636", New[] = L"new", NewPort[] = L"new:3268";
    static WCHAR NewSecure[] = L"new:636", List[] = L"first second:3269 third", Empty[] = L"", Spaces[] = L"  ";
    static WCHAR Example[] = L"example", Address[] = L"::1";
    ULONG On = 1, Off = 0;

    CheckOption(__LINE__, Old, 389, 0, New, "ldap://new:389");
    CheckOption(__LINE__, Old, 3268, 0, New, "ldap://new:3268");
    CheckOption(__LINE__, Old, 636, 0, New, "ldaps://new:636");
    CheckOption(__LINE__, Old, 3269, -1, New, "ldaps://new:3269");
    CheckOption(__LINE__, Old, 5000, 1, New, "ldaps://new:5000");
    CheckOption(__LINE__, Old, 65536 + 3268, 0, New, "ldap://new:3268");
    CheckOption(__LINE__, NULL, 636, 1, New, "ldaps://new:636");
    CheckOption(__LINE__, NULL, 3268, 0, New, "ldap://new:3268");
    CheckOption(__LINE__, OldSecure, 389, 0, New, "ldap://new:389");
    CheckOption(__LINE__, Old, 636, 0, NewPort, "ldap://new:3268");
    CheckOption(__LINE__, Old, 636, 1, NewPort, "ldaps://new:3268");
    CheckOption(__LINE__, Old, 389, 0, NewSecure, "ldaps://new:636");
    CheckOption(__LINE__, Old, 3268, 0, List, "ldap://first:3268 ldaps://second:3269 ldap://third:3268");
    CheckOption(__LINE__, Old, 636, 0, Address, "ldaps://[::1]:636");
    CheckOption(__LINE__, Old, 3268, 0, Address, "ldap://[::1]:3268");
    CheckOption(__LINE__, Old, 636, 0, Empty, "");
    CheckOption(__LINE__, Old, 636, 0, Spaces, "");

    CheckDomain(__LINE__, Example, 389, 0, "ldap://dc.example:389");
    CheckDomain(__LINE__, Example, 3268, 0, "ldap://dc.example:3268");
    CheckDomain(__LINE__, Example, 636, 0, "ldaps://dc.example:636");
    CheckDomain(__LINE__, Example, 3269, -1, "ldaps://dc.example:3269");
    CheckDomain(__LINE__, Example, 5000, 1, "ldaps://dc.example:5000");
    HOST_CHECK(Domain[0] == 'e' && Domain[6] == 'e' && !Domain[7]);
    CheckDomain(__LINE__, NULL, 636, 1, "ldaps://dc.example:636");
    HOST_CHECK(!Domain[0]);
    CheckNoDomain(__LINE__, Example, 636, 1, "ldaps://example:636");
    CheckNoDomain(__LINE__, OldSecure, 389, 0, "ldaps://old:636");
    CheckNoHost(NULL);
    CheckNoHost(New);

    CheckSecureSwitch(__LINE__, Old, 5000, 0, &On, New, "ldaps://old:5000", "ldaps://new:5000");
    CheckSecureSwitch(__LINE__, Old, 5000, 0, WLDAP32_LDAP_OPT_ON, New, "ldaps://old:5000", "ldaps://new:5000");
    CheckSecureSwitch(__LINE__, Old, 5000, 1, &Off, New, "ldap://old:5000", "ldap://new:5000");
    CheckSecureSwitch(__LINE__, Old, 636, 1, &Off, New, "ldaps://old:636", "ldaps://new:636");
    CheckOption(__LINE__, Empty, 636, 0, New, "ldaps://new:636");
    CheckOption(__LINE__, Spaces, 3268, 0, New, "ldap://new:3268");
    CheckSecureSwitch(__LINE__, List, 389, 0, &On, New, "ldaps://first:389 ldaps://second:3269 ldaps://third:389",
                      "ldaps://new:389");
    return HOST_CHECK_DONE();
}
