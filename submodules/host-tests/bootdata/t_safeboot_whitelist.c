/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SafeBoot whitelists carry every service and driver group Safe Mode needs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%u: %s\n", Section, __LINE__, #e); } } while (0)

/* The service manager starts a service in safe boot only when its service name or group
 * name is a subkey of Control\SafeBoot\Minimal or Control\SafeBoot\Network
 * (ScmIsSafeBootServiceAllowed in base/system/services/database.c), and the boot loader
 * applies the same rule to boot-start drivers. Safe Mode therefore needs every entry
 * below under both keys: the user-mode PnP manager service (PlugPlay, which LiveCD
 * setup starts through EnableUserModePnpManager) and the groups of the keyboard and
 * pointer stacks (i8042prt and kbdhid, kbdclass, mouclass and mouhid, hidusb). The
 * default value of each key is the label Windows writes there. */
static const struct
{
    const char *Key;
    const char *Type;
} Required[] =
{
    { "PlugPlay",       "Service" },
    { "Keyboard Class", "Driver Group" },
    { "Keyboard Port",  "Driver Group" },
    { "Pointer Class",  "Driver Group" },
    { "Pointer Port",   "Driver Group" },
    { "Extended Base",  "Driver Group" },
};

#define REQUIRED_COUNT (sizeof(Required) / sizeof(Required[0]))

static const char RegistryHive[] = REACTOS_SOURCE_ROOT "/image/data/hivesys.inf";
static const char MinimalPrefix[] = "HKLM,\"SYSTEM\\CurrentControlSet\\Control\\SafeBoot\\Minimal\\";
static const char NetworkPrefix[] = "HKLM,\"SYSTEM\\CurrentControlSet\\Control\\SafeBoot\\Network\\";

static unsigned Checks, Failures;
static const char *Section = "";

static void
CheckSection(const char *Data, const char *Prefix, const char *SectionName)
{
    const size_t PrefixLen = strlen(Prefix);
    int Found[REQUIRED_COUNT];
    char Types[REQUIRED_COUNT][32];
    const char *Line;
    unsigned i;

    Section = SectionName;
    memset(Found, 0, sizeof(Found));
    memset(Types, 0, sizeof(Types));

    for (Line = Data; *Line != '\0'; )
    {
        const char *End = strchr(Line, '\n');
        size_t Len = (End != NULL ? End : Line + strlen(Line)) - Line;

        if (Len > PrefixLen && strncmp(Line, Prefix, PrefixLen) == 0)
        {
            const char *KeyStart = Line + PrefixLen;
            const char *KeyEnd = memchr(KeyStart, '"', Len - PrefixLen);

            if (KeyEnd != NULL)
            {
                char Key[64];
                size_t KeyLen = KeyEnd - KeyStart;

                if (KeyLen < sizeof(Key))
                {
                    memcpy(Key, KeyStart, KeyLen);
                    Key[KeyLen] = '\0';
                    for (i = 0; i < REQUIRED_COUNT; i++)
                    {
                        if (strcmp(Key, Required[i].Key) == 0)
                        {
                            /* the default value is the last quoted field of the line */
                            const char *Quote;
                            const char *Close = NULL;
                            const char *Open = NULL;

                            Found[i] = 1;
                            for (Quote = KeyEnd; Quote < End; Quote++)
                            {
                                if (*Quote == '"')
                                {
                                    Open = Close;
                                    Close = Quote;
                                }
                            }
                            if (Open != NULL && Close > Open + 1 &&
                                (size_t)(Close - Open - 1) < sizeof(Types[i]))
                            {
                                size_t TypeLen = Close - Open - 1;

                                memcpy(Types[i], Open + 1, TypeLen);
                                Types[i][TypeLen] = '\0';
                            }
                        }
                    }
                }
            }
        }

        if (End == NULL)
            break;
        Line = End + 1;
    }

    for (i = 0; i < REQUIRED_COUNT; i++)
    {
        CHECK(Found[i] == 1);
        CHECK(strcmp(Types[i], Required[i].Type) == 0);
    }
}

int
main(void)
{
    FILE *File = fopen(RegistryHive, "rb");
    long Size;
    char *Data;

    if (File == NULL)
    {
        fprintf(stderr, "cannot open %s\n", RegistryHive);
        return 2;
    }
    fseek(File, 0, SEEK_END);
    Size = ftell(File);
    fseek(File, 0, SEEK_SET);
    Data = malloc(Size + 1);
    if (Data == NULL)
    {
        fclose(File);
        return 2;
    }
    if (fread(Data, 1, Size, File) != (size_t)Size)
    {
        fclose(File);
        free(Data);
        return 2;
    }
    Data[Size] = '\0';
    fclose(File);

    CheckSection(Data, MinimalPrefix, "Minimal");
    CheckSection(Data, NetworkPrefix, "Network");
    free(Data);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
