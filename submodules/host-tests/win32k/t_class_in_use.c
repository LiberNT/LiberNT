/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A class whose process is gone lives as long as its last window
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/class.c"
#include <hostrt.h>
#include "session.h"

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kSystemClassSessionPart };
static PRTL_ATOM_TABLE HostAtomTable;
static ULONG DeletedAtoms;

PRTL_ATOM_TABLE *W32kUserAtomTableOf(VOID) { return &HostAtomTable; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return TRUE; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return TRUE; }
VOID W32kFreeClassDce(PW32K_CLASS Class) { Class->Dce = NULL; }
VOID W32kDestroySystemIcon(HICON Icon) { HOST_CHECK(Icon == NULL); }
VOID W32kFreeCallProcs(PW32K_CLASS Class) { HOST_CHECK(IsListEmpty(&Class->CallProcs)); }

NTSTATUS NTAPI RtlDeleteAtomFromAtomTable(PRTL_ATOM_TABLE AtomTable, RTL_ATOM Atom)
{
    (VOID)AtomTable;
    (VOID)Atom;
    DeletedAtoms++;
    return STATUS_SUCCESS;
}

static PW32K_CLASS AddClass(PW32K_PROCESS Process, LONG Windows)
{
    PW32K_CLASS Class = ExAllocatePoolZero(PagedPool, sizeof(*Class), W32K_TAG_CLASS);

    HOST_CHECK(Class != NULL);
    Class->Owner = Process;
    Class->Atom = MAXINTATOM + 1;
    Class->Windows = Windows;
    InitializeListHead(&Class->Views);
    InitializeListHead(&Class->CallProcs);
    InsertTailList(&W32kFullProcess(Process)->Classes, &Class->Link);
    return Class;
}

int main(void)
{
    static W32K_FULL_PROCESS FullProcess;
    static W32K_PROCESS Process;
    PW32K_CLASS Used;

    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    InitializeListHead(&FullProcess.Classes);
    Process.FullState = &FullProcess;
    AddClass(&Process, 0);
    Used = AddClass(&Process, 2);
    AddClass(&Process, 0);

    W32kDestroyProcessClasses(&Process);
    HOST_CHECK(IsListEmpty(&FullProcess.Classes));
    HOST_CHECK_MSG(DeletedAtoms == 2, "%u classes are freed with the process", (unsigned)DeletedAtoms);
    if (DeletedAtoms != 2)
        return HOST_CHECK_DONE();
    HOST_CHECK(Used->Owner == NULL);
    HOST_CHECK(Used->Windows == 2);
#ifdef W32K_CLASS_ORPHANED
    W32kReleaseWindowClass(Used);
    HOST_CHECK(DeletedAtoms == 2);
    W32kReleaseWindowClass(Used);
#endif
    HOST_CHECK_MSG(DeletedAtoms == 3, "the class stays after its last window");
    return HOST_CHECK_DONE();
}
