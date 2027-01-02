/*
 * PROJECT:     LiberNT Portable Structured Exception Handling
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Reject unsupported Alpha SEH operations at their use sites
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once

#if defined(ALPHA_NATIVE_PSEH_EXPERIMENT) && !defined(__cplusplus)
#include "pseh2_alpha_native.h"
#elif defined(__cplusplus)
#include <reactos/alpha/pseh.h>

#define _SEH2_TRY \
{ \
    __label__ __alpha_leave; \
    struct _EXCEPTION_POINTERS *__alpha_information = 0; \
    AlphaPsehRegistration __alpha_scope = {0, (uintptr_t)__builtin_frame_address(0), 0, 0, 0, 0, 0, 0}; \
    struct __AlphaPsehGuard { \
        AlphaPsehRegistration *S; \
        ~__AlphaPsehGuard() { AlphaPsehPop(S); } \
    } __alpha_guard = { &__alpha_scope }; \
    (void)__alpha_information; \
    (void)__alpha_guard; \
    AlphaPsehPush(&__alpha_scope); \
    {

#define _SEH2_EXCEPT(...) \
__alpha_leave: __attribute__((unused)); \
    } \
    AlphaPsehPop(&__alpha_scope); \
    if (0 && (__VA_ARGS__)) \
    {

#define _SEH2_FINALLY \
__alpha_leave: __attribute__((unused)); \
    } \
    AlphaPsehFinish(&__alpha_scope, 0); \
    if (1) \
    { \
        int __alpha_abnormal = 0; \
        (void)__alpha_abnormal;

#define _SEH2_END \
    } \
}

#define _SEH2_AbnormalTermination() (__alpha_abnormal)
#define _SEH2_GetExceptionInformation() (__alpha_information)
#define _SEH2_GetExceptionCode() (__alpha_scope.Code)
#define _SEH2_LEAVE goto __alpha_leave
#define _SEH2_YIELD(Statement) Statement
#define _SEH2_VOLATILE volatile
#else

#define _SEH2_ALPHA_UNSUPPORTED \
    _Pragma("GCC error \"Alpha PSEH requires an exception and unwind implementation\"")

#define _SEH2_TRY _SEH2_ALPHA_UNSUPPORTED
#define _SEH2_FINALLY _SEH2_ALPHA_UNSUPPORTED
#define _SEH2_EXCEPT(...) _SEH2_ALPHA_UNSUPPORTED
#define _SEH2_END _SEH2_ALPHA_UNSUPPORTED
#define _SEH2_LEAVE _SEH2_ALPHA_UNSUPPORTED
#define _SEH2_YIELD(...) _SEH2_ALPHA_UNSUPPORTED
#define _SEH2_GetExceptionInformation() _SEH2_ALPHA_UNSUPPORTED
#define _SEH2_GetExceptionCode() _SEH2_ALPHA_UNSUPPORTED
#define _SEH2_AbnormalTermination() _SEH2_ALPHA_UNSUPPORTED
#define _SEH2_VOLATILE volatile

#if !defined(__cplusplus) && !defined(__try)
#define __try _SEH2_TRY
#define __except _SEH2_EXCEPT
#define __finally _SEH2_FINALLY
#define __endtry _SEH2_END
#define __leave _SEH2_LEAVE
#endif
#endif

#define _exception_code() _SEH2_GetExceptionCode()
#define _exception_info() _SEH2_GetExceptionInformation()
#define _abnormal_termination() _SEH2_AbnormalTermination()
