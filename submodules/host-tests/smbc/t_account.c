/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SMB client splits an account name into the user and the domain the logon sends
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define SMBC_CREDS_HOST_TEST
#include "base/services/smbc/creds.c"
#include <hostcheck.h>

static const struct
{
    const char *Server;
    const char *Typed;
    const char *User;
    const char *Domain;
} Cases[] =
{
    { "NAS", "eitan", "eitan", "" },
    { "NAS", "\\\\NAS\\eitan", "eitan", "" },
    { "NAS", "\\\\nas\\eitan", "eitan", "" },
    { "NAS", "NAS\\eitan", "eitan", "" },
    { "192.168.1.5", "\\\\192.168.1.5\\eitan", "eitan", "" },
    { "NAS", ".\\eitan", "eitan", "" },
    { "NAS", "WORKGROUP\\eitan", "eitan", "WORKGROUP" },
    { "NAS", "\\\\OTHER\\eitan", "eitan", "OTHER" },
    { "NAS", "eitan@example.com", "eitan@example.com", "" },
    { "NAS", "WORKGROUP\\eitan@home", "eitan@home", "WORKGROUP" },
    { "NAS", "\\eitan", "eitan", "" },
    { "NAS", "NASTY\\eitan", "eitan", "NASTY" },
    { "NAS", "\xD7\x90\xD7\x99\xD7\xAA\xD7\x9F", "\xD7\x90\xD7\x99\xD7\xAA\xD7\x9F", "" },
};

static const char *const Refused[] = { "", "\\", "\\\\", "\\\\NAS", "\\\\NAS\\", "WORKGROUP\\", "WORKGROUP\\a\\b" };

int main(void)
{
    static SMBC_CRED_RECORD Stored, Read;
    static unsigned char Bytes[4096];
    size_t Index, Size;

    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        memset(&Stored, 0, sizeof(Stored));
        strcpy(Stored.Server, Cases[Index].Server);
        strcpy(Stored.User, Cases[Index].Typed);
        Size = SmbcCredEncode(&Stored, Bytes, sizeof(Bytes));
        HOST_CHECK_MSG(SmbcCredDecode(Bytes, Size, &Read) == 1, "%s: the record was refused", Cases[Index].Typed);
        HOST_CHECK_MSG(strcmp(Read.User, Cases[Index].User) == 0, "%s: the logon sends the user '%s'",
                       Cases[Index].Typed, Read.User);
        HOST_CHECK_MSG(strcmp(Read.Domain, Cases[Index].Domain) == 0, "%s: the logon sends the domain '%s'",
                       Cases[Index].Typed, Read.Domain);
    }
    for (Index = 0; Index < sizeof(Refused) / sizeof(Refused[0]); Index++)
    {
        memset(&Stored, 0, sizeof(Stored));
        strcpy(Stored.Server, "NAS");
        strcpy(Stored.User, Refused[Index]);
        Size = SmbcCredEncode(&Stored, Bytes, sizeof(Bytes));
        HOST_CHECK_MSG(SmbcCredDecode(Bytes, Size, &Read) == 0, "'%s' was taken as the user '%s'",
                       Refused[Index], Read.User);
    }

    memset(&Stored, 0, sizeof(Stored));
    strcpy(Stored.Server, "NAS");
    strcpy(Stored.User, "eitan");
    strcpy(Stored.Domain, "WORKGROUP");
    Size = SmbcCredEncode(&Stored, Bytes, sizeof(Bytes));
    HOST_CHECK(SmbcCredDecode(Bytes, Size, &Read) == 1);
    HOST_CHECK_MSG(strcmp(Read.User, "eitan") == 0 && strcmp(Read.Domain, "WORKGROUP") == 0,
                   "a record that already names its domain changed to '%s' and '%s'", Read.Domain, Read.User);

    memset(&Stored, 0, sizeof(Stored));
    strcpy(Stored.Server, "NAS");
    for (Index = 0; Index < 256; Index++)
    {
        strcat(Stored.User, "\xD7\x90");
        strcat(Stored.Domain, "\xD7\x91");
        strcat((char *)Stored.Password, "\xD7\x92");
    }
    Stored.PasswordLength = 512;
    Size = SmbcCredEncode(&Stored, Bytes, sizeof(Bytes));
    HOST_CHECK(Size != 0 && SmbcCredDecode(Bytes, Size, &Read) == 1);
    HOST_CHECK(strcmp(Read.User, Stored.User) == 0 && strcmp(Read.Domain, Stored.Domain) == 0 &&
               Read.PasswordLength == 512 && memcmp(Read.Password, Stored.Password, 512) == 0);
    return HOST_CHECK_DONE();
}
