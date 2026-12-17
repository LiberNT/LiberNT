/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interface link and reference key names longer than a counted string holds are refused
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/devinterface.c"
#include <hostrt.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

/* Each block ends at an inaccessible page, so a write past it faults */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    size_t Page = getpagesize(), Pages = (NumberOfBytes + Page - 1) / Page + 1;
    char *Block = mmap(NULL, Pages * Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);

    if (Block == MAP_FAILED)
        return NULL;
    mprotect(Block + (Pages - 1) * Page, Page, PROT_NONE);
    return Block + (Pages - 1) * Page - ((NumberOfBytes + 1) & ~(size_t)1);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
}

VOID NTAPI ExFreePool(PVOID P)
{
}

NTSTATUS NTAPI RtlStringFromGUID(REFGUID Guid, PUNICODE_STRING GuidString)
{
    static const WCHAR Text[] = L"{6BDD1FC6-810F-11D0-BEC7-08002BE2092F}";

    GuidString->Buffer = ExAllocatePoolWithTag(PagedPool, sizeof(Text), 'tseT');
    memcpy(GuidString->Buffer, Text, sizeof(Text));
    GuidString->Length = sizeof(Text) - sizeof(WCHAR);
    GuidString->MaximumLength = sizeof(Text);
    return STATUS_SUCCESS;
}

static VOID Fill(PUNICODE_STRING String, USHORT Bytes, WCHAR Character)
{
    USHORT i;

    String->Buffer = malloc(Bytes + sizeof(WCHAR));
    for (i = 0; i < Bytes / sizeof(WCHAR); i++)
        String->Buffer[i] = Character;
    String->Length = String->MaximumLength = Bytes;
}

static int Child(int Case)
{
    static const GUID Guid;
    UNICODE_STRING Instance, Reference, Name;
    NTSTATUS Status;

    if (Case == 0)
    {
        static const WCHAR Expected[] = L"\\??\\ROOT#X#0000#{6BDD1FC6-810F-11D0-BEC7-08002BE2092F}\\ref";
        static WCHAR Path[] = L"ROOT\\X\\0000";
        static WCHAR Ref[] = L"ref";

        Instance.Buffer = Path;
        Instance.Length = Instance.MaximumLength = sizeof(Path) - sizeof(WCHAR);
        Reference.Buffer = Ref;
        Reference.Length = Reference.MaximumLength = sizeof(Ref) - sizeof(WCHAR);
        Status = IopBuildInterfaceName(&Instance, &Guid, &Reference, FALSE, &Name);
        return Status == STATUS_SUCCESS && Name.Length == sizeof(Expected) - sizeof(WCHAR) &&
               !memcmp(Name.Buffer, Expected, Name.Length) ? 0 : 2;
    }
    if (Case == 1)
    {
        Fill(&Instance, 400, L'I');
        Fill(&Reference, 65200, L'r');
        Status = IopBuildInterfaceName(&Instance, &Guid, &Reference, FALSE, &Name);
        return Status == STATUS_INVALID_PARAMETER ? 0 : 2;
    }
    Fill(&Reference, 65534, L'r');
    Status = IopBuildReferenceKeyName(&Reference, L"\\Control", &Name);
    return Status == STATUS_INVALID_PARAMETER ? 0 : 2;
}

static VOID Run(int Case, const char *Crash, const char *Wrong)
{
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(Child(Case));
    waitpid(Pid, &Status, 0);
    HOST_CHECK_MSG(WIFEXITED(Status), "%s", Crash);
    HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s", Wrong);
}

int main(void)
{
    Run(0, "building an ordinary interface link name crashed", "an ordinary interface link name was not built");
    Run(1, "an interface link name longer than a counted string holds overran its buffer",
        "an interface link name longer than a counted string holds was not refused");
    Run(2, "a reference key name longer than a counted string holds overran its buffer",
        "a reference key name longer than a counted string holds came back cut short");
    return HOST_CHECK_DONE();
}
