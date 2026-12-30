/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SafeBoot whitelists carry PlugPlay and the device classes of the input stacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%u: %s\n", Section, __LINE__, #e); } } while (0)

/* The service manager starts a service in safe boot only when its service name or group
 * name is a subkey of Control\SafeBoot\Minimal or Control\SafeBoot\Network
 * (ScmIsSafeBootServiceAllowed in base/system/services/database.c), and the driver
 * loader applies the same rule to boot-start drivers (IopCheckSafeBootDriver in
 * ntos/io/iomgr/drvobj.c). PlugPlay must therefore be listed under both keys: LiveCD
 * setup starts it through EnableUserModePnpManager and aborts without it.
 *
 * The keyboard and pointer stacks need no service or group entries of their own. A
 * device whose class GUID is listed with a key loads its whole driver stack through
 * PiIsSafeBootDeviceClass() (ntos/io/pnpmgr/pnpstate.c) and IopLoadDriverForDevice(),
 * even when the service and its group are not listed. The classes of the input stacks
 * are in the stock lists under both keys; the test pins them so that removing one fails
 * here before Safe Mode loses its input devices. */
static const char *const RequiredServices[] =
{
    "PlugPlay",
};

static const char *const RequiredDeviceClasses[] =
{
    "{4D36E96B-E325-11CE-BFC1-08002BE10318}", /* Keyboard */
    "{4D36E96F-E325-11CE-BFC1-08002BE10318}", /* Mouse */
    "{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}", /* Human Interface Devices */
    "{36FC9E60-C465-11CF-8056-444553540000}", /* Universal Serial Bus controllers */
};

#define SERVICE_COUNT (sizeof(RequiredServices) / sizeof(RequiredServices[0]))
#define CLASS_COUNT (sizeof(RequiredDeviceClasses) / sizeof(RequiredDeviceClasses[0]))

static const char RegistryHive[] = LIBERNT_SOURCE_ROOT "/image/data/hivesys.inf";
static const char MinimalPrefix[] = "HKLM,\"SYSTEM\\CurrentControlSet\\Control\\SafeBoot\\Minimal\\";
static const char NetworkPrefix[] = "HKLM,\"SYSTEM\\CurrentControlSet\\Control\\SafeBoot\\Network\\";

static unsigned Checks, Failures;
static const char *Section = "";

static void
CheckSection(const char *Data, const char *Prefix, const char *SectionName)
{
    const size_t PrefixLen = strlen(Prefix);
    int ServiceFound[SERVICE_COUNT], ClassFound[CLASS_COUNT];
    char ServiceType[SERVICE_COUNT][32];
    const char *Line;
    unsigned i;

    Section = SectionName;
    memset(ServiceFound, 0, sizeof(ServiceFound));
    memset(ClassFound, 0, sizeof(ClassFound));
    memset(ServiceType, 0, sizeof(ServiceType));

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
                    for (i = 0; i < SERVICE_COUNT; i++)
                    {
                        if (strcmp(Key, RequiredServices[i]) == 0)
                        {
                            /* the default value is the last quoted field of the line */
                            const char *Quote;
                            const char *Close = NULL;
                            const char *Open = NULL;

                            ServiceFound[i] = 1;
                            for (Quote = KeyEnd; Quote < End; Quote++)
                            {
                                if (*Quote == '"')
                                {
                                    Open = Close;
                                    Close = Quote;
                                }
                            }
                            if (Open != NULL && Close > Open + 1 &&
                                (size_t)(Close - Open - 1) < sizeof(ServiceType[i]))
                            {
                                size_t TypeLen = Close - Open - 1;

                                memcpy(ServiceType[i], Open + 1, TypeLen);
                                ServiceType[i][TypeLen] = '\0';
                            }
                        }
                    }
                    for (i = 0; i < CLASS_COUNT; i++)
                    {
                        if (strcmp(Key, RequiredDeviceClasses[i]) == 0)
                            ClassFound[i] = 1;
                    }
                }
            }
        }

        if (End == NULL)
            break;
        Line = End + 1;
    }

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        CHECK(ServiceFound[i] == 1);
        CHECK(strcmp(ServiceType[i], "Service") == 0);
    }
    for (i = 0; i < CLASS_COUNT; i++)
        CHECK(ClassFound[i] == 1);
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
