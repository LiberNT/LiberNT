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

/* argv: the probe's assembly without the pool alignment options, as a kernel module and as a UEFI application */
int main(int argc, char **argv)
{
    int Plain, Kernel, Efi;

    if (argc != 4)
        return 2;
    Plain = CountHints(argv[1], 0);
    Kernel = CountHints(argv[2], 1);
    Efi = CountHints(argv[3], 1);
    HOST_CHECK_MSG(Plain > 0, "the probe compiles to no hinted NEON access without the pool alignment options; it reproduces nothing");
    HOST_CHECK_MSG(Kernel == 0, "set_module_type compiles a kernel-mode module with %d hinted NEON accesses", Kernel);
    HOST_CHECK_MSG(Efi == 0, "bootloader_efi_application compiles a UEFI application with %d hinted NEON accesses", Efi);
    return HOST_CHECK_DONE();
}
