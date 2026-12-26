/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A debugging choice of the boot menu replaces the network debugger mode the boot entry carries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../bootloader/winload/startup.c"

#undef printf
int printf(const char *, ...);

#define BM_PROFILE_DEBUGGING          1
#define BM_PROFILE_REMOTE_DEBUGGING   2
#define BM_PROFILE_ISOLATED_DEBUGGING 3

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

static CHAR Options[512];

static ULONG Count(PCSTR Name)
{
    SIZE_T Length = strlen(Name);
    PCSTR Cursor = Options;
    ULONG Found = 0;

    while ((Cursor = strstr(Cursor, Name)) != NULL)
    {
        if ((Cursor == Options || Cursor[-1] == ' ') &&
            (Name[Length - 1] == '=' || !Cursor[Length] || Cursor[Length] == ' '))
        {
            Found++;
        }
        Cursor += Length;
    }
    return Found;
}

static void Choose(ULONG Profile, PCSTR Stored)
{
    BM_STARTUP Startup;

    RtlZeroMemory(&Startup, sizeof(Startup));
    Startup.Profile = Profile;
    strcpy(Options, Stored);
    AppendBootTimeOptions(Options, sizeof(Options), &Startup);
}

int main(void)
{
    static const PCSTR Stored[] =
    {
        "",
        "KDWATCHDOG=0 DEBUGPORT=FILE",
        "KDWATCHDOG=0 DEBUGPORT=FILE DEBUGPORT=NET LOCAL_BROADCAST=1",
        "DEBUG DEBUGPORT=NET DEBUGPORT=COM1 DEBUGPORT=FILE DEBUGPORT=SCREEN LOCAL_BROADCAST=1 CRASH_RELAY=1 KDWATCHDOG=0",
        "local_broadcast=1 crash_relay=1 KDWATCHDOG=0",
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Stored); i++)
    {
        Choose(0, Stored[i]);
        CHECK(!strcmp(Options, Stored[i]));

        Choose(BM_PROFILE_DEBUGGING, Stored[i]);
        CHECK(Count("DEBUGPORT=NET") == 1);
        CHECK(Count("LOCAL_BROADCAST=1") == 1 && Count("LOCAL_BROADCAST=") == 1);
        CHECK(Count("CRASH_RELAY=1") == 1 && Count("CRASH_RELAY=") == 1);

        Choose(BM_PROFILE_ISOLATED_DEBUGGING, Stored[i]);
        CHECK(Count("DEBUGPORT=NET") == 1);
        CHECK(Count("LOCAL_BROADCAST=1") == 1 && Count("LOCAL_BROADCAST=") == 1);
        CHECK(!Count("CRASH_RELAY="));

#ifdef REMOTE_ASSISTANCE
        Choose(BM_PROFILE_REMOTE_DEBUGGING, Stored[i]);
        CHECK(Count("DEBUG") && Count("DEBUGPORT=NET") == 1);
        CHECK(!Count("LOCAL_BROADCAST=") && !Count("local_broadcast="));
        CHECK(!Count("CRASH_RELAY=") && !Count("crash_relay="));
        CHECK(!i || Count("KDWATCHDOG=0") == 1);
#endif
    }

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
