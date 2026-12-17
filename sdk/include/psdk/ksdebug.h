/*
 * PROJECT:     LiberNT PSDK
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Debug messages of kernel streaming drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _KSDEBUG_
#define _KSDEBUG_

#include <evntrace.h>

/* A note for "#pragma message" with the place it is at */
#ifndef REMIND
#define QUOTE(x) #x
#define QQUOTE(y) QUOTE(y)
#define REMIND(str) __FILE__ "(" QQUOTE(__LINE__) ") : " str
#endif

#ifdef _NTDDK_

#define DEBUGLVL_ERROR   TRACE_LEVEL_ERROR
#define DEBUGLVL_WARNING TRACE_LEVEL_WARNING
#define DEBUGLVL_INFO    TRACE_LEVEL_INFORMATION
#define DEBUGLVL_TERSE   TRACE_LEVEL_INFORMATION
#define DEBUGLVL_VERBOSE TRACE_LEVEL_VERBOSE
#define DEBUGLVL_BLAB    TRACE_LEVEL_VERBOSE

#if DBG

/*
 * A driver sets its level with DEBUG_LEVEL, or names a variable for it with DEBUG_VARIABLE.
 * The one source file that defines KSDEBUG_INIT before this header holds the variable.
 */
#if !defined(DEBUG_LEVEL)
#define _KSDEBUG_START_LEVEL DEBUGLVL_TERSE
#else
#define _KSDEBUG_START_LEVEL DEBUG_LEVEL
#endif

#if !defined(DEBUG_VARIABLE)
#define DEBUG_VARIABLE _KSDEBUG_START_LEVEL
#else
#ifdef __cplusplus
extern "C"
{
#endif
#ifdef KSDEBUG_INIT
ULONG DEBUG_VARIABLE = _KSDEBUG_START_LEVEL;
#else
extern ULONG DEBUG_VARIABLE;
#endif
#ifdef __cplusplus
}
#endif
#endif

/* The message is an argument list in parentheses. An error stops in the debugger. */
#define _DbgPrintF(lvl, strings) \
    do \
    { \
        if ((lvl) <= DEBUG_VARIABLE) \
        { \
            DbgPrint(STR_MODULENAME); \
            DbgPrint strings; \
            DbgPrint("\n"); \
            if ((lvl) == DEBUGLVL_ERROR) \
                DbgBreakPoint(); \
        } \
    } while (0)

#if NTDDI_VERSION >= NTDDI_WINXP
#define _DbgPrintFEx(component, lvl, strings) \
    do \
    { \
        if ((lvl) <= DEBUG_VARIABLE) \
        { \
            DbgPrintEx(component, lvl, STR_MODULENAME); \
            DbgPrintEx(component, lvl, strings); \
            DbgPrintEx(component, lvl, "\n"); \
            if ((lvl) == DEBUGLVL_ERROR) \
                DbgBreakPoint(); \
        } \
    } while (0)
#endif

#else /* !DBG */

#define _DbgPrintF(lvl, strings)
#if NTDDI_VERSION >= NTDDI_WINXP
#define _DbgPrintFEx(component, lvl, strings)
#endif

#endif /* DBG */

#endif /* _NTDDK_ */

/* The names of the major functions, for a source file that asks for them */
#if DBG && defined(IRPMJFUNCDESC)
static const PCHAR IrpMjFuncDesc[] =
{
    "IRP_MJ_CREATE",
    "IRP_MJ_CREATE_NAMED_PIPE",
    "IRP_MJ_CLOSE",
    "IRP_MJ_READ",
    "IRP_MJ_WRITE",
    "IRP_MJ_QUERY_INFORMATION",
    "IRP_MJ_SET_INFORMATION",
    "IRP_MJ_QUERY_EA",
    "IRP_MJ_SET_EA",
    "IRP_MJ_FLUSH_BUFFERS",
    "IRP_MJ_QUERY_VOLUME_INFORMATION",
    "IRP_MJ_SET_VOLUME_INFORMATION",
    "IRP_MJ_DIRECTORY_CONTROL",
    "IRP_MJ_FILE_SYSTEM_CONTROL",
    "IRP_MJ_DEVICE_CONTROL",
    "IRP_MJ_INTERNAL_DEVICE_CONTROL",
    "IRP_MJ_SHUTDOWN",
    "IRP_MJ_LOCK_CONTROL",
    "IRP_MJ_CLEANUP",
    "IRP_MJ_CREATE_MAILSLOT",
    "IRP_MJ_QUERY_SECURITY",
    "IRP_MJ_SET_SECURITY",
    "IRP_MJ_POWER",
    "IRP_MJ_SYSTEM_CONTROL",
    "IRP_MJ_DEVICE_CHANGE",
    "IRP_MJ_QUERY_QUOTA",
    "IRP_MJ_SET_QUOTA",
    "IRP_MJ_PNP"
};
#endif

#endif /* _KSDEBUG_ */
