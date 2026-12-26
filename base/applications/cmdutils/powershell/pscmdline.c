/*
 * PROJECT:     LiberNT Windows PowerShell launcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Translate Windows PowerShell 5.1 command lines for PowerShell 7
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <strsafe.h>

#include "pscmdline.h"
#include "pssettings.h"

#define NDEBUG
#include <debug.h>

typedef enum _PS_SWITCH_KIND
{
    PsSwitchFlag,
    PsSwitchValue,
    PsSwitchIgnoredValue,
    PsSwitchCommand,
    PsSwitchFile,
    PsSwitchHelp,
    PsSwitchUnsupported
} PS_SWITCH_KIND;

typedef struct _PS_SWITCH
{
    PCWSTR Name;
    SIZE_T MinimumLength;
    PS_SWITCH_KIND Kind;
    PCWSTR Canonical;
} PS_SWITCH;

static const PS_SWITCH PsSwitches[] =
{
    { L"Command", 1, PsSwitchCommand, L"-Command" },
    { L"ConfigurationName", 6, PsSwitchValue, L"-ConfigurationName" },
    { L"EncodedCommand", 1, PsSwitchValue, L"-EncodedCommand" },
    { L"ec", 2, PsSwitchValue, L"-EncodedCommand" },
    { L"EncodedArguments", 8, PsSwitchValue, L"-EncodedArguments" },
    { L"ea", 2, PsSwitchValue, L"-EncodedArguments" },
    { L"ExecutionPolicy", 2, PsSwitchValue, L"-ExecutionPolicy" },
    { L"ep", 2, PsSwitchValue, L"-ExecutionPolicy" },
    { L"File", 1, PsSwitchFile, L"-File" },
    { L"Help", 1, PsSwitchHelp, L"-?" },
    { L"?", 1, PsSwitchHelp, L"-?" },
    { L"InputFormat", 1, PsSwitchValue, L"-InputFormat" },
    { L"if", 2, PsSwitchValue, L"-InputFormat" },
    { L"Mta", 3, PsSwitchFlag, L"-Mta" },
    { L"NoExit", 3, PsSwitchFlag, L"-NoExit" },
    { L"NoLogo", 3, PsSwitchFlag, L"-NoLogo" },
    { L"NonInteractive", 4, PsSwitchFlag, L"-NonInteractive" },
    { L"NoProfile", 3, PsSwitchFlag, L"-NoProfile" },
    { L"OutputFormat", 1, PsSwitchValue, L"-OutputFormat" },
    { L"of", 2, PsSwitchValue, L"-OutputFormat" },
    { L"PSConsoleFile", 13, PsSwitchUnsupported, NULL },
    { L"Sta", 2, PsSwitchFlag, L"-Sta" },
    { L"Version", 1, PsSwitchIgnoredValue, NULL },
    { L"WindowStyle", 1, PsSwitchValue, L"-WindowStyle" },
    { L"WorkingDirectory", 2, PsSwitchIgnoredValue, NULL },
    { L"wd", 2, PsSwitchIgnoredValue, NULL },
};

static BOOLEAN
PsIsBlank(
    _In_ WCHAR Character)
{
    return Character == L' ' || Character == L'\t';
}

static BOOLEAN
PsIsDash(
    _In_ WCHAR Character)
{
    return Character == L'-' || Character == 0x2013 || Character == 0x2014 || Character == 0x2015;
}

PCWSTR
PsSkipProgramName(
    _In_ PCWSTR CommandLine)
{
    PCWSTR Cursor = CommandLine;

    ASSERT(CommandLine != NULL);

    if (*Cursor == L'"')
    {
        Cursor++;
        while (*Cursor && *Cursor != L'"')
            Cursor++;
        if (*Cursor == L'"')
            Cursor++;
    }
    else
    {
        while (*Cursor && !PsIsBlank(*Cursor))
            Cursor++;
    }
    while (PsIsBlank(*Cursor))
        Cursor++;
    return Cursor;
}

SIZE_T
PsTranslatedLength(
    _In_ PCWSTR Arguments)
{
    ASSERT(Arguments != NULL);
    return wcslen(Arguments) * 11 + 64;
}

static BOOLEAN
PsIsBase64(
    _In_ PCWSTR Value)
{
    SIZE_T Count = 0;
    SIZE_T Padding = 0;

    ASSERT(Value != NULL);

    if (!*Value)
        return FALSE;
    for (; *Value; Value++)
    {
        if (*Value == L' ' || *Value == L'\t' || *Value == L'\r' || *Value == L'\n')
            continue;
        if (*Value == L'=')
        {
            Padding++;
        }
        else if (Padding ||
                 !((*Value >= L'A' && *Value <= L'Z') ||
                   (*Value >= L'a' && *Value <= L'z') ||
                   (*Value >= L'0' && *Value <= L'9') ||
                   *Value == L'+' || *Value == L'/'))
        {
            return FALSE;
        }
        Count++;
    }
    ASSERT(Padding <= Count);
    return Padding <= 2 && Count % 4 == 0;
}

static BOOLEAN
PsIsScriptName(
    _In_ PCWSTR File)
{
    SIZE_T Length;

    ASSERT(File != NULL);

    Length = wcslen(File);
    return Length > 4 && !_wcsicmp(File + Length - 4, L".ps1");
}

static BOOLEAN
PsNextToken(
    _Inout_ PCWSTR *Cursor,
    _Out_ PCWSTR *Start,
    _Out_writes_z_(ValueLength) PWSTR Value,
    _In_ SIZE_T ValueLength)
{
    PCWSTR Position = *Cursor;
    SIZE_T Length = 0;
    SIZE_T Slashes;
    BOOLEAN Quoted = FALSE;

    ASSERT(ValueLength > wcslen(Position));

    while (PsIsBlank(*Position))
        Position++;
    *Start = Position;
    if (!*Position)
    {
        *Cursor = Position;
        Value[0] = UNICODE_NULL;
        return FALSE;
    }

    while (*Position && (Quoted || !PsIsBlank(*Position)))
    {
        if (*Position == L'\\')
        {
            for (Slashes = 0; *Position == L'\\'; Slashes++)
                Position++;
            if (*Position == L'"')
            {
                for (; Slashes >= 2; Slashes -= 2)
                    Value[Length++] = L'\\';
                if (Slashes)
                {
                    Value[Length++] = L'"';
                    Position++;
                }
            }
            else
            {
                for (; Slashes; Slashes--)
                    Value[Length++] = L'\\';
            }
            continue;
        }
        if (*Position == L'"')
        {
            if (Quoted && Position[1] == L'"')
            {
                Value[Length++] = L'"';
                Position += 2;
                continue;
            }
            Quoted = !Quoted;
            Position++;
            continue;
        }
        Value[Length++] = *Position++;
    }

    ASSERT(Length < ValueLength);
    Value[Length] = UNICODE_NULL;
    *Cursor = Position;
    return TRUE;
}

static const PS_SWITCH *
PsFindSwitch(
    _In_ PCWSTR Token)
{
    PCWSTR Name;
    SIZE_T Length;
    ULONG Index;

    if (!PsIsDash(Token[0]) && Token[0] != L'/')
        return NULL;
    Name = Token + 1;
    Length = wcslen(Name);
    if (Length == 0)
        return NULL;

    for (Index = 0; Index < ARRAYSIZE(PsSwitches); Index++)
    {
        if (Length >= PsSwitches[Index].MinimumLength &&
            Length <= wcslen(PsSwitches[Index].Name) &&
            _wcsnicmp(Name, PsSwitches[Index].Name, Length) == 0)
        {
            return &PsSwitches[Index];
        }
    }
    return NULL;
}

static BOOLEAN
PsAppend(
    _Inout_updates_z_(OutputLength) PWSTR Output,
    _In_ SIZE_T OutputLength,
    _In_ PCWSTR First,
    _In_opt_ PCWSTR Second)
{
    if (Output[0] && FAILED(StringCchCatW(Output, OutputLength, L" ")))
        return FALSE;
    if (FAILED(StringCchCatW(Output, OutputLength, First)))
        return FALSE;
    if (Second && FAILED(StringCchCatW(Output, OutputLength, Second)))
        return FALSE;
    return TRUE;
}

PS_TRANSLATE_STATUS
PsTranslateArguments(
    _In_ PCWSTR Arguments,
    _Out_writes_z_(OutputLength) PWSTR Output,
    _In_ SIZE_T OutputLength,
    _Out_writes_z_(FileLength) PWSTR File,
    _In_ SIZE_T FileLength,
    _Out_ PBOOLEAN HasExecutionPolicy)
{
    const PS_SWITCH *Switch;
    PCWSTR Cursor = Arguments;
    PCWSTR Start;
    PCWSTR ValueStart;
    PWSTR Token;
    PWSTR Value;
    SIZE_T TokenLength;
    SIZE_T ValueLength;
    PS_TRANSLATE_STATUS Status = PsTranslateSuccess;

    ASSERT(Arguments != NULL);
    ASSERT(Output != NULL);
    ASSERT(File != NULL);
    ASSERT(OutputLength >= PsTranslatedLength(Arguments));
    ASSERT(FileLength > 0);
    ASSERT(HasExecutionPolicy != NULL);

    *HasExecutionPolicy = FALSE;
    Output[0] = UNICODE_NULL;
    File[0] = UNICODE_NULL;
    TokenLength = wcslen(Arguments) + 1;
    Token = HeapAlloc(GetProcessHeap(), 0, TokenLength * 2 * sizeof(WCHAR));
    if (!Token)
        return PsTranslateBufferTooSmall;
    Value = Token + TokenLength;

    while (PsNextToken(&Cursor, &Start, Token, TokenLength))
    {
        Switch = PsFindSwitch(Token);
        if (!Switch)
        {
            if (!PsAppend(Output, OutputLength, L"-Command ", Start))
                Status = PsTranslateBufferTooSmall;
            break;
        }

        switch (Switch->Kind)
        {
            case PsSwitchFlag:
            case PsSwitchHelp:
                if (!PsAppend(Output, OutputLength, Switch->Canonical, NULL))
                    Status = PsTranslateBufferTooSmall;
                break;

            case PsSwitchValue:
            case PsSwitchIgnoredValue:
            case PsSwitchUnsupported:
                if (!PsNextToken(&Cursor, &ValueStart, Value, TokenLength))
                {
                    Status = PsTranslateMissingValue;
                    break;
                }
                if (Switch->Kind == PsSwitchUnsupported)
                {
                    Status = PsTranslateUnsupported;
                    break;
                }
                if (Switch->Kind == PsSwitchIgnoredValue)
                    break;
                if ((!wcscmp(Switch->Canonical, L"-EncodedCommand") || !wcscmp(Switch->Canonical, L"-EncodedArguments")) &&
                    !PsIsBase64(Value))
                {
                    Status = PsTranslateBadValue;
                    break;
                }
                if (!wcscmp(Switch->Canonical, L"-ExecutionPolicy"))
                {
                    if (!PsIsExecutionPolicy(Value))
                    {
                        Status = PsTranslateBadPolicy;
                        break;
                    }
                    *HasExecutionPolicy = TRUE;
                }
                if (!PsAppend(Output, OutputLength, Switch->Canonical, L" ") ||
                    FAILED(StringCchCatNW(Output, OutputLength, ValueStart, Cursor - ValueStart)))
                {
                    Status = PsTranslateBufferTooSmall;
                }
                break;

            case PsSwitchCommand:
                while (PsIsBlank(*Cursor))
                    Cursor++;
                if (!*Cursor)
                {
                    Status = PsTranslateMissingValue;
                    break;
                }
                if (!PsAppend(Output, OutputLength, L"-Command", NULL) ||
                    (*Cursor && !PsAppend(Output, OutputLength, Cursor, NULL)))
                {
                    Status = PsTranslateBufferTooSmall;
                }
                Cursor += wcslen(Cursor);
                break;

            case PsSwitchFile:
                while (PsIsBlank(*Cursor))
                    Cursor++;
                if (!*Cursor)
                {
                    Status = PsTranslateMissingValue;
                    break;
                }
                PsNextToken(&Cursor, &ValueStart, Value, TokenLength);
                if (!PsAppend(Output, OutputLength, L"-File", NULL) ||
                    !PsAppend(Output, OutputLength, wcscmp(Value, L"-") ? ValueStart : L"-", NULL))
                {
                    Status = PsTranslateBufferTooSmall;
                }
                if (!wcscmp(Value, L"-"))
                {
                    Cursor += wcslen(Cursor);
                    break;
                }
                for (ValueLength = wcslen(Value); ValueLength && Value[ValueLength - 1] == L' '; ValueLength--)
                    Value[ValueLength - 1] = UNICODE_NULL;
                if (FAILED(StringCchCopyW(File, FileLength, Value)))
                {
                    Status = PsTranslateBufferTooSmall;
                }
                else if (Status == PsTranslateSuccess && !PsIsScriptName(File))
                {
                    Status = PsTranslateNotScript;
                }
                Cursor += wcslen(Cursor);
                break;
        }
        if (Status != PsTranslateSuccess)
            break;
    }

    HeapFree(GetProcessHeap(), 0, Token);
    ASSERT(Status != PsTranslateSuccess || wcslen(Output) < OutputLength);
    return Status;
}
