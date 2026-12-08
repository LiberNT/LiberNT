/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _get_errno and _set_errno
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>

typedef errno_t (__cdecl *PFN_GET_ERRNO)(int *);
typedef errno_t (__cdecl *PFN_SET_ERRNO)(int);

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

static void CheckSetGet(PFN_SET_ERRNO SetErrno, PFN_GET_ERRNO GetErrno, int Value)
{
    errno_t Status;
    int ReadBack = 0x5555;

    errno = 33;
    Status = SetErrno(Value);
    ok(Status == 0 && errno == Value,
       "_set_errno(%d): expected status 0 and errno %d, got %d/%d\n",
       Value, Value, Status, errno);

    errno = Value;
    Status = GetErrno(&ReadBack);
    ok(Status == 0 && ReadBack == Value && errno == Value,
       "_get_errno after %d: expected 0/%d/%d, got %d/%d/%d\n",
       Value, Value, Value, Status, ReadBack, errno);
}

START_TEST(errno_access)
{
    static const int Values[] = { 0, 1, 33, 44, -7, INT_MIN, INT_MAX };
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_GET_ERRNO GetErrno;
    PFN_SET_ERRNO SetErrno;
    _invalid_parameter_handler OldHandler;
    errno_t Status;
    size_t Index;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    GetErrno = (PFN_GET_ERRNO)GetProcAddress(Ucrtbase, "_get_errno");
    SetErrno = (PFN_SET_ERRNO)GetProcAddress(Ucrtbase, "_set_errno");
    ok(GetErrno != NULL, "_get_errno is not exported\n");
    ok(SetErrno != NULL, "_set_errno is not exported\n");
    if (GetErrno == NULL || SetErrno == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(Values); ++Index)
        CheckSetGet(SetErrno, GetErrno, Values[Index]);

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    errno = 33;
    HandlerCalls = 0;
    Status = GetErrno(NULL);
    ok(Status == EINVAL && errno == 33 && HandlerCalls == 1,
       "_get_errno(NULL): expected EINVAL/33/1, got %d/%d/%u\n",
       Status, errno, HandlerCalls);
    _set_invalid_parameter_handler(OldHandler);
}
