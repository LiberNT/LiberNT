/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 local and global atom names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

NTSYSAPI BOOLEAN NTAPI RtlGetIntegerAtom(PCWSTR Name, PRTL_ATOM Atom);

static PVOID BaseLocalAtoms;

static PRTL_ATOM_TABLE
BasepLocalAtoms(ULONG Buckets)
{
    PRTL_ATOM_TABLE Created = NULL;
    PRTL_ATOM_TABLE Table;
    NTSTATUS Status;

    Table = InterlockedCompareExchangePointer(&BaseLocalAtoms, NULL, NULL);
    if (Table)
        return Table;

    if (Buckets < 4 || Buckets > 511)
        Buckets = 37;
    Status = RtlCreateAtomTable(Buckets, &Created);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return NULL;
    }

    ASSERT(Created != NULL);
    Table = InterlockedCompareExchangePointer(&BaseLocalAtoms, Created, NULL);
    if (!Table)
        return Created;

    ASSERT(Table != Created);
    Status = RtlDestroyAtomTable(Created);
    ASSERT(NT_SUCCESS(Status));
    return Table;
}

BOOL
WINAPI
InitAtomTable(DWORD Buckets)
{
    return BasepLocalAtoms(Buckets) != NULL;
}

static ATOM
BasepAtomW(LPCWSTR Name, BOOL Global, BOOL Add)
{
    ATOM Atom = 0;
    NTSTATUS Status;

    if (IS_INTRESOURCE(Name))
    {
        if ((ULONG_PTR)Name < MAXINTATOM)
            return (ATOM)(ULONG_PTR)Name;
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (!*Name)
    {
        SetLastError(ERROR_INVALID_NAME);
        return 0;
    }

    if (Global)
    {
        ULONG Length = 0;

        if (RtlGetIntegerAtom(Name, &Atom))
        {
            if (Atom < MAXINTATOM)
                return Atom;
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }

        while (Length <= RTL_MAXIMUM_ATOM_LENGTH && Name[Length])
            Length++;
        if (Length > RTL_MAXIMUM_ATOM_LENGTH)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
        Length *= sizeof(WCHAR);
        Status = Add ? NtAddAtom((PWSTR)Name, Length, &Atom) : NtFindAtom((PWSTR)Name, Length, &Atom);
    }
    else
    {
        PRTL_ATOM_TABLE Table = BasepLocalAtoms(0);
        if (!Table)
            return 0;
        Status = Add ? RtlAddAtomToAtomTable(Table, (PWSTR)Name, &Atom)
                     : RtlLookupAtomInAtomTable(Table, (PWSTR)Name, &Atom);
    }

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return 0;
    }
    ASSERT(Atom != 0);
    return Atom;
}

static ATOM
BasepAtomA(LPCSTR Name, BOOL Global, BOOL Add)
{
    WCHAR Wide[RTL_MAXIMUM_ATOM_LENGTH + 1];

    if (IS_INTRESOURCE(Name))
        return BasepAtomW((LPCWSTR)Name, Global, Add);

    if (!MultiByteToWideChar(CP_ACP, 0, Name, -1, Wide, RTL_NUMBER_OF(Wide)))
    {
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER)
            SetLastError(Global || Add ? ERROR_INVALID_PARAMETER : ERROR_FILE_NOT_FOUND);
        return 0;
    }
    return BasepAtomW(Wide, Global, Add);
}

ATOM
WINAPI
AddAtomA(LPCSTR Name)
{
    return BasepAtomA(Name, FALSE, TRUE);
}

ATOM
WINAPI
AddAtomW(LPCWSTR Name)
{
    return BasepAtomW(Name, FALSE, TRUE);
}

ATOM
WINAPI
FindAtomA(LPCSTR Name)
{
    return BasepAtomA(Name, FALSE, FALSE);
}

ATOM
WINAPI
FindAtomW(LPCWSTR Name)
{
    return BasepAtomW(Name, FALSE, FALSE);
}

ATOM
WINAPI
GlobalAddAtomA(LPCSTR Name)
{
    return BasepAtomA(Name, TRUE, TRUE);
}

ATOM
WINAPI
GlobalAddAtomW(LPCWSTR Name)
{
    return BasepAtomW(Name, TRUE, TRUE);
}

ATOM
WINAPI
GlobalFindAtomA(LPCSTR Name)
{
    return BasepAtomA(Name, TRUE, FALSE);
}

ATOM
WINAPI
GlobalFindAtomW(LPCWSTR Name)
{
    return BasepAtomW(Name, TRUE, FALSE);
}

static ATOM
BasepDeleteAtom(ATOM Atom, BOOL Global)
{
    NTSTATUS Status;

    if (Atom < MAXINTATOM)
        return 0;

    if (Global)
        Status = NtDeleteAtom(Atom);
    else
    {
        PRTL_ATOM_TABLE Table = BasepLocalAtoms(0);
        if (!Table)
            return 0;
        Status = RtlDeleteAtomFromAtomTable(Table, Atom);
    }

    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return 0;
}

ATOM
WINAPI
DeleteAtom(ATOM Atom)
{
    return BasepDeleteAtom(Atom, FALSE);
}

ATOM
WINAPI
GlobalDeleteAtom(ATOM Atom)
{
    return BasepDeleteAtom(Atom, TRUE);
}

static UINT
BasepReadAtom(ATOM Atom, PVOID Output, INT Capacity, BOOL Global, BOOL Wide)
{
    union
    {
        ULONG Alignment;
        ATOM_BASIC_INFORMATION Info;
        BYTE Storage[sizeof(ATOM_BASIC_INFORMATION) + RTL_MAXIMUM_ATOM_LENGTH * sizeof(WCHAR)];
    } Data;
    ULONG Length;
    NTSTATUS Status;

    if (Capacity <= 0)
    {
        SetLastError(ERROR_MORE_DATA);
        return 0;
    }

    if (Global)
    {
        Status = NtQueryInformationAtom(Atom, AtomBasicInformation, &Data.Info, sizeof(Data), NULL);
        Length = NT_SUCCESS(Status) ? Data.Info.NameLength : 0;
    }
    else
    {
        PRTL_ATOM_TABLE Table = BasepLocalAtoms(0);
        if (!Table)
            return 0;
        Length = sizeof(Data) - FIELD_OFFSET(ATOM_BASIC_INFORMATION, Name);
        Status = RtlQueryAtomInAtomTable(Table, Atom, NULL, NULL, Data.Info.Name, &Length);
    }

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return 0;
    }

    ASSERT(Length % sizeof(WCHAR) == 0);
    ASSERT(Length <= RTL_MAXIMUM_ATOM_LENGTH * sizeof(WCHAR));
    if (!Global && Capacity == 1)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }

    if (Wide)
    {
        ULONG Limit = (ULONG)Capacity - !Global;
        ULONG Count = min(Length / sizeof(WCHAR), Limit);
        RtlCopyMemory(Output, Data.Info.Name, Count * sizeof(WCHAR));
        if (Count < (ULONG)Capacity)
            ((PWSTR)Output)[Count] = UNICODE_NULL;
        return Count;
    }
    else
    {
        UNICODE_STRING Source;
        ANSI_STRING Destination;

        Source.Buffer = Data.Info.Name;
        Source.Length = (USHORT)Length;
        Source.MaximumLength = Source.Length + sizeof(WCHAR);
        Destination.Buffer = Output;
        Destination.Length = 0;
        Destination.MaximumLength = (USHORT)min(Capacity, MAXUSHORT);
        Status = RtlUnicodeStringToAnsiString(&Destination, &Source, FALSE);
        if (Status == STATUS_BUFFER_OVERFLOW && !Global)
            return Destination.Length;
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            return 0;
        }
        return Destination.Length;
    }
}

UINT
WINAPI
GetAtomNameA(ATOM Atom, LPSTR Name, INT Size)
{
    return BasepReadAtom(Atom, Name, Size, FALSE, FALSE);
}

UINT
WINAPI
GetAtomNameW(ATOM Atom, LPWSTR Name, INT Size)
{
    return BasepReadAtom(Atom, Name, Size, FALSE, TRUE);
}

UINT
WINAPI
GlobalGetAtomNameA(ATOM Atom, LPSTR Name, INT Size)
{
    return BasepReadAtom(Atom, Name, Size, TRUE, FALSE);
}

UINT
WINAPI
GlobalGetAtomNameW(ATOM Atom, LPWSTR Name, INT Size)
{
    return BasepReadAtom(Atom, Name, Size, TRUE, TRUE);
}
