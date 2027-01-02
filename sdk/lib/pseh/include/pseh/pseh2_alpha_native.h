/*
 * PROJECT:     LiberNT Portable Structured Exception Handling
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Explicit experimental GNU C Alpha lexical exception filters
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <reactos/alpha/pseh.h>

#ifdef __cplusplus
#error "Experimental Alpha lexical filters require GNU C"
#endif
#if !defined(__ALPHA_NATIVE_PSEH__) || __ALPHA_NATIVE_PSEH__ != 2
#error "Alpha native PSEH requires the qualified descriptor compiler profile"
#endif

#define __ALPHA_PSEH_CLOBBERS \
    "$0", "$1", "$2", "$3", "$4", "$5", "$6", \
    "$7", "$8", "$9", "$10", "$11", "$12", "$13", \
    "$14", "$16", "$17", "$18", "$19", "$20", "$21", \
    "$22", "$23", "$24", "$25", "$26", "$27", "$28", \
    "$f0", "$f1", "$f2", "$f3", "$f4", "$f5", "$f6", \
    "$f7", "$f8", "$f9", "$f10", "$f11", "$f12", "$f13", \
    "$f14", "$f15", "$f16", "$f17", "$f18", "$f19", "$f20", \
    "$f21", "$f22", "$f23", "$f24", "$f25", "$f26", "$f27", \
    "$f28", "$f29", "$f30", "memory"

#define _SEH2_TRY \
{ \
    __label__ __alpha_begin, __alpha_end, __alpha_catch, __alpha_done, __alpha_leave; \
    auto long __alpha_filter(struct _EXCEPTION_POINTERS *, int); \
    AlphaPsehRegistration __alpha_scope __attribute__((alpha_seh_frame, cleanup(AlphaPsehPop))) = \
        {0, (uintptr_t)__builtin_frame_address(0), (uintptr_t)&&__alpha_begin, \
         (uintptr_t)&&__alpha_end, (uintptr_t)&__alpha_filter, (uintptr_t)&&__alpha_catch, 0, 0}; \
    __asm__ __volatile__ goto ("" : : : __ALPHA_PSEH_CLOBBERS : __alpha_begin, __alpha_end, __alpha_catch); \
    if (!__alpha_filter(0, -1)) __alpha_scope.Target = 0; \
    if (!AlphaPsehPush(&__alpha_scope)) __builtin_trap(); \
__alpha_begin: \
    {

#define _SEH2_EXCEPT(...) \
__alpha_leave: __attribute__((unused)); \
    } \
__alpha_end: \
    AlphaPsehPop(&__alpha_scope); \
    goto __alpha_done; \
    long __alpha_filter(struct _EXCEPTION_POINTERS *__alpha_information, int __alpha_unwind) \
    { \
        (void)__alpha_information; \
        return __alpha_unwind == -1 ? 1 : __alpha_unwind ? 0 : (__VA_ARGS__); \
    } \
__alpha_catch: \
    {

#define _SEH2_END \
    } \
__alpha_done:; \
}

#define _SEH2_FINALLY \
__alpha_leave: __attribute__((unused)); \
    } \
__alpha_catch: \
__alpha_end: \
    AlphaPsehFinish(&__alpha_scope, 0); \
    goto __alpha_done; \
    auto void __alpha_finally(struct _EXCEPTION_POINTERS *, int) __attribute__((alpha_seh_finally)); \
    long __alpha_filter(struct _EXCEPTION_POINTERS *__alpha_information, int __alpha_unwind) \
    { \
        if (__alpha_unwind > 0) __alpha_finally(__alpha_information, __alpha_unwind == 1); \
        return 0; \
    } \
    void __alpha_finally(struct _EXCEPTION_POINTERS *__alpha_information, int __alpha_abnormal) \
    { \
        (void)__alpha_information; \
        (void)__alpha_abnormal;
#define _SEH2_AbnormalTermination() (__alpha_abnormal)
#define _SEH2_GetExceptionInformation() (__alpha_information)
#define _SEH2_GetExceptionCode() (__alpha_scope.Code)
#define _SEH2_LEAVE goto __alpha_leave
#define _SEH2_YIELD(Statement) Statement
#define _SEH2_VOLATILE volatile

#if !defined(__try)
#define __try _SEH2_TRY
#define __except _SEH2_EXCEPT
#define __finally _SEH2_FINALLY
#define __endtry _SEH2_END
#define __leave _SEH2_LEAVE
#endif
