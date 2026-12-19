/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARM32 kernel-mode and UEFI code never carries a NEON alignment hint above what pool memory guarantees
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>
#include <regex.h>
#include <string.h>

unsigned int HostChecks, HostCheckFailures;

static int CountHints(const char *Path, int Print)
{
    char Line[512];
    regex_t Hinted;
    FILE *File = fopen(Path, "r");
    int Count = 0;

    HOST_CHECK_MSG(File != NULL, "cannot open %s", Path);
    if (!File)
        return -1;
    HOST_CHECK(regcomp(&Hinted, "(^|[^A-Za-z0-9_])v(ld|st)[1-4]\\.[0-9]+[[:space:]].*:(64|128|256)\\]", REG_EXTENDED | REG_NOSUB) == 0);
    while (fgets(Line, sizeof(Line), File))
    {
        if (regexec(&Hinted, Line, 0, NULL, 0) != 0)
            continue;
        Count++;
        if (Print)
            fprintf(stderr, "  hinted: %s", Line);
    }
    regfree(&Hinted);
    fclose(File);
    return Count;
}

static int Wired(FILE *Wiring, const char *Name)
{
    char Key[32];
    int Present;

    rewind(Wiring);
    while (fscanf(Wiring, "%31s %d", Key, &Present) == 2)
        if (!strcmp(Key, Name))
            return Present;
    return 0;
}

/* argv: wiring file, the probe's assembly without and with the pool alignment options */
int main(int argc, char **argv)
{
    FILE *Wiring;
    int Plain, Pool;

    if (argc != 4)
        return 2;
    Wiring = fopen(argv[1], "r");
    HOST_CHECK_MSG(Wiring != NULL, "cannot open %s", argv[1]);
    if (!Wiring)
        return HOST_CHECK_DONE();
    HOST_CHECK_MSG(Wired(Wiring, "Function"), "sdk/cmake/CMakeMacros.cmake has no add_pool_alignment_options");
    HOST_CHECK_MSG(Wired(Wiring, "Kernel"), "set_module_type does not give kernel-mode modules the pool alignment options");
    HOST_CHECK_MSG(Wired(Wiring, "Efi"), "bootloader_efi_application does not give UEFI applications the pool alignment options");
    fclose(Wiring);

    Plain = CountHints(argv[2], 0);
    Pool = CountHints(argv[3], 1);
    HOST_CHECK_MSG(Plain > 0, "the probe compiles to no hinted NEON access without the pool alignment options; it reproduces nothing");
    HOST_CHECK_MSG(Pool == 0, "the pool alignment options still emit %d hinted NEON accesses", Pool);
    return HOST_CHECK_DONE();
}
