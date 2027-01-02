/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The message boxes of hard errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usersrv.h"
#include "resource.h"
#include <ndk/extypes.h>
#include <ndk/mmfuncs.h>

#define HARDERROR_TEXT 2048
#define HARDERROR_SPEC 16
#define HARDERROR_NO_TIMEOUT 0xFFFFFFFF
#define HARDERROR_OVERRIDE_MODE 0x10000000
#define HARDERROR_ID_TIMEOUT 32000

int WINAPI MessageBoxTimeoutW(_In_opt_ HWND Window, _In_ LPCWSTR Text, _In_ LPCWSTR Caption, _In_ UINT Type, _In_ WORD Language, _In_ DWORD Timeout);

/* One box, on a thread of its own on the input desktop */
typedef struct _USER_HARD_ERROR
{
    NTSTATUS Status;
    ULONG Options;
    ULONG Count;
    UINT Style;
    DWORD Timeout;
    ULONG Response;
    BOOL Waits;
    ULONG_PTR Values[MAXIMUM_HARDERROR_PARAMETERS];
    PWSTR Strings[MAXIMUM_HARDERROR_PARAMETERS];
    WCHAR Application[64];
    WCHAR Caption[256];
    WCHAR Text[HARDERROR_TEXT];
} USER_HARD_ERROR, *PUSER_HARD_ERROR;

static
VOID
HardErrorFree(
    _In_ PUSER_HARD_ERROR Error)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Error->Strings); Index++)
    {
        if (Error->Strings[Index] != NULL)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Error->Strings[Index]);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Error);
}

static
VOID
HardErrorAppend(
    _Inout_updates_(Size) PWSTR Buffer,
    _In_ SIZE_T Size,
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length)
{
    SIZE_T Used = wcslen(Buffer);

    ASSERT(Used < Size);
    Length = min(Length, Size - Used - 1);
    RtlCopyMemory(Buffer + Used, Text, Length * sizeof(WCHAR));
    Buffer[Used + Length] = UNICODE_NULL;
}

static
PWSTR
HardErrorReadString(
    _In_ HANDLE Process,
    _In_ ULONG_PTR Address)
{
    UNICODE_STRING String;
    PWSTR Copy;

    if (!NT_SUCCESS(NtReadVirtualMemory(Process, (PVOID)Address, &String, sizeof(String), NULL)))
        return NULL;
    String.Length &= ~(sizeof(WCHAR) - 1);
    Copy = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, String.Length + sizeof(WCHAR));
    if (Copy == NULL)
        return NULL;
    if (String.Length != 0 && !NT_SUCCESS(NtReadVirtualMemory(Process, String.Buffer, Copy, String.Length, NULL)))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Copy);
        return NULL;
    }
    return Copy;
}

static
VOID
HardErrorReadApplication(
    _In_ HANDLE Process,
    _Inout_ PUSER_HARD_ERROR Error)
{
    WCHAR Buffer[sizeof(UNICODE_STRING) / sizeof(WCHAR) + MAX_PATH];
    PUNICODE_STRING Name = (PUNICODE_STRING)Buffer;
    ULONG Length;
    ULONG Start;

    if (NT_SUCCESS(NtQueryInformationProcess(Process, ProcessImageFileName, Name, sizeof(Buffer), &Length)) &&
        Name->Length != 0)
    {
        Length = Name->Length / sizeof(WCHAR);
        for (Start = Length; Start != 0 && Name->Buffer[Start - 1] != L'\\'; Start--)
            continue;
        HardErrorAppend(Error->Application, ARRAYSIZE(Error->Application), Name->Buffer + Start, Length - Start);
    }
    if (Error->Application[0] == UNICODE_NULL)
        HardErrorAppend(Error->Application, ARRAYSIZE(Error->Application), L"System Process", 14);
}

/* The system message of a status: "{caption}" on a first line of its own, then the text */
static
VOID
HardErrorMessage(
    _In_ NTSTATUS Status,
    _Out_writes_(CaptionSize) PWSTR Caption,
    _In_ ULONG CaptionSize,
    _Out_writes_(TextSize) PWSTR Text,
    _In_ ULONG TextSize)
{
    PMESSAGE_RESOURCE_ENTRY Entry = NULL;
    UNICODE_STRING Wide = { 0 };
    ANSI_STRING Ansi;
    PCWSTR Start;
    PCWSTR End;
    PCWSTR Close;
    ULONG Length;

    Caption[0] = UNICODE_NULL;
    Text[0] = UNICODE_NULL;
    if (!NT_SUCCESS(RtlFindMessage(GetModuleHandleW(L"ntdll.dll"), (ULONG)(ULONG_PTR)RT_MESSAGETABLE, 0, Status, &Entry)))
        return;
    if (Entry->Flags & MESSAGE_RESOURCE_UNICODE)
    {
        Start = (PCWSTR)Entry->Text;
        Length = (Entry->Length - FIELD_OFFSET(MESSAGE_RESOURCE_ENTRY, Text)) / sizeof(WCHAR);
        End = Start + wcsnlen(Start, Length);
    }
    else
    {
        RtlInitAnsiString(&Ansi, (PCSZ)Entry->Text);
        if (!NT_SUCCESS(RtlAnsiStringToUnicodeString(&Wide, &Ansi, TRUE)))
            return;
        Start = Wide.Buffer;
        End = Start + Wide.Length / sizeof(WCHAR);
    }
    while (End > Start && (End[-1] == L'\r' || End[-1] == L'\n'))
        End--;
    if (Start < End && *Start == L'{')
    {
        for (Close = Start; Close < End && *Close != L'}'; Close++)
            continue;
        if (Close < End)
        {
            HardErrorAppend(Caption, CaptionSize, Start + 1, Close - Start - 1);
            for (Start = Close + 1; Start < End && (*Start == L'\r' || *Start == L'\n'); Start++)
                continue;
        }
    }
    HardErrorAppend(Text, TextSize, Start, End - Start);
    RtlFreeUnicodeString(&Wide);
}

/* Fills in the printf-like inserts of a system message, each from the next parameter */
static
VOID
HardErrorFormat(
    _Inout_ PUSER_HARD_ERROR Error,
    _In_ PCWSTR Format,
    _In_reads_(Count) PCWSTR const *Strings,
    _In_reads_(Count) const ULONG_PTR *Values,
    _In_ ULONG Count)
{
    WCHAR Number[2 * sizeof(ULONG_PTR) + 32];
    PCWSTR Start;
    WCHAR Kind;
    ULONG Parameter = 0;

    while (*Format != UNICODE_NULL)
    {
        for (Start = Format; *Format != UNICODE_NULL && *Format != L'%'; Format++)
            continue;
        HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), Start, Format - Start);
        if (*Format == UNICODE_NULL)
            break;
        Start = Format++;
        if (*Format == L'%')
        {
            HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), Format, 1);
            Format++;
            continue;
        }
        while (*Format != UNICODE_NULL && (wcschr(L"#-+ .", *Format) != NULL || iswdigit(*Format) || wcschr(L"hlIw", *Format) != NULL))
            Format++;
        Kind = *Format;
        if (Kind == UNICODE_NULL)
            break;
        Format++;
        if (Parameter >= Count)
        {
            HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), Start, Format - Start);
            continue;
        }
        if (Strings[Parameter] != NULL)
        {
            HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), Strings[Parameter], wcslen(Strings[Parameter]));
        }
        else
        {
            if (Kind == L'd' || Kind == L'i')
                wsprintfW(Number, L"%ld", (LONG)Values[Parameter]);
            else if (Kind == L'u')
                wsprintfW(Number, L"%lu", (ULONG)Values[Parameter]);
            else if (Values[Parameter] > MAXULONG)
                wsprintfW(Number, L"%08lx%08lx", (ULONG)((ULONGLONG)Values[Parameter] >> 32), (ULONG)Values[Parameter]);
            else
                wsprintfW(Number, L"%08lx", (ULONG)Values[Parameter]);
            HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), Number, wcslen(Number));
        }
        Parameter++;
    }
}

/* STATUS_UNHANDLED_EXCEPTION: the code, the address of the instruction, then the information of the exception */
static
VOID
HardErrorException(
    _Inout_ PUSER_HARD_ERROR Error)
{
    WCHAR Format[512];
    WCHAR Name[256];
    WCHAR Ignored[64];
    PCWSTR Strings[3] = { NULL };
    ULONG_PTR Values[3] = { 0 };
    NTSTATUS Code = (NTSTATUS)Error->Values[0];
    UINT Access;

    ASSERT(Error->Count >= 2);

    HardErrorMessage(STATUS_UNHANDLED_EXCEPTION, Error->Caption, ARRAYSIZE(Error->Caption), Format, ARRAYSIZE(Format));
    if ((Code == STATUS_ACCESS_VIOLATION || Code == STATUS_IN_PAGE_ERROR) && Error->Count >= 4)
    {
        HardErrorMessage(Code, Ignored, ARRAYSIZE(Ignored), Format, ARRAYSIZE(Format));
        Values[0] = Error->Values[1];
        Values[1] = Error->Values[3];
        if (Code == STATUS_IN_PAGE_ERROR)
        {
            Values[2] = (ULONG_PTR)Code;
        }
        else
        {
            Access = Error->Values[2] == 0 ? IDS_ERROR_READ : Error->Values[2] == 1 ? IDS_ERROR_WRITTEN : IDS_ERROR_EXECUTED;
            Name[0] = UNICODE_NULL;
            LoadStringW(UserServerInstance, Access, Name, ARRAYSIZE(Name));
            Strings[2] = Name;
        }
    }
    else
    {
        HardErrorMessage(Code, Ignored, ARRAYSIZE(Ignored), Name, ARRAYSIZE(Name));
        Name[wcscspn(Name, L"\r\n")] = UNICODE_NULL;
        if (Name[0] == UNICODE_NULL)
            LoadStringW(UserServerInstance, IDS_ERROR_UNKNOWN_EXCEPTION, Name, ARRAYSIZE(Name));
        Strings[0] = Name;
        Values[1] = (ULONG_PTR)(ULONG)Code;
        Values[2] = Error->Values[1];
    }
    HardErrorFormat(Error, Format, Strings, Values, ARRAYSIZE(Values));
    HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), L"\n\n", 2);
    if (LoadStringW(UserServerInstance, IDS_ERROR_TERMINATE, Name, ARRAYSIZE(Name)) != 0)
        HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), Name, wcslen(Name));
    if (Error->Options == OptionOkCancel && LoadStringW(UserServerInstance, IDS_ERROR_DEBUG, Name, ARRAYSIZE(Name)) != 0)
    {
        HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), L"\n", 1);
        HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), Name, wcslen(Name));
    }
}

static
UINT
HardErrorButtons(
    _In_ ULONG Options)
{
    switch (Options)
    {
        case OptionAbortRetryIgnore:
            return MB_ABORTRETRYIGNORE;
        case OptionOkCancel:
            return MB_OKCANCEL;
        case OptionRetryCancel:
            return MB_RETRYCANCEL;
        case OptionYesNo:
            return MB_YESNO;
        case OptionYesNoCancel:
            return MB_YESNOCANCEL;
        case OptionCancelTryContinue:
            return MB_CANCELTRYCONTINUE;
        default:
            return MB_OK;
    }
}

static
ULONG
HardErrorResponse(
    _In_ INT Button)
{
    switch (Button)
    {
        case IDOK:
        case HARDERROR_ID_TIMEOUT:
            return ResponseOk;
        case IDCANCEL:
            return ResponseCancel;
        case IDABORT:
            return ResponseAbort;
        case IDRETRY:
            return ResponseRetry;
        case IDIGNORE:
            return ResponseIgnore;
        case IDYES:
            return ResponseYes;
        case IDNO:
            return ResponseNo;
        case IDTRYAGAIN:
            return ResponseTryAgain;
        case IDCONTINUE:
            return ResponseContinue;
        default:
            return ResponseNotHandled;
    }
}

static
VOID
HardErrorCompose(
    _Inout_ PUSER_HARD_ERROR Error)
{
    WCHAR Caption[128];
    WCHAR Format[HARDERROR_TEXT / 2];

    Error->Timeout = HARDERROR_NO_TIMEOUT;
    if (Error->Status == STATUS_SERVICE_NOTIFICATION)
    {
        if (Error->Strings[0] != NULL)
            HardErrorAppend(Error->Text, ARRAYSIZE(Error->Text), Error->Strings[0], wcslen(Error->Strings[0]));
        if (Error->Strings[1] != NULL)
            HardErrorAppend(Error->Caption, ARRAYSIZE(Error->Caption), Error->Strings[1], wcslen(Error->Strings[1]));
        Error->Style = Error->Count > 2 ? (UINT)Error->Values[2] : MB_OK;
        if (Error->Count > 3)
            Error->Timeout = (DWORD)Error->Values[3];
        Error->Style &= ~(MB_SERVICE_NOTIFICATION | MB_DEFAULT_DESKTOP_ONLY);
        Error->Style |= MB_SETFOREGROUND;
        return;
    }

    Error->Style = HardErrorButtons(Error->Options) | MB_SETFOREGROUND | MB_SYSTEMMODAL;
    if (NT_ERROR(Error->Status))
        Error->Style |= MB_ICONERROR;
    else if (NT_WARNING(Error->Status))
        Error->Style |= MB_ICONWARNING;
    else
        Error->Style |= MB_ICONINFORMATION;
    if (Error->Status == STATUS_UNHANDLED_EXCEPTION && Error->Count >= 2)
    {
        HardErrorException(Error);
    }
    else
    {
        HardErrorMessage(Error->Status, Error->Caption, ARRAYSIZE(Error->Caption), Format, ARRAYSIZE(Format));
        if (Format[0] == UNICODE_NULL)
        {
            LoadStringW(UserServerInstance, IDS_ERROR_UNKNOWN, Caption, ARRAYSIZE(Caption));
            wsprintfW(Error->Text, Caption, Error->Status);
        }
        else
        {
            HardErrorFormat(Error, Format, (PCWSTR const *)Error->Strings, Error->Values, Error->Count);
        }
    }
    if (Error->Caption[0] == UNICODE_NULL)
        LoadStringW(UserServerInstance, IDS_ERROR_CAPTION, Error->Caption, ARRAYSIZE(Error->Caption));

    lstrcpynW(Caption, Error->Caption, ARRAYSIZE(Caption));
    Error->Caption[0] = UNICODE_NULL;
    HardErrorAppend(Error->Caption, ARRAYSIZE(Error->Caption), Error->Application, wcslen(Error->Application));
    HardErrorAppend(Error->Caption, ARRAYSIZE(Error->Caption), L" - ", 3);
    HardErrorAppend(Error->Caption, ARRAYSIZE(Error->Caption), Caption, wcslen(Caption));
}

static
DWORD
WINAPI
HardErrorThread(
    _In_ PVOID Parameter)
{
    PUSER_HARD_ERROR Error = Parameter;
    HDESK Desktop;

    Desktop = OpenInputDesktop(0, FALSE, MAXIMUM_ALLOWED);
    if (Desktop != NULL && SetThreadDesktop(Desktop))
    {
        HardErrorCompose(Error);
        Error->Response = HardErrorResponse(MessageBoxTimeoutW(NULL, Error->Text, Error->Caption, Error->Style,
                                                               LANG_NEUTRAL, Error->Timeout));
    }
    if (!Error->Waits)
        HardErrorFree(Error);
    RtlExitUserThread(STATUS_SUCCESS);
    return 0;
}

/* ErrorMode of Control\Windows: 0 shows every box, 1 those of applications, 2 none */
static
ULONG
HardErrorReadMode(VOID)
{
    RTL_QUERY_REGISTRY_TABLE Table[2] = { 0 };
    ULONG Mode = 0;
    ULONG Default = 0;

    Table[0].Flags = RTL_QUERY_REGISTRY_DIRECT;
    Table[0].Name = L"ErrorMode";
    Table[0].EntryContext = &Mode;
    Table[0].DefaultType = REG_DWORD;
    Table[0].DefaultData = &Default;
    Table[0].DefaultLength = sizeof(Default);
    if (!NT_SUCCESS(RtlQueryRegistryValues(RTL_REGISTRY_CONTROL, L"Windows", Table, NULL, NULL)))
        return 0;
    return Mode;
}

VOID
NTAPI
UserServerHardError(
    _In_opt_ PCSR_THREAD Client,
    _Inout_ PHARDERROR_MSG Message)
{
    OBJECT_ATTRIBUTES Attributes = RTL_INIT_OBJECT_ATTRIBUTES((PUNICODE_STRING)NULL, 0);
    PUSER_HARD_ERROR Error;
    HANDLE Process = NULL;
    HANDLE Thread;
    NTSTATUS Status;
    ULONG Mode;
    ULONG Index;

    ASSERT(Message->NumberOfParameters <= MAXIMUM_HARDERROR_PARAMETERS);

    Message->Response = ResponseNotHandled;
    Status = Message->Status & ~HARDERROR_OVERRIDE_MODE;
    if (Status != STATUS_SERVICE_NOTIFICATION)
    {
        /* TODO: the "Application Popup" event that stands for a box that is not shown */
        Mode = HardErrorReadMode();
        if (Mode == 2 || (Mode == 1 && Client == NULL))
        {
            Message->Response = ResponseOk;
            return;
        }
    }

    Error = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Error));
    if (Error == NULL)
        return;
    Error->Status = Status;
    Error->Options = Message->ValidResponseOptions;
    Error->Count = min(Message->NumberOfParameters, MAXIMUM_HARDERROR_PARAMETERS);
    Error->Response = ResponseNotHandled;
    Error->Waits = Message->ValidResponseOptions != OptionOkNoWait;
    if (!NT_SUCCESS(NtOpenProcess(&Process, PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, &Attributes, &Message->h.ClientId)))
        Process = NULL;
    for (Index = 0; Index < Error->Count; Index++)
    {
        Error->Values[Index] = Message->Parameters[Index];
        if ((Message->UnicodeStringParameterMask & (1UL << Index)) && Process != NULL)
            Error->Strings[Index] = HardErrorReadString(Process, Message->Parameters[Index]);
    }
    if (Process != NULL)
    {
        HardErrorReadApplication(Process, Error);
        NtClose(Process);
    }

    Status = RtlCreateUserThread(NtCurrentProcess(), NULL, FALSE, 0, 0, 0, HardErrorThread, Error, &Thread, NULL);
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("winsrv: no thread for a hard error: 0x%08lx\n", Status);
        HardErrorFree(Error);
        return;
    }
    if (Message->ValidResponseOptions == OptionOkNoWait)
    {
        Message->Response = ResponseOk;
    }
    else
    {
        NtWaitForSingleObject(Thread, FALSE, NULL);
        Message->Response = Error->Response;
        HardErrorFree(Error);
    }
    NtClose(Thread);
}
