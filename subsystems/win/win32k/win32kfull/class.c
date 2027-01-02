/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window classes and the user atom table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_SYSTEM_CLASS_SESSION
{
    LIST_ENTRY SystemClasses;
} W32K_SYSTEM_CLASS_SESSION;

W32K_DEFINE_SESSION_PART(W32kSystemClassSession, W32K_SYSTEM_CLASS_SESSION, NULL);

#define W32kSystemClassSessionOf() W32K_FULL_SESSION(W32kSystemClassSession, W32K_SYSTEM_CLASS_SESSION)

LIST_ENTRY *
W32kSystemClassesOf(VOID)
{
    return &W32kSystemClassSessionOf()->SystemClasses;
}

#define W32K_MAX_ATOM_LENGTH 255

typedef struct _W32K_BUILTIN_CLASS
{
    PCWSTR Name;
    ULONG Style;
    LONG ProcIndex;
    LONG WindowExtra;
    ULONG_PTR Background;
} W32K_BUILTIN_CLASS;

/* The builtin control classes of every process that loads user32, as Wine's win32u registers them */
static const W32K_BUILTIN_CLASS W32kBuiltinClasses[] =
{
    { L"Button", CS_DBLCLKS | CS_VREDRAW | CS_HREDRAW | CS_PARENTDC, W32kProcButton, sizeof(ULONGLONG), 0 },
    { L"ComboBox", CS_PARENTDC | CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW, W32kProcCombo, sizeof(ULONGLONG), 0 },
    { L"ComboLBox", CS_DBLCLKS | CS_SAVEBITS, W32kProcComboLBox, sizeof(ULONGLONG), 0 },
    { L"#32770", CS_SAVEBITS | CS_DBLCLKS, W32kProcDialog, DLGWINDOWEXTRA, 0 },
    { L"#32772", 0, W32kProcIconTitle, 0, 0 },
    { L"IME", 0, W32kProcIme, sizeof(ULONGLONG), 0 },
    { L"ListBox", CS_DBLCLKS | CS_PARENTDC, W32kProcListBox, sizeof(ULONGLONG), 0 },
    /* TODO: Such a window covers the whole screen while it still has the procedure of the class */
    { L"#32769", CS_DBLCLKS, W32kProcDesktop, 0, COLOR_BACKGROUND + 1 },
    { L"#32768", CS_DROPSHADOW | CS_SAVEBITS | CS_DBLCLKS, W32kProcMenu, 3 * sizeof(ULONGLONG), COLOR_MENU + 1 },
    { L"MDIClient", 0, W32kProcMDIClient, 2 * sizeof(ULONGLONG), COLOR_APPWORKSPACE + 1 },
    { L"ScrollBar", CS_DBLCLKS | CS_VREDRAW | CS_HREDRAW | CS_PARENTDC, W32kProcScrollBar, W32K_SCROLL_BAR_EXTRA, 0 },
    { L"Static", CS_DBLCLKS | CS_PARENTDC, W32kProcStatic, sizeof(ULONGLONG), 0 },
    { L"Edit", CS_DBLCLKS | CS_PARENTDC, W32kProcEdit, sizeof(ULONGLONG), 0 },
    { L"Message", 0, W32kProcMessage, sizeof(ULONG), 0 },
};
C_ASSERT(sizeof(W32K_SCROLL_BAR_DATA) <= W32K_SCROLL_BAR_EXTRA);

PCWSTR
W32kBuiltinClassName(
    _In_ ULONG Fnid)
{
    ULONG Index;

    if (!(Fnid & W32K_FNID_BUILTIN))
        return NULL;
    if (Fnid == (W32K_FNID_BUILTIN | W32kProcGhost))
        return L"Ghost";
    for (Index = 0; Index < RTL_NUMBER_OF(W32kBuiltinClasses); Index++)
    {
        if ((ULONG)W32kBuiltinClasses[Index].ProcIndex == (Fnid & ~W32K_FNID_BUILTIN))
            return W32kBuiltinClasses[Index].Name;
    }
    return NULL;
}

static
PW32K_CLASS
W32kAllocateClass(
    _In_ LONG ClassExtra)
{
    PW32K_CLASS Class;

    Class = ExAllocatePoolZero(PagedPool, sizeof(*Class) + ClassExtra, W32K_TAG_CLASS);
    if (Class == NULL)
        return NULL;

    InitializeListHead(&Class->Views);
    InitializeListHead(&Class->CallProcs);
    InitializeListHead(&Class->Link);
    Class->ClassExtra = ClassExtra;
    Class->Extra = (PUCHAR)(Class + 1);
    Class->ProcIndex = W32K_NO_CLIENT_PROC;
    return Class;
}

ULONG_PTR
W32kClassSmallIcon(
    _In_ PW32K_CLASS Class)
{
    return Class->IconSmall != 0 ? Class->IconSmall : Class->SystemIconSmall;
}

static
VOID
W32kFillClassView(
    _In_ PW32K_CLASS Class,
    _Out_ PW32K_CLASS_VIEW View)
{
    View->Style = Class->Style;
    View->Atom = Class->NameAtom;
    View->Flags = Class->Flags & (W32K_CLASS_LOCAL | W32K_CLASS_BUILTIN | W32K_CLASS_ANSI);
    View->ProcIndex = Class->ProcIndex;
    View->ClassExtra = Class->ClassExtra;
    View->WindowExtra = Class->WindowExtra;
    View->Instance = Class->Instance;
    View->WindowProc = Class->WindowProc;
    View->MenuNameA = Class->MenuNameA;
    View->MenuNameW = Class->MenuNameW;
    View->Icon = (ULONG)Class->Icon;
    View->IconSmall = (ULONG)W32kClassSmallIcon(Class);
    View->Cursor = (ULONG)Class->Cursor;
    View->Fnid = Class->Fnid;
    View->Background = Class->Background;
    RtlCopyMemory(View + 1, Class->Extra, Class->ClassExtra);
}

static
VOID
W32kUpdateClassViews(
    _In_ PW32K_CLASS Class)
{
    PW32K_CLASS_DESKTOP_VIEW DesktopView;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = Class->Views.Flink; Entry != &Class->Views; Entry = Entry->Flink)
    {
        DesktopView = CONTAINING_RECORD(Entry, W32K_CLASS_DESKTOP_VIEW, Link);
        W32kFillClassView(Class, DesktopView->View);
    }
}

PW32K_CLASS_VIEW
W32kGetClassView(
    _Inout_ PW32K_CLASS Class,
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_CLASS_DESKTOP_VIEW DesktopView;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = Class->Views.Flink; Entry != &Class->Views; Entry = Entry->Flink)
    {
        DesktopView = CONTAINING_RECORD(Entry, W32K_CLASS_DESKTOP_VIEW, Link);
        if (DesktopView->Desktop == Desktop)
            return DesktopView->View;
    }

    DesktopView = ExAllocatePoolZero(PagedPool, sizeof(*DesktopView), W32K_TAG_CLASS);
    if (DesktopView == NULL)
        return NULL;

    DesktopView->View = W32kAllocateDesktopHeap(Desktop, sizeof(W32K_CLASS_VIEW) + Class->ClassExtra);
    if (DesktopView->View == NULL)
    {
        ExFreePoolWithTag(DesktopView, W32K_TAG_CLASS);
        return NULL;
    }

    DesktopView->Desktop = Desktop;
    W32kFillClassView(Class, DesktopView->View);
    InsertTailList(&Class->Views, &DesktopView->Link);
    return DesktopView->View;
}

static
VOID
W32kReleaseClassViewsOn(
    _Inout_ PW32K_CLASS Class,
    _In_opt_ PW32K_DESKTOP Desktop)
{
    PW32K_CLASS_DESKTOP_VIEW DesktopView;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = Class->Views.Flink; Entry != &Class->Views; Entry = Next)
    {
        Next = Entry->Flink;
        DesktopView = CONTAINING_RECORD(Entry, W32K_CLASS_DESKTOP_VIEW, Link);
        if (Desktop != NULL && DesktopView->Desktop != Desktop)
            continue;

        RemoveEntryList(&DesktopView->Link);
        W32kFreeDesktopHeap(DesktopView->Desktop, DesktopView->View);
        ExFreePoolWithTag(DesktopView, W32K_TAG_CLASS);
    }
}

static
VOID
W32kDestroyClassSmallIcon(
    _Inout_ PW32K_CLASS Class)
{
    HICON Icon = (HICON)Class->SystemIconSmall;

    ASSERT(W32kIsUserLockedExclusive());

    Class->SystemIconSmall = 0;
    W32kDestroySystemIcon(Icon);
}

/* The small icon the system makes from the class icon of a class that has no small icon of its own */
static
VOID
W32kCreateClassSmallIcon(
    _Inout_ PW32K_CLASS Class)
{
    ULONG_PTR Big = Class->Icon;
    HICON Small;

    ASSERT(W32kIsUserLockedExclusive());

    if (Big == 0 || Class->IconSmall != 0 || Class->SystemIconSmall != 0)
        return;
    /* FIXME: the window count pins the class across the copy, so an UnregisterClass meanwhile fails with ERROR_CLASS_HAS_WINDOWS */
    Class->Windows++;
    Small = W32kCopySmallIcon((HICON)Big);
    ASSERT(Class->Windows > 0);
    Class->Windows--;
    if (Small == NULL)
        return;
    if (Class->Icon != Big || Class->IconSmall != 0 || Class->SystemIconSmall != 0)
    {
        W32kDestroySystemIcon(Small);
        return;
    }
    Class->SystemIconSmall = (ULONG_PTR)Small;
    W32kUpdateClassViews(Class);
}

static
VOID
W32kFreeClass(
    _Inout_ PW32K_CLASS Class)
{
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Class->Windows == 0);

    W32kDestroyClassSmallIcon(Class);
    W32kFreeClassDce(Class);
    W32kReleaseClassViewsOn(Class, NULL);
    ASSERT(IsListEmpty(&Class->Views));
    W32kFreeCallProcs(Class);
    ASSERT(IsListEmpty(&Class->CallProcs));
    if (!IsListEmpty(&Class->Link))
        RemoveEntryList(&Class->Link);
    if (Class->Atom >= MAXINTATOM)
    {
        Status = RtlDeleteAtomFromAtomTable(W32kUserAtomTable, Class->Atom);
        ASSERT(NT_SUCCESS(Status));
    }
    if (Class->NameAtom >= MAXINTATOM)
    {
        Status = RtlDeleteAtomFromAtomTable(W32kUserAtomTable, Class->NameAtom);
        ASSERT(NT_SUCCESS(Status));
    }
    ExFreePoolWithTag(Class, W32K_TAG_CLASS);
}

VOID
W32kReleaseDesktopClassViews(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_FULL_PROCESS FullProcess;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = W32kSystemClasses.Flink; Entry != &W32kSystemClasses; Entry = Entry->Flink)
        W32kReleaseClassViewsOn(CONTAINING_RECORD(Entry, W32K_CLASS, Link), Desktop);
    for (FullProcess = W32kNextFullProcess(NULL); FullProcess != NULL; FullProcess = W32kNextFullProcess(FullProcess))
    {
        for (Entry = FullProcess->Classes.Flink; Entry != &FullProcess->Classes; Entry = Entry->Flink)
            W32kReleaseClassViewsOn(CONTAINING_RECORD(Entry, W32K_CLASS, Link), Desktop);
    }
}

VOID
W32kDestroyProcessClasses(
    _Inout_ PW32K_PROCESS W32Process)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(W32Process);
    PW32K_CLASS Class;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&FullProcess->Classes))
    {
        Class = CONTAINING_RECORD(FullProcess->Classes.Flink, W32K_CLASS, Link);
        ASSERT(Class->Owner == W32Process);
        ASSERT(Class->Windows >= 0);
        if (Class->Windows == 0)
        {
            W32kFreeClass(Class);
            continue;
        }
        /* Another thread is still in a call with a window that is gone: the class goes with that window */
        RemoveEntryList(&Class->Link);
        InitializeListHead(&Class->Link);
        Class->Owner = NULL;
        Class->Flags |= W32K_CLASS_ORPHANED;
        W32kDestroyClassSmallIcon(Class);
        W32kReleaseClassViewsOn(Class, NULL);
        W32kFreeCallProcs(Class);
    }
}

VOID
W32kReleaseWindowClass(
    _Inout_ PW32K_CLASS Class)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Class->Windows > 0);

    Class->Windows--;
    if (Class->Windows == 0 && (Class->Flags & W32K_CLASS_ORPHANED))
        W32kFreeClass(Class);
}

NTSTATUS
W32kLookupClassAtom(
    _In_ PUNICODE_STRING Name,
    _Out_ PRTL_ATOM Atom)
{
    PAGED_CODE();

    *Atom = 0;
    if (IS_INTRESOURCE(Name->Buffer))
    {
        *Atom = (RTL_ATOM)(ULONG_PTR)Name->Buffer;
        return *Atom != 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    }
    if (Name->Length == 0)
        return STATUS_INVALID_PARAMETER;

    return RtlLookupAtomInAtomTable(W32kUserAtomTable, Name->Buffer, Atom);
}

/* The low word of an instance handle does not tell modules apart */
static
BOOLEAN
W32kClassServes(
    _In_ PW32K_CLASS Class,
    _In_ ULONG_PTR Instance)
{
    return Instance == 0 || !(Class->Flags & W32K_CLASS_LOCAL) || ((Class->Instance ^ Instance) & ~(ULONG_PTR)0xFFFF) == 0;
}

static
PW32K_CLASS
W32kFindClassIn(
    _In_ PLIST_ENTRY Head,
    _In_ RTL_ATOM Atom,
    _In_ ULONG_PTR Instance)
{
    PW32K_CLASS Class;
    PLIST_ENTRY Entry;

    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
    {
        Class = CONTAINING_RECORD(Entry, W32K_CLASS, Link);
        if (Class->Atom != Atom)
            continue;
        if (W32kClassServes(Class, Instance))
            return Class;
    }
    return NULL;
}

PW32K_CLASS
W32kFindClass(
    _In_ PW32K_PROCESS W32Process,
    _In_ RTL_ATOM Atom,
    _In_ ULONG_PTR Instance)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(W32Process);
    PW32K_CLASS Class = NULL;

    ASSERT(W32kIsUserLocked());

    if (FullProcess != NULL)
        Class = W32kFindClassIn(&FullProcess->Classes, Atom, Instance);
    if (Class == NULL)
        Class = W32kFindClassIn(&W32kSystemClasses, Atom, 0);
    return Class;
}

/* An atom names a class by its version name first, then by the name every version of it shares */
PW32K_CLASS
W32kFindClassByName(
    _In_ PW32K_PROCESS W32Process,
    _In_ PUNICODE_STRING Name,
    _In_ ULONG_PTR Instance)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(W32Process);
    PW32K_CLASS Class;
    PLIST_ENTRY Entry;
    RTL_ATOM Atom;

    if (!NT_SUCCESS(W32kLookupClassAtom(Name, &Atom)))
        return NULL;
    Class = W32kFindClass(W32Process, Atom, Instance);
    if (Class != NULL || FullProcess == NULL || !IS_INTRESOURCE(Name->Buffer))
        return Class;
    for (Entry = FullProcess->Classes.Flink; Entry != &FullProcess->Classes; Entry = Entry->Flink)
    {
        Class = CONTAINING_RECORD(Entry, W32K_CLASS, Link);
        if (Class->NameAtom == Atom &&
            (W32kClassServes(Class, Instance)))
        {
            return Class;
        }
    }
    return NULL;
}

PW32K_CLASS
W32kFindSystemClass(
    _In_ RTL_ATOM Atom)
{
    ASSERT(W32kIsUserLocked());
    return W32kFindClassIn(&W32kSystemClasses, Atom, 0);
}

static
VOID
W32kInsertClass(
    _In_ PLIST_ENTRY Head,
    _Inout_ PW32K_CLASS Class)
{
    if (Class->Flags & W32K_CLASS_LOCAL)
        InsertHeadList(Head, &Class->Link);
    else
        InsertTailList(Head, &Class->Link);
}

NTSTATUS
W32kRegisterSystemClass(
    _In_ PCWSTR Name,
    _In_ ULONG Style,
    _In_ LONG ProcIndex,
    _In_ ULONG Fnid,
    _In_ ULONG_PTR Background)
{
    PW32K_CLASS Class;
    RTL_ATOM Atom;
    RTL_ATOM NameAtom;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Status = RtlAddAtomToAtomTable(W32kUserAtomTable, (PWSTR)Name, &Atom);
    if (NT_SUCCESS(Status))
        Status = RtlAddAtomToAtomTable(W32kUserAtomTable, (PWSTR)Name, &NameAtom);
    if (!NT_SUCCESS(Status))
        return Status;

    Class = W32kAllocateClass(0);
    if (Class == NULL)
        return STATUS_NO_MEMORY;

    Class->Atom = Atom;
    Class->NameAtom = NameAtom;
    Class->Flags = W32K_CLASS_BUILTIN | W32K_CLASS_SERVER_PROC;
    Class->Style = Style;
    Class->ProcIndex = ProcIndex;
    Class->WindowProc = W32K_BUILTIN_WINPROC(ProcIndex);
    Class->Fnid = Fnid;
    Class->Background = Background;
    W32kInsertClass(&W32kSystemClasses, Class);
    return STATUS_SUCCESS;
}

NTSTATUS
W32kInitializeClasses(VOID)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    InitializeListHead(&W32kSystemClasses);
    Status = W32kRegisterSystemClass(L"#32769", CS_DBLCLKS, W32kProcDesktop, W32K_FNID_DESKTOP, COLOR_BACKGROUND + 1);
    if (NT_SUCCESS(Status))
        Status = W32kRegisterSystemClass(L"Message", 0, W32kProcMessage, W32K_FNID_MESSAGE, 0);
    return Status;
}

static
ULONG
W32kQueryAtomName(
    _In_ RTL_ATOM Atom,
    _Out_writes_(W32K_MAX_ATOM_LENGTH + 1) PWCHAR Buffer);

static
VOID
W32kReleaseClassAtom(
    _In_ RTL_ATOM Atom)
{
    if (Atom >= MAXINTATOM)
        RtlDeleteAtomFromAtomTable(W32kUserAtomTable, Atom);
}

/* The class holds its own reference on each atom, also when the caller names it by an atom value */
static
NTSTATUS
W32kAddClassAtom(
    _In_ PUNICODE_STRING Name,
    _Out_ PRTL_ATOM Atom)
{
    PWCHAR Buffer;
    NTSTATUS Status;

    *Atom = 0;
    if (!IS_INTRESOURCE(Name->Buffer))
    {
        if (Name->Length == 0 || Name->Buffer[0] == UNICODE_NULL || Name->Length / sizeof(WCHAR) > W32K_MAX_ATOM_LENGTH)
            return STATUS_INVALID_PARAMETER;
        return RtlAddAtomToAtomTable(W32kUserAtomTable, Name->Buffer, Atom);
    }
    if ((RTL_ATOM)(ULONG_PTR)Name->Buffer < MAXINTATOM)
    {
        *Atom = (RTL_ATOM)(ULONG_PTR)Name->Buffer;
        return *Atom != 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
    }
    Buffer = ExAllocatePoolWithTag(PagedPool, (W32K_MAX_ATOM_LENGTH + 1) * sizeof(WCHAR), W32K_TAG_CLASS);
    if (Buffer == NULL)
        return STATUS_NO_MEMORY;
    Status = W32kQueryAtomName((RTL_ATOM)(ULONG_PTR)Name->Buffer, Buffer) != 0 ?
             RtlAddAtomToAtomTable(W32kUserAtomTable, Buffer, Atom) : STATUS_INVALID_PARAMETER;
    ExFreePoolWithTag(Buffer, W32K_TAG_CLASS);
    return Status;
}

/* The name that the plain and a versioned class of a process share outlives both */
static
VOID
W32kKeepSharedClassName(
    _In_ PW32K_FULL_PROCESS FullProcess,
    _In_ PW32K_CLASS Class)
{
    PW32K_CLASS Other;
    PLIST_ENTRY Entry;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Class->NameAtom != 0);

    if (Class->NameAtom < MAXINTATOM)
        return;
    for (Entry = FullProcess->Classes.Flink; Entry != &FullProcess->Classes; Entry = Entry->Flink)
    {
        Other = CONTAINING_RECORD(Entry, W32K_CLASS, Link);
        if (Other->NameAtom != Class->NameAtom || Other->Atom == Class->Atom)
            continue;
        Status = RtlPinAtomInAtomTable(W32kUserAtomTable, Class->NameAtom);
        ASSERT(NT_SUCCESS(Status));
        return;
    }
}

static
ATOM
W32kRegisterClassLocked(
    _In_ PW32K_PROCESS W32Process,
    _In_ const WNDCLASSEXW *WndClass,
    _In_ PUNICODE_STRING Name,
    _In_ PUNICODE_STRING Version,
    _In_opt_ const W32K_CLIENT_MENU_NAME *MenuName,
    _In_ ULONG Fnid,
    _In_ BOOLEAN Ansi)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(W32Process);
    BOOLEAN Builtin = Fnid != 0;
    BOOLEAN Local = !Builtin && !(WndClass->style & CS_GLOBALCLASS);
    ULONG_PTR Instance = (ULONG_PTR)WndClass->hInstance;
    PW32K_CLASS Existing;
    PW32K_CLASS Class;
    RTL_ATOM Atom;
    RTL_ATOM NameAtom;
    BOOLEAN AnsiProc;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(FullProcess != NULL);

    if (WndClass->cbClsExtra < 0 || WndClass->cbClsExtra > 4096 || WndClass->cbWndExtra < 0 ||
        WndClass->cbWndExtra > 4096)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (!Builtin && FullProcess->Pfns.Initialized && Instance == FullProcess->Pfns.User32)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (Instance == 0)
        Instance = (ULONG_PTR)PsGetProcessSectionBaseAddress(W32Process->Process);

    Status = W32kAddClassAtom(Version, &Atom);
    if (NT_SUCCESS(Status))
    {
        Status = W32kAddClassAtom(Name, &NameAtom);
        if (!NT_SUCCESS(Status))
            W32kReleaseClassAtom(Atom);
    }
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }

    /* A local class may hide a global one of its name, a global class may not be hidden from the start */
    Existing = W32kFindClassIn(&FullProcess->Classes, Atom, Instance);
    if (Existing != NULL && ((Existing->Flags & W32K_CLASS_LOCAL) || !Local))
    {
        W32kReleaseClassAtom(Atom);
        W32kReleaseClassAtom(NameAtom);
        W32kSetLastError(ERROR_CLASS_ALREADY_EXISTS);
        return 0;
    }

    Class = W32kAllocateClass(WndClass->cbClsExtra);
    if (Class == NULL)
    {
        W32kReleaseClassAtom(Atom);
        W32kReleaseClassAtom(NameAtom);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }

    Class->Owner = W32Process;
    Class->Atom = Atom;
    Class->NameAtom = NameAtom;
    Class->Flags = (Local ? W32K_CLASS_LOCAL : 0) | (Builtin ? W32K_CLASS_BUILTIN : 0) | (Ansi ? W32K_CLASS_ANSI : 0);
    Class->Style = WndClass->style;
    Class->WindowExtra = WndClass->cbWndExtra;
    Class->Instance = Instance;
    Class->WindowProc = (ULONG_PTR)WndClass->lpfnWndProc;
    Class->Fnid = Fnid;
    Class->Icon = (ULONG_PTR)WndClass->hIcon;
    Class->IconSmall = (ULONG_PTR)WndClass->hIconSm;
    Class->Cursor = (ULONG_PTR)WndClass->hCursor;
    Class->Background = (ULONG_PTR)WndClass->hbrBackground;
    if (MenuName != NULL)
    {
        Class->MenuNameA = (ULONG_PTR)MenuName->NameA;
        Class->MenuNameW = (ULONG_PTR)MenuName->NameW;
        Class->MenuNameUS = (ULONG_PTR)MenuName->NameUS;
    }

    W32kTakeClientProc(FullProcess, Class->WindowProc, (Class->Flags & W32K_CLASS_ANSI) != 0, &Class->ProcIndex,
                       &Class->WindowProc, &AnsiProc);
    if (AnsiProc)
        Class->Flags |= W32K_CLASS_ANSI;
    else
        Class->Flags &= ~W32K_CLASS_ANSI;

    W32kInsertClass(&FullProcess->Classes, Class);
    W32kKeepSharedClassName(FullProcess, Class);
    if (!Builtin)
        W32kCreateClassSmallIcon(Class);
    return NameAtom;
}

NTSTATUS
W32kEnsureBuiltinClasses(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_FULL_PROCESS FullProcess;
    UNICODE_STRING Name;
    WNDCLASSEXW WndClass;
    PW32K_USER_OBJECT Arrow;
    PW32K_USER_OBJECT IBeam;
    PW32K_USER_OBJECT Cursor;
    PW32K_CLASS Desktop;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    FullProcess = W32kFullProcess(W32Thread->Process);
    if (FullProcess == NULL || !FullProcess->Pfns.Initialized || FullProcess->BuiltinsRegistered)
        return STATUS_SUCCESS;

    FullProcess->BuiltinsRegistered = TRUE;
    W32kLoadSystemCursors();
    W32kLoadSystemIcons();
    Arrow = W32kGetSystemCursor(W32kSystemCursorArrow);
    IBeam = W32kGetSystemCursor(W32kSystemCursorIBeam);
    /* The desktop class is registered before any process can load the system cursors */
    ASSERT(!IsListEmpty(&W32kSystemClasses));
    Desktop = CONTAINING_RECORD(W32kSystemClasses.Flink, W32K_CLASS, Link);
    if (Desktop->Cursor == 0 && Desktop->Fnid == W32K_FNID_DESKTOP && Arrow != NULL)
    {
        Desktop->Cursor = (ULONG_PTR)Arrow->Handle;
        W32kUpdateClassViews(Desktop);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(W32kBuiltinClasses); Index++)
    {
        Cursor = (W32kBuiltinClasses[Index].ProcIndex == W32kProcEdit) ? IBeam : Arrow;
        RtlZeroMemory(&WndClass, sizeof(WndClass));
        WndClass.cbSize = sizeof(WndClass);
        WndClass.style = W32kBuiltinClasses[Index].Style;
        WndClass.cbWndExtra = W32kBuiltinClasses[Index].WindowExtra;
        WndClass.hInstance = (HINSTANCE)FullProcess->Pfns.User32;
        WndClass.hbrBackground = (HBRUSH)W32kBuiltinClasses[Index].Background;
        WndClass.lpfnWndProc = (WNDPROC)W32K_BUILTIN_WINPROC(W32kBuiltinClasses[Index].ProcIndex);
        WndClass.hCursor = (Cursor != NULL) ? (HCURSOR)Cursor->Handle : NULL;
        RtlInitUnicodeString(&Name, W32kBuiltinClasses[Index].Name);
        W32kRegisterClassLocked(W32Thread->Process, &WndClass, &Name, &Name, NULL, 1, FALSE);
    }

    return STATUS_SUCCESS;
}

/* The first window of a process loads the visual styles, registering a class does not */
VOID
W32kPrepareFirstWindow(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(W32Thread->Process);
    PVOID Result;
    ULONG ResultLength;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (FullProcess == NULL || !FullProcess->Pfns.Initialized || FullProcess->WindowsPrepared)
        return;
    FullProcess->WindowsPrepared = TRUE;
    W32kCallClient(W32kCallbackInitBuiltinClasses, NULL, 0, &Result, &ResultLength);
    ASSERT(W32kIsUserLockedExclusive());
}

static
NTSTATUS
W32kEnterClassService(
    _Out_ PW32K_THREAD *W32Thread)
{
    NTSTATUS Status;

    *W32Thread = W32kGetCurrentThread();
    if (*W32Thread == NULL)
        return STATUS_INVALID_PARAMETER;

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(*W32Thread);
    if (NT_SUCCESS(Status))
        Status = W32kEnsureBuiltinClasses(*W32Thread);
    if (!NT_SUCCESS(Status))
        W32kLeaveUser();
    return Status;
}

ATOM
NTAPI
NtUserRegisterClassExWOW(
    _In_ const WNDCLASSEXW *UserClass,
    _In_ PUNICODE_STRING UserName,
    _In_opt_ PUNICODE_STRING UserVersion,
    _In_opt_ PW32K_CLIENT_MENU_NAME UserMenuName,
    _In_ DWORD Fnid,
    _In_ DWORD Flags,
    _Inout_opt_ PDWORD Wow)
{
    W32K_CLIENT_MENU_NAME MenuName;
    WNDCLASSEXW WndClass;
    UNICODE_STRING Name;
    UNICODE_STRING Version;
    PW32K_THREAD W32Thread;
    ATOM Atom = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Wow);

    if (UserVersion == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    RtlZeroMemory(&MenuName, sizeof(MenuName));
    _SEH2_TRY
    {
        ProbeForRead(UserClass, sizeof(WndClass), sizeof(ULONG));
        WndClass = *UserClass;
        if (UserMenuName != NULL)
        {
            ProbeForRead(UserMenuName, sizeof(MenuName), sizeof(ULONG_PTR));
            MenuName = *UserMenuName;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }

    if (WndClass.cbSize != sizeof(WndClass))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    Status = W32kCopyUnicodeStringFromUser(&Name, UserName, TRUE);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    Status = W32kCopyUnicodeStringFromUser(&Version, UserVersion, TRUE);
    if (!NT_SUCCESS(Status))
    {
        W32kFreeCapturedString(&Name);
        W32kSetLastNtError(Status);
        return 0;
    }

    Status = W32kEnterClassService(&W32Thread);
    if (NT_SUCCESS(Status))
    {
        Atom = W32kRegisterClassLocked(W32Thread->Process, &WndClass, &Name, &Version,
                                       UserMenuName != NULL ? &MenuName : NULL, Fnid, Flags != 0);
        W32kLeaveUser();
    }
    else
    {
        W32kSetLastNtError(Status);
    }

    W32kFreeCapturedString(&Version);
    W32kFreeCapturedString(&Name);
    return Atom;
}

ATOM
NTAPI
NtUserGetClassInfoEx(
    _In_opt_ HINSTANCE Instance,
    _In_ PUNICODE_STRING UserName,
    _Out_opt_ LPWNDCLASSEXW UserClass,
    _Out_opt_ PW32K_CLIENT_MENU_NAME UserMenuName,
    _In_ BOOL Ansi)
{
    W32K_CLIENT_MENU_NAME MenuName;
    WNDCLASSEXW WndClass;
    UNICODE_STRING Name;
    PW32K_THREAD W32Thread;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_CLASS Class;
    RTL_ATOM Atom = 0;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCopyUnicodeStringFromUser(&Name, UserName, TRUE);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }

    Status = W32kEnterClassService(&W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kFreeCapturedString(&Name);
        W32kSetLastNtError(Status);
        return 0;
    }

    Class = W32kFindClassByName(W32Thread->Process, &Name, (ULONG_PTR)Instance);
    if (Class == NULL)
    {
        W32kLeaveUser();
        W32kFreeCapturedString(&Name);
        W32kSetLastError(ERROR_CLASS_DOES_NOT_EXIST);
        return 0;
    }

    FullProcess = W32kFullProcess(W32Thread->Process);
    RtlZeroMemory(&WndClass, sizeof(WndClass));
    WndClass.style = Class->Style;
    WndClass.cbClsExtra = Class->ClassExtra;
    WndClass.cbWndExtra = Class->WindowExtra;
    WndClass.hInstance = (FullProcess->Pfns.Initialized && (ULONG_PTR)Instance == FullProcess->Pfns.User32) ?
                         NULL : Instance;
    WndClass.hIcon = (HICON)Class->Icon;
    WndClass.hIconSm = (HICON)W32kClassSmallIcon(Class);
    WndClass.hCursor = (HCURSOR)Class->Cursor;
    WndClass.hbrBackground = (HBRUSH)Class->Background;
    WndClass.lpszMenuName = Ansi ? (LPCWSTR)Class->MenuNameA : (LPCWSTR)Class->MenuNameW;
    WndClass.lpfnWndProc = (WNDPROC)W32kClientProcFor(FullProcess, Class, Class->ProcIndex, Class->WindowProc,
                                                     (Class->Flags & W32K_CLASS_ANSI) != 0, Ansi != FALSE);
    MenuName.NameA = (PCHAR)Class->MenuNameA;
    MenuName.NameW = (PWCHAR)Class->MenuNameW;
    MenuName.NameUS = (PUNICODE_STRING)Class->MenuNameUS;
    Atom = Class->NameAtom;
    W32kLeaveUser();

    Status = STATUS_SUCCESS;
    _SEH2_TRY
    {
        if (UserClass != NULL)
        {
            ProbeForWrite(UserClass, sizeof(*UserClass), sizeof(ULONG));
            WndClass.cbSize = UserClass->cbSize;
            WndClass.lpszClassName = UserName->Buffer;
            *UserClass = WndClass;
        }
        if (UserMenuName != NULL)
        {
            ProbeForWrite(UserMenuName, sizeof(*UserMenuName), sizeof(ULONG_PTR));
            *UserMenuName = MenuName;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    W32kFreeCapturedString(&Name);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    return Atom;
}

/* The value only tells that the class exists and which one it is: its kernel address stays in the kernel */
PVOID
NTAPI
NtUserGetWOWClass(
    _In_opt_ HINSTANCE Instance,
    _In_ PCUNICODE_STRING ClassName)
{
    PW32K_THREAD W32Thread;
    UNICODE_STRING Name;
    PW32K_CLASS Class;
    PVOID Result = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCopyUnicodeStringFromUser(&Name, (PUNICODE_STRING)ClassName, TRUE);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    Status = W32kEnterClassService(&W32Thread);
    if (NT_SUCCESS(Status))
    {
        Class = W32kFindClassByName(W32Thread->Process, &Name, (ULONG_PTR)Instance);
        if (Class != NULL)
            Result = (PVOID)(ULONG_PTR)Class->Atom;
        W32kLeaveUser();
    }
    W32kFreeCapturedString(&Name);
    if (Result == NULL)
        W32kSetLastError(ERROR_CLASS_DOES_NOT_EXIST);
    return Result;
}

BOOL
NTAPI
NtUserUnregisterClass(
    _In_ PUNICODE_STRING UserName,
    _In_opt_ HINSTANCE Instance,
    _Out_opt_ PW32K_CLIENT_MENU_NAME UserMenuName)
{
    W32K_CLIENT_MENU_NAME MenuName;
    UNICODE_STRING Name;
    PW32K_THREAD W32Thread;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_CLASS Class = NULL;
    ULONG_PTR Background;
    RTL_ATOM Atom;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCopyUnicodeStringFromUser(&Name, UserName, TRUE);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    Status = W32kEnterClassService(&W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kFreeCapturedString(&Name);
        W32kSetLastNtError(Status);
        return FALSE;
    }

    FullProcess = W32kFullProcess(W32Thread->Process);
    if (NT_SUCCESS(W32kLookupClassAtom(&Name, &Atom)))
        Class = W32kFindClassIn(&FullProcess->Classes, Atom, (ULONG_PTR)Instance);
    W32kFreeCapturedString(&Name);

    if (Class == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_CLASS_DOES_NOT_EXIST);
        return FALSE;
    }
    if (Class->Windows != 0)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_CLASS_HAS_WINDOWS);
        return FALSE;
    }

    MenuName.NameA = (PCHAR)Class->MenuNameA;
    MenuName.NameW = (PWCHAR)Class->MenuNameW;
    MenuName.NameUS = (PUNICODE_STRING)Class->MenuNameUS;
    Background = Class->Background;
    W32kFreeClass(Class);
    W32kLeaveUser();

    /* The class background brush is the system's to delete; a system colour index is not a brush */
    if (Background > (ULONG_PTR)(COLOR_MENUBAR + 1))
        NtGdiDeleteObjectApp((HANDLE)Background);

    if (UserMenuName != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserMenuName, sizeof(*UserMenuName), sizeof(ULONG_PTR));
            *UserMenuName = MenuName;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            NOTHING;
        }
        _SEH2_END;
    }
    return TRUE;
}

static
ULONG
W32kQueryAtomName(
    _In_ RTL_ATOM Atom,
    _Out_writes_(W32K_MAX_ATOM_LENGTH + 1) PWCHAR Buffer)
{
    ULONG Length = (W32K_MAX_ATOM_LENGTH + 1) * sizeof(WCHAR);
    NTSTATUS Status;

    Status = RtlQueryAtomInAtomTable(W32kUserAtomTable, Atom, NULL, NULL, Buffer, &Length);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    ASSERT((Length & 1) == 0);
    return Length / sizeof(WCHAR);
}

static
INT
W32kReturnName(
    _In_ PUNICODE_STRING UserName,
    _In_reads_(Count) PCWCH Text,
    _In_ ULONG Count)
{
    UNICODE_STRING Local;
    ULONG Copy;
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead(UserName, sizeof(*UserName), sizeof(ULONG));
        Local = *UserName;
        if (Local.MaximumLength < sizeof(WCHAR))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            Copy = min(Count, (ULONG)(Local.MaximumLength / sizeof(WCHAR)) - 1);
            ProbeForWrite(Local.Buffer, (Copy + 1) * sizeof(WCHAR), sizeof(WCHAR));
            RtlCopyMemory(Local.Buffer, Text, Copy * sizeof(WCHAR));
            Local.Buffer[Copy] = UNICODE_NULL;
            Count = Copy;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    return (INT)Count;
}

ULONG
W32kCopyAtomNameToUser(
    _In_ RTL_ATOM Atom,
    _Out_writes_(MaxCount) PWSTR UserBuffer,
    _In_ ULONG MaxCount)
{
    WCHAR Buffer[W32K_MAX_ATOM_LENGTH + 1];
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Length;
    ULONG Copy;

    PAGED_CODE();

    if (MaxCount == 0)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    Length = W32kQueryAtomName(Atom, Buffer);
    if (Length == 0)
        return 0;
    ASSERT(Length <= W32K_MAX_ATOM_LENGTH);
    Copy = min(Length, MaxCount - 1);
    _SEH2_TRY
    {
        ProbeForWrite(UserBuffer, (Copy + 1) * sizeof(WCHAR), sizeof(WCHAR));
        RtlCopyMemory(UserBuffer, Buffer, Copy * sizeof(WCHAR));
        UserBuffer[Copy] = UNICODE_NULL;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    return Copy;
}

ULONG
NTAPI
NtUserGetAtomName(
    _In_ ATOM Atom,
    _Inout_ PUNICODE_STRING UserName)
{
    WCHAR Buffer[W32K_MAX_ATOM_LENGTH + 1];
    ULONG Length;

    PAGED_CODE();

    if (Atom == 0)
    {
        W32kSetLastNtError(STATUS_INVALID_PARAMETER);
        return 0;
    }

    Length = W32kQueryAtomName(Atom, Buffer);
    if (Length == 0)
        return 0;
    return (ULONG)W32kReturnName(UserName, Buffer, Length);
}

ATOM
NTAPI
NtUserRegisterWindowMessage(
    _In_ PUNICODE_STRING UserName)
{
    UNICODE_STRING Name;
    RTL_ATOM Atom = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserName == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    Status = W32kCopyUnicodeStringFromUser(&Name, UserName, FALSE);
    /* An empty name names no message, and leaves the last error alone */
    if (NT_SUCCESS(Status) && Name.Length == 0)
    {
        W32kFreeCapturedString(&Name);
        return 0;
    }
    if (NT_SUCCESS(Status) && Name.Length / sizeof(WCHAR) > W32K_MAX_ATOM_LENGTH)
        Status = STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(Status))
        Status = RtlAddAtomToAtomTable(W32kUserAtomTable, Name.Buffer, &Atom);
    W32kFreeCapturedString(&Name);

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    return Atom;
}

INT
NTAPI
NtUserGetClassName(
    _In_ HWND Handle,
    _In_ BOOL Real,
    _Inout_ PUNICODE_STRING UserName)
{
    WCHAR Buffer[W32K_MAX_ATOM_LENGTH + 1];
    PCWSTR Builtin = NULL;
    PW32K_WINDOW Window;
    RTL_ATOM Atom = 0;
    ULONG Length;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window != NULL)
    {
        if (Real)
            Builtin = W32kBuiltinClassName(Window->Fnid);
        Atom = Window->Class->NameAtom;
    }
    W32kLeaveUser();
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (Builtin != NULL)
        return W32kReturnName(UserName, Builtin, (ULONG)wcslen(Builtin));
    if (Atom == 0)
        return 0;

    Length = W32kQueryAtomName(Atom, Buffer);
    if (Length == 0)
        return 0;
    return W32kReturnName(UserName, Buffer, Length);
}

static
VOID
W32kSwapClassMenuName(
    _Inout_ PW32K_CLASS Class,
    _Inout_ PW32K_CLIENT_MENU_NAME MenuName)
{
    W32K_CLIENT_MENU_NAME Previous;

    ASSERT(W32kIsUserLockedExclusive());

    Previous.NameA = (PCHAR)Class->MenuNameA;
    Previous.NameW = (PWCHAR)Class->MenuNameW;
    Previous.NameUS = (PUNICODE_STRING)Class->MenuNameUS;
    Class->MenuNameA = (ULONG_PTR)MenuName->NameA;
    Class->MenuNameW = (ULONG_PTR)MenuName->NameW;
    Class->MenuNameUS = (ULONG_PTR)MenuName->NameUS;
    *MenuName = Previous;
    W32kUpdateClassViews(Class);
}

static
ULONG_PTR
W32kSetClassLongLocked(
    _Inout_ PW32K_CLASS Class,
    _In_ INT Offset,
    _In_ ULONG_PTR Value,
    _In_ ULONG Size,
    _In_ BOOLEAN Ansi)
{
    PW32K_FULL_PROCESS FullProcess;
    ULONG_PTR Previous = 0;
    BOOLEAN AnsiProc;

    ASSERT(W32kIsUserLockedExclusive());

    if (Offset >= 0)
    {
        if ((ULONG)Offset > (ULONG)Class->ClassExtra || Class->ClassExtra - Offset < (LONG)Size)
        {
            W32kSetLastError(ERROR_INVALID_INDEX);
            return 0;
        }
        RtlCopyMemory(&Previous, Class->Extra + Offset, Size);
        RtlCopyMemory(Class->Extra + Offset, &Value, Size);
        W32kUpdateClassViews(Class);
        return Previous;
    }

    switch (Offset)
    {
        case GCL_STYLE:
            Previous = Class->Style;
            Class->Style = (ULONG)Value;
            break;
        case GCL_CBWNDEXTRA:
            if (Class->ProcIndex == W32kProcMenu)
            {
                W32kSetLastError(ERROR_ACCESS_DENIED);
                return 0;
            }
            Previous = (ULONG_PTR)Class->WindowExtra;
            Class->WindowExtra = (LONG)Value;
            break;
        case GCL_CBCLSEXTRA:
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        case GCLP_HMODULE:
            Previous = Class->Instance;
            Class->Instance = Value;
            break;
        case GCLP_HICON:
            Previous = Class->Icon;
            Class->Icon = Value;
            W32kDestroyClassSmallIcon(Class);
            break;
        case GCLP_HICONSM:
            Previous = Class->IconSmall;
            Class->IconSmall = Value;
            W32kDestroyClassSmallIcon(Class);
            break;
        case GCLP_HCURSOR:
            Previous = Class->Cursor;
            Class->Cursor = Value;
            break;
        case GCLP_HBRBACKGROUND:
            Previous = Class->Background;
            Class->Background = Value;
            break;
        case GCLP_WNDPROC:
            FullProcess = Class->Owner != NULL ? W32kFullProcess(Class->Owner) : NULL;
            Previous = W32kClientProcFor(FullProcess, Class, Class->ProcIndex, Class->WindowProc,
                                         (Class->Flags & W32K_CLASS_ANSI) != 0, Ansi != FALSE);
            W32kTakeClientProc(FullProcess, Value, Ansi != FALSE, &Class->ProcIndex, &Class->WindowProc, &AnsiProc);
            Class->Flags = (USHORT)((Class->Flags & ~W32K_CLASS_ANSI) | (AnsiProc ? W32K_CLASS_ANSI : 0));
            break;
        case GCW_ATOM:
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        default:
            W32kSetLastError(ERROR_INVALID_INDEX);
            return 0;
    }

    W32kUpdateClassViews(Class);
    return Previous;
}

static
ULONG_PTR
W32kSetClassLongService(
    _In_ HWND Handle,
    _In_ INT Offset,
    _In_ ULONG_PTR Value,
    _In_ ULONG Size,
    _In_ BOOL Ansi)
{
    W32K_CLIENT_MENU_NAME MenuName;
    PW32K_CLIENT_MENU_NAME UserMenuName = NULL;
    PW32K_WINDOW Window;
    PW32K_CLASS Class;
    ULONG_PTR Previous = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    /* user32 hands GCLP_MENUNAME over as its client menu names and frees the ones it gets back */
    if (Offset == GCLP_MENUNAME)
    {
        UserMenuName = (PW32K_CLIENT_MENU_NAME)Value;
        _SEH2_TRY
        {
            ProbeForWrite(UserMenuName, sizeof(*UserMenuName), sizeof(ULONG_PTR));
            MenuName = *UserMenuName;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return 0;
        }
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return 0;
    }
    if (Window->Class->Owner != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    Class = Window->Class;
    if (UserMenuName != NULL)
    {
        W32kSwapClassMenuName(Class, &MenuName);
        W32kLeaveUser();
        Previous = 0;
        _SEH2_TRY
        {
            *UserMenuName = MenuName;
            Previous = Ansi ? (ULONG_PTR)MenuName.NameA : (ULONG_PTR)MenuName.NameW;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastNtError(_SEH2_GetExceptionCode());
        }
        _SEH2_END;
        return Previous;
    }
    Previous = W32kSetClassLongLocked(Class, Offset, Value, Size, Ansi != FALSE);
    if (Offset == GCLP_HICON || Offset == GCLP_HICONSM)
        W32kCreateClassSmallIcon(Class);
    W32kLeaveUser();
    return Previous;
}

DWORD
NTAPI
NtUserSetClassLong(
    _In_ HWND Handle,
    _In_ INT Offset,
    _In_ LONG Value,
    _In_ BOOL Ansi)
{
    return (DWORD)W32kSetClassLongService(Handle, Offset, (ULONG_PTR)(LONG_PTR)Value, sizeof(LONG), Ansi);
}

ULONG_PTR
NTAPI
NtUserSetClassLongPtr(
    _In_ HWND Handle,
    _In_ INT Offset,
    _In_ LONG_PTR Value,
    _In_ BOOL Ansi)
{
    return W32kSetClassLongService(Handle, Offset, (ULONG_PTR)Value, sizeof(LONG_PTR), Ansi);
}

WORD
NTAPI
NtUserSetClassWord(
    _In_ HWND Handle,
    _In_ INT Offset,
    _In_ WORD Value)
{
    /* SetClassWord reaches only the extra class bytes */
    if (Offset < 0)
    {
        W32kSetLastError(ERROR_INVALID_INDEX);
        return 0;
    }
    return (WORD)W32kSetClassLongService(Handle, Offset, Value, sizeof(WORD), TRUE);
}

/* FIXME: the argument shape stands in until measured */
HANDLE
NTAPI
NtUserGetClassIcoCur(
    _In_ HWND Handle,
    _In_ INT Index)
{
    PW32K_WINDOW Window;
    ULONG_PTR Value = 0;

    PAGED_CODE();

    if (Index != GCLP_HICON && Index != GCLP_HICONSM && Index != GCLP_HCURSOR)
    {
        W32kSetLastError(ERROR_INVALID_INDEX);
        return NULL;
    }
    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (Window->Class != NULL)
    {
        if (Index == GCLP_HICON)
            Value = Window->Class->Icon;
        else if (Index == GCLP_HICONSM)
            Value = W32kClassSmallIcon(Window->Class);
        else
            Value = Window->Class->Cursor;
    }
    W32kLeaveUser();
    return (HANDLE)Value;
}
