/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for DOS errno accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>

typedef errno_t (__cdecl *PFN_GET_DOSERRNO)(unsigned long *);
typedef errno_t (__cdecl *PFN_SET_DOSERRNO)(unsigned long);
typedef unsigned long *(__cdecl *PFN_DOSERRNO)(void);

static unsigned HandlerCalls;

static void __cdecl InvalidHandler(const wchar_t *Expression, const wchar_t *Function,
                                   const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++HandlerCalls;
}

static void CheckSetGet(PFN_SET_DOSERRNO SetDosErrno, PFN_GET_DOSERRNO GetDosErrno,
                        PFN_DOSERRNO DosErrno, unsigned long Value)
{
    errno_t Status;
    unsigned long ReadBack = 0x5555;
    unsigned long *Pointer;

    _doserrno = 33;
    Status = SetDosErrno(Value);
    Pointer = DosErrno();
    ok(Status == 0 && Pointer != NULL && *Pointer == Value,
       "_set_doserrno(%lu): expected status 0 and value %lu, got %d/%lu\n",
       Value, Value, Status, Pointer ? *Pointer : 9999UL);

    _doserrno = Value;
    Status = GetDosErrno(&ReadBack);
    ok(Status == 0 && ReadBack == Value && _doserrno == Value,
       "_get_doserrno after %lu: expected 0/%lu/%lu, got %d/%lu/%lu\n",
       Value, Value, Value, Status, ReadBack, _doserrno);
}

START_TEST(doserrno_access)
{
    static const unsigned long Values[] = { 0, 1, 55, 77, 88, 0x7fffffffUL, 0xffffffffUL };
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_GET_DOSERRNO GetDosErrno;
    PFN_SET_DOSERRNO SetDosErrno;
    PFN_DOSERRNO DosErrno;
    _invalid_parameter_handler OldHandler;
    unsigned long *Pointer;
    errno_t Status;
    size_t Index;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    GetDosErrno = (PFN_GET_DOSERRNO)GetProcAddress(Ucrtbase, "_get_doserrno");
    SetDosErrno = (PFN_SET_DOSERRNO)GetProcAddress(Ucrtbase, "_set_doserrno");
    DosErrno = (PFN_DOSERRNO)GetProcAddress(Ucrtbase, "__doserrno");
    ok(GetDosErrno != NULL, "_get_doserrno is not exported\n");
    ok(SetDosErrno != NULL, "_set_doserrno is not exported\n");
    ok(DosErrno != NULL, "__doserrno is not exported\n");
    if (GetDosErrno == NULL || SetDosErrno == NULL || DosErrno == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(Values); ++Index)
        CheckSetGet(SetDosErrno, GetDosErrno, DosErrno, Values[Index]);

    Pointer = DosErrno();
    ok(Pointer != NULL, "__doserrno returned NULL\n");
    if (Pointer != NULL)
    {
        *Pointer = 77;
        ok(_doserrno == 77, "direct __doserrno write did not update _doserrno: %lu\n", _doserrno);
    }

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    errno = 33;
    HandlerCalls = 0;
    Status = GetDosErrno(NULL);
    ok(Status == EINVAL && errno == 33 && HandlerCalls == 1,
       "_get_doserrno(NULL): expected EINVAL/33/1, got %d/%d/%u\n",
       Status, errno, HandlerCalls);
    _set_invalid_parameter_handler(OldHandler);
}
