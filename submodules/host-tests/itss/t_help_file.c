/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read a compressed member of help files whose sizes do not fit together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hostwin.h"
#include <sys/wait.h>
#include <unistd.h>
#include "chm_lib.h"
#include "HelpFile.h"
#include "HelpFileCases.h"

PUCHAR HostFile;
ULONG HostFileSize;
LONGLONG HostPosition;

static int
RunCase(const HELP_FILE_CASE *Case)
{
    struct chmFile *File;
    struct chmUnitInfo Unit;
    PUCHAR Output;
    LONGLONG Read;
    ULONG i;
    int Failures = 0;

    HostFile = malloc(HELP_FILE_SIZE);
    HostFileSize = BuildHelpFile(HostFile, &Case->Options);
    File = chm_openW(L"a.chm");
    if (!File)
        return 1;
    if (chm_resolve_object(File, L"/a.txt", &Unit) != CHM_RESOLVE_SUCCESS)
        return 1;
    for (i = 0; i < 2; i++)
    {
        Output = calloc(1, Case->Request);
        Read = chm_retrieve_object(File, &Unit, Output, 0, Case->Request);
        if (Read != Case->Length)
        {
            printf("%s: read %u gave %lld bytes instead of %u\n", Case->Name, i, (long long)Read, Case->Length);
            Failures++;
        }
        if (!CheckContent(Case, Output, Read))
        {
            printf("%s: read %u gave other bytes\n", Case->Name, i);
            Failures++;
        }
        free(Output);
    }
    chm_close(File);
    free(HostFile);
    return Failures;
}

int
main(void)
{
    unsigned int i, Failures = 0;
    int Status;
    pid_t Child;

    for (i = 0; i < sizeof(HelpFileCases) / sizeof(HelpFileCases[0]); i++)
    {
        fflush(stdout);
        Child = fork();
        if (Child == 0)
        {
            Status = RunCase(&HelpFileCases[i]);
            fflush(stdout);
            _exit(Status);
        }
        waitpid(Child, &Status, 0);
        if (Status)
        {
            printf("%s: ended with 0x%x\n", HelpFileCases[i].Name, Status);
            Failures++;
        }
    }
    printf("%u cases, %u failures\n", i, Failures);
    return Failures != 0;
}
