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
/* The Microsoft intrinsic that the headers use in a build without assertions, which GCC does not have */
#if !defined(__clang__) && !defined(__noop)
#define __noop(...) ((void)0)
#endif
#ifdef __APPLE__
/* These headers forbid the wide string functions when wchar_t has 16 bits; hostrt.c has them with that type */
#pragma push_macro("__WCHAR_MAX__")
#undef __WCHAR_MAX__
#endif
/* The headers of the host C library bring names of the Windows headers with them */
#define timeval host_timeval
#define uuid_t host_uuid_t
#define fd_set host_fd_set
#define select host_select
#define gethostname host_gethostname
#define u_long host_u_long
#define ulong host_ulong
#include <sys/types.h>
#include <sys/select.h>
#include <sys/time.h>
#ifdef __cplusplus
#include <time.h>
#endif
#ifdef __APPLE__
#include <sys/_types/_uuid_t.h>
#include <sys/_endian.h>
#include <unistd.h>
#include <inttypes.h>
#include <wchar.h>
#endif
#include <stdlib.h>
#undef timeval
#undef uuid_t
#undef fd_set
#undef select
#undef gethostname
#undef u_long
#undef ulong
#undef FD_CLR
#undef FD_ISSET
#undef FD_SET
#undef FD_SETSIZE
#undef FD_ZERO
#ifdef __APPLE__
#undef htonl
#undef htons
#undef ntohl
#undef ntohs
#undef htonll
#undef ntohll
#pragma pop_macro("__WCHAR_MAX__")
/* Mach-O has no section by name alone, and no test reads one */
#define section(Name) __unused__
#endif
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
#ifndef HOST_32BIT_SOURCE
#define _WIN64 1
#endif
#define WIN32 1
#define _MSC_EXTENSIONS 0
#define _CRT_STRINGIZE_(_Value) #_Value
#define _CRT_STRINGIZE(_Value) _CRT_STRINGIZE_(_Value)
#define __unaligned
#if defined(__cplusplus) && !defined(__clang__)
#define __is_literal __is_literal_type
#endif
#include <wchar.h>
#include <wctype.h>
#ifdef __cplusplus
#include <string.h>
#include <new>
/* The guard of this header in libstdc++, which ATL tests */
#ifndef _NEW
#define _NEW
#endif
/* The SAL headers define __null, which the compiler's NULL would expand to */
#undef NULL
#define NULL 0LL
extern "C" {
#endif
#ifdef HOST_SHARED_USER_PAGE
extern unsigned char HostSharedUserPage[];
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
/* The assembler name of a symbol, for a definition the headers do not let a test write under its own name */
#define HOST_STRING2(x) #x
#define HOST_STRING(x) HOST_STRING2(x)
#define HOST_SYMBOL(Name) __asm__(HOST_STRING(__USER_LABEL_PREFIX__) Name)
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
