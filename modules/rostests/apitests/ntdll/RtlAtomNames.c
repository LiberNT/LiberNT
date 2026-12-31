/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native atom names, references and query lengths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <pseh/pseh2.h>

START_TEST(RtlAtomNames)
{
    PRTL_ATOM_TABLE Table = NULL;
    RTL_ATOM Atom, Second;
    WCHAR Buffer[12];
    NTSTATUS Status;
    ULONG Length, References, Pins;

    Status = RtlCreateAtomTable(37, &Table);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Atom = 0xaaaa;
    ok_hex(RtlLookupAtomInAtomTable(Table, L"", &Atom), STATUS_OBJECT_NAME_INVALID);
    ok_hex(Atom, 0xaaaa);
    ok_hex(RtlLookupAtomInAtomTable(Table, L"#0", &Atom), STATUS_INVALID_PARAMETER);
    ok_hex(Atom, 0);
    ok_hex(RtlAddAtomToAtomTable(Table, L"#4294967297", &Atom), STATUS_SUCCESS);
    ok_int(Atom, 1);
    ok_hex(RtlAddAtomToAtomTable(Table, L"#", &Atom), STATUS_SUCCESS);
    ok(Atom >= 0xc000, "Expected a string atom for '#', got %x\n", Atom);
    if (Atom >= 0xc000)
    {
        ok_hex(RtlLookupAtomInAtomTable(Table, L"#", &Second), STATUS_SUCCESS);
        ok_int(Second, Atom);
        ok_hex(RtlDeleteAtomFromAtomTable(Table, Atom), STATUS_SUCCESS);
    }

    Status = RtlAddAtomToAtomTable(Table, L"Example", &Atom);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Length = 0xaaaa;
        Status = RtlQueryAtomInAtomTable(Table, Atom, NULL, NULL, NULL, &Length);
        ok_hex(Status, STATUS_SUCCESS);
        ok_hex(Length, 0xaaaa);

        Length = 0;
        References = Pins = 0xaaaa;
        Buffer[0] = L'!';
        Status = RtlQueryAtomInAtomTable(Table, Atom, &References, &Pins, Buffer, &Length);
        ok_hex(Status, STATUS_BUFFER_TOO_SMALL);
        ok_int(Length, 14);
        ok_int(References, 1);
        ok_int(Pins, 0);
        ok_int(Buffer[0], L'!');

        Length = 3 * sizeof(WCHAR);
        Buffer[3] = L'!';
        Status = RtlQueryAtomInAtomTable(Table, Atom, NULL, NULL, Buffer, &Length);
        ok_hex(Status, STATUS_SUCCESS);
        ok_int(Length, 2 * sizeof(WCHAR));
        ok_int(Buffer[0], L'E');
        ok_int(Buffer[1], L'x');
        ok_int(Buffer[2], 0);
        ok_int(Buffer[3], L'!');

        ok_hex(RtlPinAtomInAtomTable(Table, Atom), STATUS_SUCCESS);
        ok_hex(RtlDeleteAtomFromAtomTable(Table, Atom), STATUS_WAS_LOCKED);
        ok_hex(RtlAddAtomToAtomTable(Table, L"EXAMPLE", &Second), STATUS_SUCCESS);
        ok_int(Second, Atom);
        ok_hex(RtlQueryAtomInAtomTable(Table, Atom, &References, &Pins, NULL, NULL), STATUS_SUCCESS);
        ok_int(References, 2);
        ok_int(Pins, 1);
    }

    _SEH2_TRY
    {
        Status = RtlQueryAtomInAtomTable(Table, 0xffff, NULL, NULL, NULL, NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok_hex(Status, STATUS_INVALID_HANDLE);
    ok_hex(RtlDestroyAtomTable(Table), STATUS_SUCCESS);
}
