/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Formats and filters debug messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <ndk/kdtypes.h>
#include <ndk/kdfuncs.h>

#define NDEBUG
#include <debug.h>

#define RTL_DEBUG_MESSAGE_SIZE 512

/* Fills Message with the prefix and the formatted text; a text that does not fit ends with a line feed */
static
VOID
RtlpFormatDebugMessage(
    _Out_ PSTRING Message,
    _Out_writes_(RTL_DEBUG_MESSAGE_SIZE) PCHAR Buffer,
    _In_z_ PCCH Prefix,
    _In_z_ PCCH Format,
    _In_ va_list Arguments)
{
    SIZE_T PrefixLength = strlen(Prefix);
    SIZE_T Length = RTL_DEBUG_MESSAGE_SIZE;
    INT Written;

    if (PrefixLength < RTL_DEBUG_MESSAGE_SIZE)
    {
        RtlCopyMemory(Buffer, Prefix, PrefixLength);
        Written = _vsnprintf(Buffer + PrefixLength, RTL_DEBUG_MESSAGE_SIZE - PrefixLength, Format, Arguments);
        if (Written >= 0)
            Length = PrefixLength + (ULONG)Written;
    }
    else
    {
        RtlCopyMemory(Buffer, Prefix, RTL_DEBUG_MESSAGE_SIZE);
    }

    if (Length >= RTL_DEBUG_MESSAGE_SIZE)
    {
        Length = RTL_DEBUG_MESSAGE_SIZE - 1;
        Buffer[Length - 1] = '\n';
        Buffer[Length] = ANSI_NULL;
    }

    ASSERT(Length < RTL_DEBUG_MESSAGE_SIZE);
    ASSERT(Buffer[Length] == ANSI_NULL);

    Message->Buffer = Buffer;
    Message->Length = (USHORT)Length;
    Message->MaximumLength = RTL_DEBUG_MESSAGE_SIZE;
}

static
BOOLEAN
RtlpIsDebugMessageShown(
    _In_ ULONG ComponentId,
    _In_ ULONG Level)
{
    if (ComponentId == RTL_DEBUG_PRINT_UNFILTERED)
        return TRUE;

    /* A debugger of the process sees all output of the default component */
    if (ComponentId == DPFLTR_DEFAULT_ID && RtlpCheckForActiveDebugger())
        return TRUE;

    return NtQueryDebugFilterState(ComponentId, Level) == (NTSTATUS)TRUE;
}

NTSTATUS
NTAPI
RtlpPrintDebugMessage(
    _In_z_ PCCH Prefix,
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_z_ PCCH Format,
    _In_ va_list Arguments,
    _In_ BOOLEAN BreakOnControlC)
{
    CHAR Buffer[RTL_DEBUG_MESSAGE_SIZE];
    STRING Message;
    NTSTATUS Status;

    if (!RtlpDebugPrintWanted() || !RtlpIsDebugMessageShown(ComponentId, Level))
        return STATUS_SUCCESS;

    Status = STATUS_SUCCESS;
    _SEH2_TRY
    {
        RtlpFormatDebugMessage(&Message, Buffer, Prefix, Format, Arguments);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        return Status;

    Status = RtlpDebugPrint(&Message, ComponentId, Level);
    if (Status == STATUS_BREAKPOINT && BreakOnControlC)
    {
        DbgBreakPointWithStatus(DBG_STATUS_CONTROL_C);
        Status = STATUS_SUCCESS;
    }

    return Status;
}

/*
 * @implemented
 */
ULONG
__cdecl
DbgPrint(
    _In_z_ _Printf_format_string_ PCSTR Format,
    ...)
{
    va_list Arguments;
    NTSTATUS Status;

    va_start(Arguments, Format);
    Status = RtlpPrintDebugMessage("", DPFLTR_DEFAULT_ID, DPFLTR_INFO_LEVEL, Format, Arguments, TRUE);
    va_end(Arguments);
    return Status;
}

/*
 * @implemented
 */
ULONG
__cdecl
DbgPrintEx(
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_z_ _Printf_format_string_ PCSTR Format,
    ...)
{
    va_list Arguments;
    NTSTATUS Status;

    va_start(Arguments, Format);
    Status = RtlpPrintDebugMessage("", ComponentId, Level, Format, Arguments, TRUE);
    va_end(Arguments);
    return Status;
}

/*
 * @implemented
 */
ULONG
__cdecl
DbgPrintReturnControlC(
    _In_z_ _Printf_format_string_ PCCH Format,
    ...)
{
    va_list Arguments;
    NTSTATUS Status;

    va_start(Arguments, Format);
    Status = RtlpPrintDebugMessage("", RTL_DEBUG_PRINT_UNFILTERED, DPFLTR_ERROR_LEVEL, Format, Arguments, FALSE);
    va_end(Arguments);
    return Status;
}

/*
 * @implemented
 */
ULONG
NTAPI
vDbgPrintEx(
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_z_ PCCH Format,
    _In_ va_list Arguments)
{
    return RtlpPrintDebugMessage("", ComponentId, Level, Format, Arguments, TRUE);
}

/*
 * @implemented
 */
ULONG
NTAPI
vDbgPrintExWithPrefix(
    _In_z_ PCCH Prefix,
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_z_ PCCH Format,
    _In_ va_list Arguments)
{
    return RtlpPrintDebugMessage(Prefix, ComponentId, Level, Format, Arguments, TRUE);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
DbgQueryDebugFilterState(
    _In_ ULONG ComponentId,
    _In_ ULONG Level)
{
    return NtQueryDebugFilterState(ComponentId, Level);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
DbgSetDebugFilterState(
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_ BOOLEAN State)
{
    return ZwSetDebugFilterState(ComponentId, Level, State);
}
