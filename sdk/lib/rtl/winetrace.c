/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Trace functions for the code shared with Wine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <wine/debug.h>

#if DBG

#define TRACE_STRING_COUNT 64
#define TRACE_STRING_SIZE 256
C_ASSERT((TRACE_STRING_COUNT & (TRACE_STRING_COUNT - 1)) == 0);

static CHAR RtlpTraceStrings[TRACE_STRING_COUNT][TRACE_STRING_SIZE];
static LONG RtlpNextTraceString;

/* Strings are handed out in turn, so each one stays valid until the ring comes round */
static
PCHAR
RtlpGetTraceString(VOID)
{
    ULONG Index = (ULONG)InterlockedIncrement(&RtlpNextTraceString);

    return RtlpTraceStrings[Index % TRACE_STRING_COUNT];
}

static
BOOLEAN
RtlpIsTraceShown(
    _In_ enum __wine_debug_class Class,
    _In_opt_ const struct __wine_debug_channel *Channel)
{
    UCHAR Flags = (Channel != NULL) ? Channel->flags : 0;

    /* A channel that was never set up shows everything except traces */
    if ((Flags & (1 << __WINE_DBCL_INIT)) && Class == __WINE_DBCL_TRACE)
        return FALSE;

    return (Flags & (1 << Class)) != 0;
}

#endif

const char *
wine_dbg_vsprintf(
    const char *format,
    va_list args)
{
#if DBG
    PCHAR String = RtlpGetTraceString();

    _vsnprintf(String, TRACE_STRING_SIZE - 1, format, args);
    String[TRACE_STRING_SIZE - 1] = ANSI_NULL;
    return String;
#else
    return "";
#endif
}

const char *
wine_dbg_sprintf(
    const char *format,
    ...)
{
    const char *String;
    va_list Arguments;

    va_start(Arguments, format);
    String = wine_dbg_vsprintf(format, Arguments);
    va_end(Arguments);
    return String;
}

const char *
wine_dbgstr_wn(
    const WCHAR *str,
    int n)
{
#if DBG
    static const CHAR Digits[] = "0123456789abcdef";
    PCHAR String;
    ULONG Length = 0;
    INT Index;

    if (str == NULL)
        return "(null)";
    if (IS_INTRESOURCE(str))
        return wine_dbg_sprintf("#%04x", (ULONG)(ULONG_PTR)str);

    String = RtlpGetTraceString();
    String[Length++] = 'L';
    String[Length++] = '"';

    /* The longest escape has 5 characters; quote, dots and the null character follow */
    for (Index = 0; (n < 0) ? (str[Index] != UNICODE_NULL) : (Index < n); Index++)
    {
        WCHAR Char = str[Index];

        if (Length > TRACE_STRING_SIZE - 10)
            break;

        if (Char == '"' || Char == '\\')
        {
            String[Length++] = '\\';
            String[Length++] = (CHAR)Char;
        }
        else if (Char == '\n' || Char == '\r' || Char == '\t')
        {
            String[Length++] = '\\';
            String[Length++] = (Char == '\n') ? 'n' : (Char == '\r') ? 'r' : 't';
        }
        else if (Char >= ' ' && Char < 0x7F)
        {
            String[Length++] = (CHAR)Char;
        }
        else
        {
            String[Length++] = '\\';
            String[Length++] = Digits[(Char >> 12) & 0xF];
            String[Length++] = Digits[(Char >> 8) & 0xF];
            String[Length++] = Digits[(Char >> 4) & 0xF];
            String[Length++] = Digits[Char & 0xF];
        }
    }

    String[Length++] = '"';
    if ((n < 0) ? (str[Index] != UNICODE_NULL) : (Index < n))
    {
        String[Length++] = '.';
        String[Length++] = '.';
        String[Length++] = '.';
    }

    ASSERT(Length < TRACE_STRING_SIZE);
    String[Length] = ANSI_NULL;
    return String;
#else
    return "";
#endif
}

const char *
debugstr_us(
    const UNICODE_STRING *us)
{
    if (us == NULL)
        return "(null)";

    return wine_dbgstr_wn(us->Buffer, us->Length / sizeof(WCHAR));
}

int
wine_dbg_printf(
    const char *format,
    ...)
{
#if DBG
    va_list Arguments;
    NTSTATUS Status;

    va_start(Arguments, format);
    Status = RtlpPrintDebugMessage("", DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, format, Arguments, TRUE);
    va_end(Arguments);
    return NT_SUCCESS(Status) ? 0 : -1;
#else
    return -1;
#endif
}

int
ros_dbg_log(
    enum __wine_debug_class cls,
    struct __wine_debug_channel *ch,
    const char *file,
    const char *func,
    const int line,
    const char *format,
    ...)
{
#if DBG
    static const PCSTR ClassNames[] = { "fixme", "err", "warn", "trace" };
    CHAR Prefix[TRACE_STRING_SIZE];
    va_list Arguments;
    NTSTATUS Status;

    ASSERT((ULONG)cls < RTL_NUMBER_OF(ClassNames));

    if (!RtlpIsTraceShown(cls, ch))
        return -1;

    _snprintf(Prefix, sizeof(Prefix) - 1, "%s:(%s:%d) ", ClassNames[cls], file, line);
    Prefix[sizeof(Prefix) - 1] = ANSI_NULL;

    va_start(Arguments, format);
    Status = RtlpPrintDebugMessage(Prefix, DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, format, Arguments, TRUE);
    va_end(Arguments);
    return NT_SUCCESS(Status) ? 0 : -1;
#else
    return -1;
#endif
}
