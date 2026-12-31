/*
 * PROJECT:     LiberNT Portable SEH
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     LoongArch64 user exception registrations and scope transfers
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#pragma once

struct _EXCEPTION_POINTERS;
typedef int (^_SEH2Filter)(struct _EXCEPTION_POINTERS *, unsigned int);

#pragma pack(push, 8)
typedef struct _SEH2Frame
{
    struct _SEH2Frame *Previous;
    _SEH2Filter Filter;
    unsigned long long Jump[22];
    struct _SEH2Frame *volatile Target;
    volatile unsigned int Code;
} _SEH2Frame;
#pragma pack(pop)

extern int _SEH2Save(void *) __asm__("__intrinsic_setjmp") __attribute__((returns_twice));
extern void _SEH2Restore(void *, int) __asm__("__longjmp_noframe") __attribute__((noreturn));

static __inline _SEH2Frame *volatile *
_SEH2Head(void)
{
    return (_SEH2Frame *volatile *)__builtin_thread_pointer();
}

static __inline void
_SEH2Pop(_SEH2Frame *Frame)
{
    if (*_SEH2Head() == Frame)
        *_SEH2Head() = Frame->Previous;
}

static __inline __attribute__((noreturn)) void
_SEH2Transfer(_SEH2Frame *Target, unsigned int Code)
{
    _SEH2Frame *Frame = *_SEH2Head();
    while (Frame != Target && Frame->Filter)
        Frame = Frame->Previous;
    *_SEH2Head() = Frame->Previous;
    Frame->Target = Target;
    Frame->Code = Code;
    _SEH2Restore(Frame->Jump, 1);
}

#define _SEH2_TRY                                                           \
{                                                                           \
    __label__ __seh_setup, __seh_enter, __seh_leave, __seh_run, __seh_done;             \
    _SEH2Frame __seh_frame __attribute__((cleanup(_SEH2Pop)));               \
    unsigned int __seh_code __attribute__((unused)) = 0;                    \
    goto __seh_setup;                                                       \
    __seh_enter:                                                            \
    __seh_frame.Previous = *_SEH2Head();                                    \
    __seh_frame.Target = 0;                                                 \
    if (_SEH2Save(__seh_frame.Jump) == 0)                                   \
    {                                                                       \
        *_SEH2Head() = &__seh_frame;

#define _SEH2_CLOSE                                                         \
        goto __seh_leave;                                                   \
        __seh_leave:                                                        \
        _SEH2Pop(&__seh_frame);                                             \
    }                                                                       \
    else                                                                    \
        __seh_code = __seh_frame.Code;

#define _SEH2_EXCEPT(...)                                                   \
    _SEH2_CLOSE                                                             \
    if (!__seh_frame.Target) goto __seh_done;                               \
    goto __seh_run;                                                         \
    __seh_setup:                                                            \
    __seh_frame.Filter = ^int(struct _EXCEPTION_POINTERS *__seh_info,       \
                              unsigned int __seh_code)                      \
        { return (__VA_ARGS__); };                                          \
    goto __seh_enter;                                                       \
    __seh_run:                                                              \
    {

#define _SEH2_FINALLY                                                       \
    _SEH2_CLOSE                                                             \
    goto __seh_run;                                                         \
    __seh_setup:                                                            \
    __seh_frame.Filter = 0;                                                 \
    goto __seh_enter;                                                       \
    __seh_run:                                                              \
    {

#define _SEH2_END                                                           \
    }                                                                       \
    if (__seh_frame.Target && __seh_frame.Target != &__seh_frame)           \
        _SEH2Transfer(__seh_frame.Target, __seh_code);                       \
    goto __seh_done;                                                        \
    __seh_done:;                                                            \
}

#define _SEH2_GetExceptionInformation() (__seh_info)
#define _SEH2_GetExceptionCode() (__seh_code)
#define _SEH2_AbnormalTermination() (__seh_frame.Target != 0)
#define _SEH2_YIELD(stmt) stmt
#define _SEH2_LEAVE goto __seh_leave
#define _SEH2_VOLATILE volatile
#define _exception_info() _SEH2_GetExceptionInformation()
#define _exception_code() _SEH2_GetExceptionCode()
#define _abnormal_termination() _SEH2_AbnormalTermination()
#ifndef __try
#define __try _SEH2_TRY
#define __except _SEH2_EXCEPT
#define __finally _SEH2_FINALLY
#define __endtry _SEH2_END
#define __leave _SEH2_LEAVE
#endif
