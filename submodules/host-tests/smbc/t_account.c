/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SMB client splits an account name into the user and the domain the logon sends
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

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
    static SMBC_CRED_RECORD Record;
    static char Name[1024];
    size_t Index;

    for (Index = 0; Index < sizeof(Cases) / sizeof(Cases[0]); Index++)
    {
        memset(&Record, 0, sizeof(Record));
        strcpy(Record.Server, Cases[Index].Server);
        HOST_CHECK_MSG(SmbcCredSetAccount(&Record, Cases[Index].Typed) == 1, "%s was refused", Cases[Index].Typed);
        HOST_CHECK_MSG(strcmp(Record.User, Cases[Index].User) == 0, "%s: the logon sends the user '%s'",
                       Cases[Index].Typed, Record.User);
        HOST_CHECK_MSG(strcmp(Record.Domain, Cases[Index].Domain) == 0, "%s: the logon sends the domain '%s'",
                       Cases[Index].Typed, Record.Domain);
    }
    for (Index = 0; Index < sizeof(Refused) / sizeof(Refused[0]); Index++)
    {
        memset(&Record, 0, sizeof(Record));
        strcpy(Record.Server, "NAS");
        HOST_CHECK_MSG(SmbcCredSetAccount(&Record, Refused[Index]) == 0, "'%s' was taken as the user '%s'",
                       Refused[Index], Record.User);
    }

    for (Index = 0; Index < 256; Index++)
        strcat(Name, "\xD7\x90");
    HOST_CHECK(SmbcCredSetAccount(&Record, Name) == 1 && strcmp(Record.User, Name) == 0);
    memset(Name, 'x', 800);
    HOST_CHECK(SmbcCredSetAccount(&Record, Name) == 0);
    return HOST_CHECK_DONE();
}
