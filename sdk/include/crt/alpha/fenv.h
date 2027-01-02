/*
 * PROJECT:     LiberNT CRT headers
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Declare the MinGW Alpha floating environment contract
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#ifndef _FENV_H_
#define _FENV_H_

#include <float.h>

#define FE_INEXACT 0x00000001
#define FE_UNDERFLOW 0x00000002
#define FE_OVERFLOW 0x00000004
#define FE_DIVBYZERO 0x00000008
#define FE_INVALID 0x00000010
#define FE_ALL_EXCEPT (FE_DIVBYZERO | FE_INEXACT | FE_INVALID | FE_OVERFLOW | FE_UNDERFLOW)
#define FE_TONEAREST 0x00000000
#define FE_UPWARD 0x00000200
#define FE_DOWNWARD 0x00000100
#define FE_TOWARDZERO 0x00000300

#ifndef RC_INVOKED
typedef struct
{
    unsigned long _Fe_ctl;
    unsigned long _Fe_stat;
} fenv_t;
typedef unsigned long fexcept_t;

#ifdef __cplusplus
extern "C" {
#endif

extern const fenv_t __mingw_fe_dfl_env;
#define FE_DFL_ENV (&__mingw_fe_dfl_env)

int __cdecl feclearexcept(int);
int __cdecl fegetexceptflag(fexcept_t *, int);
int __cdecl feraiseexcept(int);
int __cdecl fesetexceptflag(const fexcept_t *, int);
int __cdecl fetestexcept(int);
int __cdecl fegetround(void);
int __cdecl fesetround(int);
int __cdecl fegetenv(fenv_t *);
int __cdecl fesetenv(const fenv_t *);
int __cdecl feupdateenv(const fenv_t *);
int __cdecl feholdexcept(fenv_t *);

#ifdef _GNU_SOURCE
int __cdecl feenableexcept(int);
int __cdecl fedisableexcept(int);
int __cdecl fegetexcept(void);
#endif

#ifdef __cplusplus
}
#endif
#endif
#endif
