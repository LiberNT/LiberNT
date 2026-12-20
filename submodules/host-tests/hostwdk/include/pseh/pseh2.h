/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host stand-in for pseh2.h: a guarded block takes a sigsetjmp, and a fault, ExRaiseStatus or a failed
 *              probe jumps to the innermost live one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOST_PSEH2_H
#define _HOST_PSEH2_H

#include <setjmp.h>

typedef struct _HOST_SEH_FRAME
{
    struct _HOST_SEH_FRAME *Previous;
    sigjmp_buf Jump;
    int Code;
    void *Address;
} HOST_SEH_FRAME;

#ifdef __cplusplus
extern "C" {
#endif
void HostSehPush(HOST_SEH_FRAME *Frame);
void HostSehPop(HOST_SEH_FRAME *Frame);
void HostSehUnwind(void *StackFrame);
__attribute__((noreturn)) void HostSehRaise(int Code, void *Address);
int HostSehFilter(HOST_SEH_FRAME *Frame, int Disposition);
void *HostSehInformation(HOST_SEH_FRAME *Frame);
#ifdef __cplusplus
}
#endif

#define _SEH2_TRY \
    { \
        __label__ _HostSehLeave; \
        HOST_SEH_FRAME _HostSeh; \
        volatile int _HostSehRaised = 0, _HostSehFinally = 0; \
        HostSehPush(&_HostSeh); \
        if (!sigsetjmp(_HostSeh.Jump, 0)) \
        {
#define _SEH2_EXCEPT(Filter) \
            _HostSehLeave: __attribute__((unused)); \
            HostSehPop(&_HostSeh); \
        } \
        else \
        { \
            _HostSehRaised = HostSehFilter(&_HostSeh, (int)(Filter)); \
        } \
        if (_HostSehRaised) \
        {
#define _SEH2_FINALLY \
            _HostSehLeave: __attribute__((unused)); \
            HostSehPop(&_HostSeh); \
        } \
        else \
        { \
            _HostSehRaised = 1; \
        } \
        _HostSehFinally = 1; \
        {
#define _SEH2_END \
        } \
        if (_HostSehFinally && _HostSehRaised) \
            HostSehRaise(_HostSeh.Code, _HostSeh.Address); \
    }
#define _SEH2_LEAVE goto _HostSehLeave
/* FIXME: a return out of a guarded block skips the finally block it leaves */
#define _SEH2_YIELD(Statement) { HostSehUnwind(__builtin_frame_address(0)); Statement; }
#define _SEH2_GetExceptionCode() ((NTSTATUS)_HostSeh.Code)
#define _SEH2_GetExceptionInformation() ((PEXCEPTION_POINTERS)HostSehInformation(&_HostSeh))
#define _SEH2_AbnormalTermination() (_HostSehRaised)
#define _SEH2_VOLATILE volatile

#define __try if (1)
#define __except(x) else if (0)
#define __finally
#define __leave
#define GetExceptionCode() ((NTSTATUS)0)
#define _exception_code() ((NTSTATUS)0)

#endif
