/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A name joined to a normalized parent keeps its full length past what a counted string holds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/fsrtl/dirnotify.c"
#include <hostrt.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static VOID Fill(PSTRING String, USHORT Bytes, CHAR Value)
{
    String->Buffer = malloc(Bytes);
    memset(String->Buffer, Value, Bytes);
    String->Length = String->MaximumLength = Bytes;
}

/* A 65,000-byte normalized parent and a 1,000-byte name: 66,002 bytes joined */
static int Child(BOOLEAN Match)
{
    STRING Parent, Target;
    NOTIFY_NAME Joined;
    ULONG Relative = 0;

    Fill(&Parent, 65000, 'p');
    Fill(&Target, 1400, 't');
    FsRtlpJoinNormalizedName(&Parent, &Target, 400, &Joined);
    if (!Joined.Buffer || Joined.Length != 66002 || Joined.Buffer[64999] != 'p' ||
        *(WCHAR *)&Joined.Buffer[65000] != L'\\' || Joined.Buffer[66001] != 't')
        return 2;
    if (!Match)
        return 0;
    return FsRtlpNameIsUnder(&Parent, &Joined, 65002, FALSE, &Relative) && Relative == 65002 ? 0 : 2;
}

static VOID Run(BOOLEAN Match, const char *What)
{
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(Child(Match));
    waitpid(Pid, &Status, 0);
    HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s", What);
}

int main(void)
{
    STRING Parent, Target;
    NOTIFY_NAME Joined;

    Fill(&Parent, 20, 'p');
    Fill(&Target, 30, 't');
    FsRtlpJoinNormalizedName(&Parent, &Target, 20, &Joined);
    HOST_CHECK_MSG(Joined.Buffer && Joined.Length == 32 && Joined.Buffer[0] == 'p' &&
                   *(WCHAR *)&Joined.Buffer[20] == L'\\' && Joined.Buffer[22] == 't',
                   "a normalized parent name and a target were not joined");
    Run(FALSE, "a normalized parent name and a target longer together than a counted string were not joined whole");
    Run(TRUE, "the watcher of a long normalized parent did not find the target in its own directory");
    return HOST_CHECK_DONE();
}
