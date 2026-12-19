/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Force-included first: what MinGW predefines, so the Windows headers see the compiler they expect
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOSTPRELUDE_H
#define _HOSTPRELUDE_H
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
/* The host stdarg.h gives va_list */
#define _VA_LIST_DEFINED
#ifdef __cplusplus
#include <mm_malloc.h>
#define _Thread_local __thread
#endif
#define __stdcall
#define __cdecl
#define __fastcall
#define __thiscall
#define _stdcall
#define _cdecl
#ifdef __cplusplus
#define __forceinline inline __attribute__((__always_inline__))
#else
#define __forceinline extern __inline__ __attribute__((__always_inline__, __gnu_inline__))
#endif
#define __int8 char
#define __int16 short
#define __int32 int
#define __int64 long long
#define __declspec(x) __HOST_DECLSPEC_##x
#define __HOST_DECLSPEC_dllimport
#define __HOST_DECLSPEC_dllexport
#define __HOST_DECLSPEC_noreturn __attribute__((noreturn))
#define __HOST_DECLSPEC_noinline __attribute__((noinline))
#define __HOST_DECLSPEC_selectany __attribute__((weak))
#define __HOST_DECLSPEC_align(n) __attribute__((aligned(n)))
#define __HOST_DECLSPEC_thread __thread
#define __HOST_DECLSPEC_naked
#define __HOST_DECLSPEC_nothrow
#define __HOST_DECLSPEC_novtable
#define __HOST_DECLSPEC_restrict
#define __HOST_DECLSPEC_noalias
#define __HOST_DECLSPEC_deprecated __attribute__((deprecated))
#define __HOST_DECLSPEC_allocate(x)
#define __HOST_DECLSPEC_code_seg(x)
#define __HOST_DECLSPEC_guard(x)
#define __HOST_DECLSPEC_uuid(x)
#define __HOST_DECLSPEC_property(...)
#define __HOST_DECLSPEC_safebuffers
#define __HOST_DECLSPEC_empty_bases
#define __HOST_DECLSPEC_intrin_type
#define _WIN32 1
#define _WIN64 1
#define WIN32 1
#define _MSC_EXTENSIONS 0
#define __unaligned
#include <wchar.h>
#ifdef __cplusplus
#include <string.h>
#include <new>
/* The SAL headers define __null, which the compiler's NULL would expand to */
#undef NULL
#define NULL 0LL
extern "C" {
#endif
/* The Microsoft C library names the sources use; hostrt.c has them with a 16-bit wchar_t */
int _vsnprintf(char *Buffer, size_t Count, const char *Format, va_list Arguments);
int _snprintf(char *Buffer, size_t Count, const char *Format, ...);
int _swprintf(wchar_t *Buffer, const wchar_t *Format, ...);
int _snwprintf(wchar_t *Buffer, size_t Count, const wchar_t *Format, ...);
int _wcsicmp(const wchar_t *a, const wchar_t *b);
int _wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n);
int _stricmp(const char *a, const char *b);
int _strnicmp(const char *a, const char *b, size_t n);
unsigned long long _strtoui64(const char *String, char **End, int Base);
wchar_t *_wcsupr(wchar_t *s);
wchar_t *_wcslwr(wchar_t *s);
int _vsnwprintf(wchar_t *Buffer, size_t Count, const wchar_t *Format, va_list Arguments);
#ifdef __cplusplus
}
#endif
#define __MINGW_EXTENSION __extension__
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif
#define __MINGW_NOTHROW
#define __MINGW_ATTRIB_PURE __attribute__((pure))
#define __MINGW_ATTRIB_NORETURN __attribute__((noreturn))
#define __CRT_INLINE static __inline__
/* The host C library defines these */
#define _SIZE_T_DEFINED
#define _SSIZE_T_DEFINED
#ifndef MAXULONGLONG
#define MAXULONGLONG ((ULONGLONG)~((ULONGLONG)0))
#endif
#endif
