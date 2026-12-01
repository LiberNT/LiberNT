/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The engine's configuration file of this round
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * \SystemRoot\system32\smbc.conf, read once at START: 'key = value' lines with the
 * keys user, password, domain, server (optional: the one server served) and
 * timeout (seconds per command). The credential store of the plan (A5.2) replaces
 * it in M1d; until then every logon gets this one account. The password is copied
 * into the configuration and handed to libsmb2, and is never logged.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "smbc.h"

static char *
SmbcTrim(char *Text)
{
    char *End;

    while (*Text == ' ' || *Text == '\t')
        Text++;
    End = Text + strlen(Text);
    while (End > Text && (End[-1] == ' ' || End[-1] == '\t'))
        *--End = 0;
    return Text;
}

static VOID
SmbcConfigSet(SMBC_CONFIG *Config, const char *Key, const char *Value)
{
    if (_stricmp(Key, "user") == 0)
        lstrcpynA(Config->User, Value, sizeof(Config->User));
    else if (_stricmp(Key, "password") == 0)
        lstrcpynA(Config->Password, Value, sizeof(Config->Password));
    else if (_stricmp(Key, "domain") == 0)
        lstrcpynA(Config->Domain, Value, sizeof(Config->Domain));
    else if (_stricmp(Key, "server") == 0)
        MultiByteToWideChar(CP_ACP, 0, Value, -1, Config->Server, SMBC_MAX_NAME + 1);
    else if (_stricmp(Key, "timeout") == 0)
    {
        Config->TimeoutS = (ULONG)atoi(Value);
        if (Config->TimeoutS < 5 || Config->TimeoutS > 120)
            Config->TimeoutS = 30;
    }
    else if (_stricmp(Key, "signing") == 0)
        Config->Sign = atoi(Value) != 0;
    else
        SmbcLog("smbc: config: unknown key '%s'\n", Key);
}

BOOL
SmbcConfigLoad(SMBC_CONFIG *Config)
{
    WCHAR WindowsDirectory[MAX_PATH];
    CHAR Path[MAX_PATH];
    FILE *File;
    char Line[512], *Separator;

    RtlZeroMemory(Config, sizeof(SMBC_CONFIG));
    Config->TimeoutS = 30;
    Config->Sign = TRUE;

    if (GetWindowsDirectoryW(WindowsDirectory, ARRAYSIZE(WindowsDirectory)) == 0)
        return FALSE;
    _snprintf(Path, sizeof(Path) - 1, "%S\\system32\\smbc.conf", WindowsDirectory);
    Path[sizeof(Path) - 1] = 0;
    File = fopen(Path, "r");
    if (File == NULL)
    {
        SmbcLog("smbc: no configuration file %s\n", Path);
        return FALSE;
    }

    while (fgets(Line, sizeof(Line), File) != NULL)
    {
        Line[strcspn(Line, "\r\n")] = 0;
        Separator = strchr(Line, '=');
        if (Separator == NULL || Line[0] == '#')
            continue;
        *Separator = 0;
        SmbcConfigSet(Config, SmbcTrim(Line), SmbcTrim(Separator + 1));
    }
    fclose(File);

    SmbcLog("smbc: config: user %s domain %s server %S timeout %lu s signing %d\n",
            Config->User, Config->Domain, Config->Server, Config->TimeoutS, Config->Sign);
    return Config->User[0] != 0;
}
