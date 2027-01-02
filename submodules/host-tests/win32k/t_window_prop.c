/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A compositor frame property set or removed on a composed window redraws it in the next frame
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/window.c"
#include <hostrt.h>
#include <string.h>

#define ATOM_BASE 0xC001
#define MAX_ATOMS 8

typedef struct _TEST_ATOM
{
    WCHAR Name[64];
    ULONG References;
} TEST_ATOM;

static LONG LockDepth;
static int StationObject;
static int TableObject;
static int RedirectionObject;
static W32K_DESKTOP Desktop;
static W32K_WINDOW Window;
static TEST_ATOM Atoms[MAX_ATOMS];
static ULONG Changes;
static HANDLE ChangedData;
static BOOLEAN ChangedListed;
static ULONG DesktopChanges;
static BOOLEAN HoldListed;

VOID NTAPI W32kEnterUserExclusive(VOID)
{
    HOST_CHECK(LockDepth == 0);
    LockDepth++;
}

VOID NTAPI W32kEnterUserShared(VOID)
{
    HOST_CHECK(LockDepth == 0);
    LockDepth++;
}

VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK(LockDepth == 1);
    LockDepth--;
}

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
VOID NTAPI W32kSetLastError(ULONG Error) { (VOID)Error; }
VOID NTAPI W32kSetLastNtError(NTSTATUS Status) { (VOID)Status; }

PVOID NTAPI W32kValidateUserHandle(HANDLE Handle, W32K_USER_TYPE Type)
{
    HOST_CHECK(LockDepth == 1 && Type == W32kUserWindow);
    return Handle == Window.Header.Handle ? &Window : NULL;
}

PW32K_WINDOW W32kValidateWindowToChange(HWND Handle) { return W32kValidateUserHandle(Handle, W32kUserWindow); }

PVOID NTAPI W32kWindowStationAtomTable(PW32K_WINSTA Station)
{
    HOST_CHECK(Station == (PW32K_WINSTA)&StationObject);
    return &TableObject;
}

static BOOLEAN SameName(PCWSTR First, PCWSTR Second)
{
    while (*First != UNICODE_NULL && *First == *Second)
    {
        First++;
        Second++;
    }
    return *First == *Second;
}

static ULONG NameChars(PCWSTR Name)
{
    ULONG Length = 0;

    while (Name[Length] != UNICODE_NULL)
        Length++;
    return Length;
}

static TEST_ATOM *FindAtom(RTL_ATOM Atom)
{
    if (Atom < ATOM_BASE || Atom >= ATOM_BASE + MAX_ATOMS || Atoms[Atom - ATOM_BASE].References == 0)
        return NULL;
    return &Atoms[Atom - ATOM_BASE];
}

NTSTATUS NTAPI RtlAddAtomToAtomTable(PRTL_ATOM_TABLE Table, PWSTR Name, PRTL_ATOM Atom)
{
    ULONG Index;
    ULONG Free = MAX_ATOMS;

    HOST_CHECK(Table == (PRTL_ATOM_TABLE)&TableObject && NameChars(Name) < ARRAYSIZE(Atoms[0].Name));
    for (Index = 0; Index < MAX_ATOMS; Index++)
    {
        if (Atoms[Index].References != 0 && SameName(Atoms[Index].Name, Name))
        {
            Atoms[Index].References++;
            *Atom = (RTL_ATOM)(ATOM_BASE + Index);
            return STATUS_SUCCESS;
        }
        if (Atoms[Index].References == 0 && Free == MAX_ATOMS)
            Free = Index;
    }
    HOST_CHECK(Free < MAX_ATOMS);
    RtlCopyMemory(Atoms[Free].Name, Name, (NameChars(Name) + 1) * sizeof(WCHAR));
    Atoms[Free].References = 1;
    *Atom = (RTL_ATOM)(ATOM_BASE + Free);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlLookupAtomInAtomTable(PRTL_ATOM_TABLE Table, PWSTR Name, PRTL_ATOM Atom)
{
    ULONG Index;

    HOST_CHECK(Table == (PRTL_ATOM_TABLE)&TableObject);
    for (Index = 0; Index < MAX_ATOMS; Index++)
    {
        if (Atoms[Index].References != 0 && SameName(Atoms[Index].Name, Name))
        {
            *Atom = (RTL_ATOM)(ATOM_BASE + Index);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI RtlDeleteAtomFromAtomTable(PRTL_ATOM_TABLE Table, RTL_ATOM Atom)
{
    TEST_ATOM *Entry = FindAtom(Atom);

    HOST_CHECK(Table == (PRTL_ATOM_TABLE)&TableObject);
    HOST_CHECK_MSG(Entry != NULL, "an atom is deleted more often than it was added");
    if (Entry == NULL)
        return STATUS_INVALID_HANDLE;
    Entry->References--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlQueryAtomInAtomTable(PRTL_ATOM_TABLE Table, RTL_ATOM Atom, PULONG References, PULONG Pins, PWSTR Name,
                                       PULONG NameLength)
{
    TEST_ATOM *Entry = FindAtom(Atom);
    ULONG Bytes;

    HOST_CHECK(Table == (PRTL_ATOM_TABLE)&TableObject && References == NULL && Pins == NULL);
    HOST_CHECK(Name != NULL && NameLength != NULL);
    HOST_CHECK_MSG(LockDepth == 1, "a property name is read without the user lock");
    if (Entry == NULL)
        return STATUS_INVALID_HANDLE;
    Bytes = NameChars(Entry->Name) * sizeof(WCHAR);
    if (*NameLength < Bytes + sizeof(WCHAR))
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Name, Entry->Name, Bytes + sizeof(WCHAR));
    *NameLength = Bytes;
    return STATUS_SUCCESS;
}

VOID W32kCompositionWindowChanged(PW32K_WINDOW Changed)
{
    PW32K_PROPERTY Property;
    RTL_ATOM Atom;

    HOST_CHECK(Changed == &Window && LockDepth == 1);
    Changes++;
    ChangedListed = FALSE;
    ChangedData = NULL;
    if (NT_SUCCESS(RtlLookupAtomInAtomTable((PRTL_ATOM_TABLE)&TableObject, (PWSTR)DWM_PROP_CAPTION_COLOR, &Atom)))
    {
        Property = W32kFindProperty(&Window, Atom);
        ChangedListed = Property != NULL;
        ChangedData = Property != NULL ? Property->Data : NULL;
    }
}

VOID W32kCompositionDesktopChanged(VOID)
{
    RTL_ATOM Atom;

    HOST_CHECK(LockDepth == 1);
    DesktopChanges++;
    HoldListed = NT_SUCCESS(RtlLookupAtomInAtomTable((PRTL_ATOM_TABLE)&TableObject, (PWSTR)DWM_PROP_COMPOSITION_HOLD, &Atom)) &&
                 W32kFindProperty(&Window, Atom) != NULL;
}

static ULONG LiveAtoms(VOID)
{
    ULONG Index;
    ULONG Count = 0;

    for (Index = 0; Index < MAX_ATOMS; Index++)
        Count += Atoms[Index].References;
    return Count;
}

static HWND Handle(VOID)
{
    return (HWND)Window.Header.Handle;
}

static VOID TestFrameProperty(VOID)
{
    RTL_ATOM Atom;

    Changes = 0;
    HOST_CHECK(NtUserSetProp(Handle(), DWM_PROP_CAPTION_COLOR, (HANDLE)5));
    HOST_CHECK_MSG(Changes == 1, "a new frame property does not redraw the window");
    HOST_CHECK_MSG(ChangedListed && ChangedData == (HANDLE)5, "the window is redrawn before the property is stored");
    HOST_CHECK(NtUserSetProp(Handle(), DWM_PROP_CAPTION_COLOR, (HANDLE)6));
    HOST_CHECK_MSG(Changes == 2 && ChangedData == (HANDLE)6, "a changed frame property does not redraw the window");
    HOST_CHECK(LiveAtoms() == 1);

    HOST_CHECK(NT_SUCCESS(RtlLookupAtomInAtomTable((PRTL_ATOM_TABLE)&TableObject, (PWSTR)DWM_PROP_CAPTION_COLOR, &Atom)));
    Atoms[Atom - ATOM_BASE].References++;
    HOST_CHECK(NtUserSetProp(Handle(), (PCWSTR)(ULONG_PTR)Atom, (HANDLE)7));
    HOST_CHECK_MSG(Changes == 3 && ChangedData == (HANDLE)7, "a frame property set by its atom does not redraw the window");

    HOST_CHECK(NtUserRemoveProp(Handle(), DWM_PROP_CAPTION_COLOR) == (HANDLE)7);
    HOST_CHECK_MSG(Changes == 4 && !ChangedListed, "a removed frame property does not redraw the window");
    HOST_CHECK(LiveAtoms() == 1);
    Atoms[Atom - ATOM_BASE].References--;
    HOST_CHECK(LiveAtoms() == 0 && IsListEmpty(&Window.Properties));

    HOST_CHECK(NtUserSetProp(Handle(), L"libernt.DWM.Transition", (HANDLE)9));
    HOST_CHECK_MSG(Changes == 5, "a frame property named in another case does not redraw the window");
    HOST_CHECK(NtUserRemoveProp(Handle(), L"libernt.DWM.Transition") == (HANDLE)9);
    HOST_CHECK(Changes == 6 && LiveAtoms() == 0);
}

static VOID TestOtherProperties(VOID)
{
    static const PCWSTR Names[] = { L"MyProperty", L"LiberNT.Dw", L"LiberNT.DwmCaption", L"LiberNT_Dwm.Caption" };
    ULONG Index;

    Changes = 0;
    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        HOST_CHECK(NtUserSetProp(Handle(), Names[Index], (HANDLE)1));
        HOST_CHECK(NtUserRemoveProp(Handle(), Names[Index]) == (HANDLE)1);
    }
    HOST_CHECK_MSG(Changes == 0, "a property the compositor does not read redraws the window");
    HOST_CHECK(LiveAtoms() == 0);

    Window.Redirection = NULL;
    HOST_CHECK(NtUserSetProp(Handle(), DWM_PROP_CORNER_RADIUS, (HANDLE)8));
    HOST_CHECK(NtUserRemoveProp(Handle(), DWM_PROP_CORNER_RADIUS) == (HANDLE)8);
    HOST_CHECK_MSG(Changes == 0, "a window outside the composition is redrawn");
    Window.Redirection = (PVOID)&RedirectionObject;
    HOST_CHECK(LiveAtoms() == 0 && LockDepth == 0);
}

static VOID TestDesktopProperties(VOID)
{
    Changes = 0;
    DesktopChanges = 0;
    Window.Flags |= W32K_WINDOW_DESKTOP;
    Window.Redirection = NULL;
    HOST_CHECK(NtUserSetProp(Handle(), DWM_PROP_COMPOSITION_HOLD, (HANDLE)0x1235));
    HOST_CHECK_MSG(DesktopChanges == 1 && HoldListed, "a composition setting on the desktop window does not wake the compositor");
    HOST_CHECK(NtUserRemoveProp(Handle(), DWM_PROP_COMPOSITION_HOLD) == (HANDLE)0x1235);
    HOST_CHECK_MSG(DesktopChanges == 2 && !HoldListed, "a removed hold does not wake the compositor");
    HOST_CHECK(NtUserSetProp(Handle(), L"MyProperty", (HANDLE)1));
    HOST_CHECK(NtUserRemoveProp(Handle(), L"MyProperty") == (HANDLE)1);
    HOST_CHECK_MSG(DesktopChanges == 2, "a property of the desktop the compositor does not read wakes it");
    HOST_CHECK_MSG(Changes == 0, "the desktop window is redrawn as a composed window");
    Window.Flags &= ~W32K_WINDOW_DESKTOP;
    Window.Redirection = (PVOID)&RedirectionObject;
    HOST_CHECK(LiveAtoms() == 0 && LockDepth == 0);
}

int main(void)
{
    Desktop.WindowStation = (PW32K_WINSTA)&StationObject;
    Window.Header.Handle = (HANDLE)0x1002;
    Window.Desktop = &Desktop;
    Window.Redirection = (PVOID)&RedirectionObject;
    InitializeListHead(&Window.Properties);
    TestFrameProperty();
    TestOtherProperties();
    TestDesktopProperties();
    return HOST_CHECK_DONE();
}
