/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests to the kernel debugger
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <ndk/kdtypes.h>

#define NDEBUG
#include <debug.h>

/*
 * @implemented
 */
ULONG
NTAPI
DbgPrompt(
    _In_z_ PCCH Prompt,
    _Out_writes_bytes_(MaximumResponseLength) PCH Response,
    _In_ ULONG MaximumResponseLength)
{
    STRING Output;

    RtlInitString(&Output, Prompt);
    return DebugService(BREAKPOINT_PROMPT,
                        Output.Buffer,
                        (PVOID)(ULONG_PTR)Output.Length,
                        Response,
                        (PVOID)(ULONG_PTR)min(MaximumResponseLength, MAXUSHORT));
}

/*
 * @implemented
 */
VOID
NTAPI
DbgCommandString(
    _In_z_ PCCH Name,
    _In_z_ PCCH Command)
{
    STRING NameString;
    STRING CommandString;

    RtlInitString(&NameString, Name);
    RtlInitString(&CommandString, Command);
    DebugService2(&NameString, &CommandString, BREAKPOINT_COMMAND_STRING);
}

static
VOID
RtlpReportImageSymbols(
    _In_ PSTRING Name,
    _In_ PVOID Base,
    _In_ ULONG_PTR ProcessId,
    _In_ ULONG Service)
{
    PIMAGE_NT_HEADERS NtHeaders;
    KD_SYMBOLS_INFO SymbolsInfo;

    SymbolsInfo.BaseOfDll = Base;
    SymbolsInfo.ProcessId = ProcessId;
    SymbolsInfo.CheckSum = 0;
    SymbolsInfo.SizeOfImage = 0;

    NtHeaders = RtlImageNtHeader(Base);
    if (NtHeaders != NULL)
    {
        /* Both fields have the same offset in 32-bit and 64-bit images */
        SymbolsInfo.CheckSum = NtHeaders->OptionalHeader.CheckSum;
        SymbolsInfo.SizeOfImage = NtHeaders->OptionalHeader.SizeOfImage;
    }

    DebugService2(Name, &SymbolsInfo, Service);
}

/*
 * @implemented
 */
VOID
NTAPI
DbgLoadImageSymbols(
    _In_ PSTRING Name,
    _In_ PVOID Base,
    _In_ ULONG_PTR ProcessId)
{
    RtlpReportImageSymbols(Name, Base, ProcessId, BREAKPOINT_LOAD_SYMBOLS);
}

/*
 * @implemented
 */
VOID
NTAPI
DbgUnLoadImageSymbols(
    _In_ PSTRING Name,
    _In_ PVOID Base,
    _In_ ULONG_PTR ProcessId)
{
    RtlpReportImageSymbols(Name, Base, ProcessId, BREAKPOINT_UNLOAD_SYMBOLS);
}
