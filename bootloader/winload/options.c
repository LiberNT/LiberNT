/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel load options from a BCD OS loader entry
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <bl.h>

static const struct
{
    ULONG Element;
    PCWSTR Option;
} OslBooleanOptions[] =
{
    {BcdOSLoaderBoolean_DetectKernelAndHal,    L" DETECTHAL"},
    {BcdOSLoaderBoolean_WinPEMode,             L" MININT"},
    {BcdOSLoaderBoolean_UseLastGoodSettings,   L" LASTKNOWNGOOD"},
    {BcdOSLoaderBoolean_UseVgaDriver,          L" BASEVIDEO"},
    {BcdOSLoaderBoolean_DisableBootDisplay,    L" NOGUIBOOT"},
    {BcdOSLoaderBoolean_UseBootProcessorOnly,  L" ONECPU"},
    {BcdOSLoaderBoolean_BootLogInitialization, L" BOOTLOG"},
    {BcdOSLoaderBoolean_VerboseObjectLoadMode, L" SOS"},
    {BcdOSLoaderBoolean_EmsEnabled,            L" REDIRECT"},
    {BcdLibraryBoolean_DisableIntegrityChecks, L" DISABLE_INTEGRITY_CHECKS"},
    /* TODO: testsigning (0x16000049), which the kernel does not support */
};

static const PCWSTR OslSafeBootModes[] =
{
    L"MINIMAL",
    L"NETWORK",
    L"DSREPAIR",
};

static
BOOLEAN
OslHasOption(
    _In_z_ PCWSTR Options,
    _In_z_ PCWSTR Prefix)
{
    SIZE_T Length = wcslen(Prefix);
    while (*Options)
    {
        while (*Options == L' ' || *Options == L'\t' || *Options == L'/')
            Options++;
        if (!_wcsnicmp(Options, Prefix, Length) &&
            (Prefix[Length - 1] == L'=' || !Options[Length] || Options[Length] == L' ' ||
             Options[Length] == L'\t' || Options[Length] == L'/'))
            return TRUE;
        while (*Options && *Options != L' ' && *Options != L'\t' && *Options != L'/')
            Options++;
    }
    return FALSE;
}

static
VOID
OslAppend(
    _Inout_ POSL_PARAMETERS Parameters,
    _In_ PCWSTR Format,
    ...)
{
    SIZE_T Length = wcslen(Parameters->LoadOptions);
    va_list Arguments;

    va_start(Arguments, Format);
    RtlStringCchVPrintfW(Parameters->LoadOptions + Length,
                         RTL_NUMBER_OF(Parameters->LoadOptions) - Length,
                         Format,
                         Arguments);
    va_end(Arguments);
}

BOOLEAN
OslNarrow(
    _Out_writes_z_(Chars) PSTR Buffer,
    _In_ ULONG Chars,
    _In_ PCWSTR Text)
{
    ULONG i;

    if (Chars == 0)
        return FALSE;

    for (i = 0; Text[i] != UNICODE_NULL; i++)
    {
        if (i >= Chars - 1 || Text[i] > 0x7F)
            return FALSE;
        Buffer[i] = (CHAR)Text[i];
    }

    Buffer[i] = ANSI_NULL;
    return TRUE;
}

BOOLEAN
OslGetParameters(
    _In_ PBM_ENTRY Entry,
    _Out_ POSL_PARAMETERS Parameters)
{
    PBCD_OBJECT Object = &Entry->Object;
    WCHAR Text[BM_LOAD_OPTIONS_CHARS];
    ULONGLONG Integer;
    BOOLEAN Enabled;
    ULONG i;

    if (!BcdGetDevice(Object, BcdOSLoaderDevice_OSDevice, &Parameters->OsDevice) ||
        !BcdGetString(Object,
                      BcdOSLoaderString_SystemRoot,
                      Parameters->SystemRoot,
                      RTL_NUMBER_OF(Parameters->SystemRoot)))
    {
        return FALSE;
    }

    Parameters->LoadOptions[0] = UNICODE_NULL;

    if (!BcdGetString(Object,
                      BcdOSLoaderString_KernelPath,
                      Parameters->KernelFile,
                      RTL_NUMBER_OF(Parameters->KernelFile)))
    {
        RtlStringCchCopyW(Parameters->KernelFile, RTL_NUMBER_OF(Parameters->KernelFile), L"ntoskrnl.exe");
    }

    if (!BcdGetString(Object,
                      BcdOSLoaderString_HalPath,
                      Parameters->HalFile,
                      RTL_NUMBER_OF(Parameters->HalFile)))
    {
        RtlStringCchCopyW(Parameters->HalFile, RTL_NUMBER_OF(Parameters->HalFile), L"hal.dll");
    }

    if (Entry->EditedOptions)
        return NT_SUCCESS(RtlStringCchCopyW(Parameters->LoadOptions, RTL_NUMBER_OF(Parameters->LoadOptions),
                                            Entry->EditedOptions));

    for (i = 0; i < RTL_NUMBER_OF(OslBooleanOptions); i++)
    {
        if (BcdGetBoolean(Object, OslBooleanOptions[i].Element, &Enabled) && Enabled)
            OslAppend(Parameters, L"%s", OslBooleanOptions[i].Option);
    }

    if (BcdGetInteger(Object, BcdOSLoaderInteger_NumberOfProcessors, &Integer))
        OslAppend(Parameters, L" NUMPROC=%I64u", Integer);

    if (BcdGetInteger(Object, BcdOSLoaderInteger_SafeBoot, &Integer) && Integer < RTL_NUMBER_OF(OslSafeBootModes))
    {
        OslAppend(Parameters, L" SAFEBOOT:%s", OslSafeBootModes[Integer]);
        if (BcdGetBoolean(Object, BcdOSLoaderBoolean_SafeBootAlternateShell, &Enabled) && Enabled)
            OslAppend(Parameters, L"(ALTERNATESHELL)");
    }

    if (!BcdGetString(Object, BcdLibraryString_LoadOptionsString, Text, RTL_NUMBER_OF(Text)))
        Text[0] = UNICODE_NULL;

    if (BcdGetBoolean(Object, BcdOSLoaderBoolean_KernelDebuggerEnabled, &Enabled) && Enabled)
    {
        OslAppend(Parameters, L" DEBUG");

        if (!(OslHasOption(Text, L"DEBUGGER=WINDBG") && OslHasOption(Text, L"DEBUGPORT=")) &&
            BcdGetInteger(Object, BcdLibraryInteger_SerialDebuggerPort, &Integer))
        {
            WCHAR Port[40];
            RtlStringCchPrintfW(Port, RTL_NUMBER_OF(Port), L"DEBUGPORT=COM%I64u", Integer);
            if (!OslHasOption(Text, Port))
                OslAppend(Parameters, L" %s", Port);
        }

        if (!OslHasOption(Text, L"BAUDRATE=") &&
            BcdGetInteger(Object, BcdLibraryInteger_SerialDebuggerBaudRate, &Integer))
            OslAppend(Parameters, L" BAUDRATE=%I64u", Integer);
    }

    if (Text[0])
        OslAppend(Parameters, L" %s", Text);

    return TRUE;
}
