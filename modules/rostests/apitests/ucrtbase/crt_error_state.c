/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check thread-local CRT error state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <windows.h>

typedef struct
{
    int ErrnoValue;
    unsigned long DosErrnoValue;
    BOOL ReadSucceeded;
} ERROR_STATE;

static DWORD WINAPI WriteWorkerState(void *Context)
{
    ERROR_STATE *State = Context;

    errno_t SetErrno = _set_errno(EAGAIN);
    errno_t SetDosErrno = _set_doserrno(ERROR_PATH_NOT_FOUND);
    errno_t GetErrno = _get_errno(&State->ErrnoValue);
    errno_t GetDosErrno = _get_doserrno(&State->DosErrnoValue);
    State->ReadSucceeded = SetErrno == 0 && SetDosErrno == 0 && GetErrno == 0 && GetDosErrno == 0;
    return 0;
}

START_TEST(crt_error_state)
{
    static ERROR_STATE Worker;
    int OldErrno = 0, ParentErrno = 0;
    unsigned long OldDosErrno = 0, ParentDosErrno = 0;
    _get_errno(&OldErrno);
    _get_doserrno(&OldDosErrno);

    errno_t SetErrno = _set_errno(EDOM);
    errno_t SetDosErrno = _set_doserrno(ERROR_INVALID_NAME);
    errno_t GetErrno = _get_errno(&ParentErrno);
    errno_t GetDosErrno = _get_doserrno(&ParentDosErrno);
    HANDLE Thread = CreateThread(NULL, 0, WriteWorkerState, &Worker, 0, NULL);
    DWORD CreateError = GetLastError();
    DWORD Wait = Thread ? WaitForSingleObject(Thread, 10000) : WAIT_FAILED;
    int FinalErrno = 0;
    unsigned long FinalDosErrno = 0;
    errno_t GetFinalErrno = _get_errno(&FinalErrno);
    errno_t GetFinalDosErrno = _get_doserrno(&FinalDosErrno);

    ok(SetErrno == 0 && SetDosErrno == 0 && GetErrno == 0 && GetDosErrno == 0,
       "Setting or reading main-thread state failed\n");
    ok(ParentErrno == EDOM, "Main-thread errno was %d\n", ParentErrno);
    ok(ParentDosErrno == ERROR_INVALID_NAME, "Main-thread _doserrno was %lu\n", ParentDosErrno);
    ok(Thread != NULL, "Could not create a worker thread, error %lu\n", CreateError);
    if (Thread)
    {
        ok(Wait == WAIT_OBJECT_0, "Worker wait returned %#lx\n", Wait);
        if (Wait == WAIT_OBJECT_0)
        {
            ok(Worker.ReadSucceeded, "Setting or reading worker state failed\n");
            ok(Worker.ErrnoValue == EAGAIN, "Worker errno was %d\n", Worker.ErrnoValue);
            ok(Worker.DosErrnoValue == ERROR_PATH_NOT_FOUND, "Worker _doserrno was %lu\n", Worker.DosErrnoValue);
            ok(GetFinalErrno == 0 && GetFinalDosErrno == 0, "Reading main-thread state after the worker failed\n");
            ok(FinalErrno == EDOM, "Worker changed main-thread errno to %d\n", FinalErrno);
            ok(FinalDosErrno == ERROR_INVALID_NAME, "Worker changed main-thread _doserrno to %lu\n", FinalDosErrno);
        }
        CloseHandle(Thread);
    }

    _set_errno(OldErrno);
    _set_doserrno(OldDosErrno);
}
