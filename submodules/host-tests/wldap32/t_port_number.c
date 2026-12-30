/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A session uses the low 16 bits of the port number it is given, and TLS on the two secure ports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The host C library has wide characters of another size and no _strnicmp */
#define wcsdup wldap32_wcsdup
#define _strnicmp strncasecmp
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static wchar_t *wldap32_wcsdup(const wchar_t *Text);
typedef struct _SOCKET_ADDRESS *PSOCKET_ADDRESS;
#include "dll/win32/wldap32/init.c"
#include <hostcheck.h>

static char Url[256];
static int Session;

static wchar_t *wldap32_wcsdup(const wchar_t *Text)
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

int ldap_initialize(LDAP **Context, const char *Uri)
{
    snprintf(Url, sizeof(Url), "%s", Uri);
    *Context = (LDAP *)&Session;
    return LDAP_SUCCESS;
}

int ldap_set_option(LDAP *Context, int Option, const void *Value)
{
    (void)Context; (void)Option; (void)Value;
    return LDAP_SUCCESS;
}

ULONG map_error(int Error)
{
    return Error;
}

typedef LDAP *(CDECL *PFN_OPEN)(WCHAR *HostName, ULONG PortNumber);

static LDAP * CDECL OpenPlain(WCHAR *HostName, ULONG PortNumber)
{
    return ldap_sslinitW(HostName, PortNumber, FALSE);
}

static LDAP * CDECL OpenSecure(WCHAR *HostName, ULONG PortNumber)
{
    return ldap_sslinitW(HostName, PortNumber, TRUE);
}

static VOID CheckPort(const char *Name, PFN_OPEN Open, WCHAR *HostName, ULONG PortNumber, const char *Expected)
{
    LDAP *Connection;

    Url[0] = 0;
    Connection = Open(HostName, PortNumber);
    HOST_CHECK_MSG(Connection != NULL, "%s with port %u gave no session", Name, PortNumber);
    HOST_CHECK_MSG(!strcmp(Url, Expected), "%s with port %u opened %s, expected %s", Name, PortNumber, Url, Expected);
    if (Connection)
    {
        free(Connection->ld_host);
        free(Connection);
    }
}

int main(void)
{
    static WCHAR One[] = L"server", Two[] = L"first second:3268";

    CheckPort("ldap_init", ldap_initW, One, 389, "ldap://server:389");
    CheckPort("ldap_init", ldap_initW, One, 636, "ldaps://server:636");
    CheckPort("ldap_init", ldap_initW, One, 3268, "ldap://server:3268");
    CheckPort("ldap_init", ldap_initW, One, 3269, "ldaps://server:3269");
    CheckPort("ldap_init", ldap_initW, One, 65535, "ldap://server:65535");
    CheckPort("ldap_init", ldap_initW, One, 65536 + 389, "ldap://server:389");
    CheckPort("ldap_init", ldap_initW, One, 65536 + 636, "ldaps://server:636");
    CheckPort("ldap_init", ldap_initW, One, 65536 + 3269, "ldaps://server:3269");
    CheckPort("ldap_init", ldap_initW, One, 4294967295u, "ldap://server:65535");
    CheckPort("ldap_init", ldap_initW, Two, 4294967295u, "ldap://first:65535 ldap://second:3268");
    CheckPort("ldap_open", ldap_openW, One, 65536 + 389, "ldap://server:389");
    CheckPort("ldap_open", ldap_openW, One, 65536 + 636, "ldaps://server:636");
    CheckPort("ldap_open", ldap_openW, One, 3269, "ldaps://server:3269");
    CheckPort("ldap_sslinit", OpenPlain, One, 65536 + 389, "ldap://server:389");
    CheckPort("ldap_sslinit", OpenPlain, One, 65536 + 636, "ldaps://server:636");
    CheckPort("ldap_sslinit", OpenPlain, One, 3269, "ldaps://server:3269");
    CheckPort("ldap_sslinit", OpenSecure, One, 65536 + 389, "ldaps://server:389");
    CheckPort("ldap_sslinit", OpenSecure, One, 3269, "ldaps://server:3269");
    CheckPort("cldap_open", cldap_openW, One, 65536 + 389, "cldap://server:389");
    return HOST_CHECK_DONE();
}
