/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the layout and the limits of a process parameter block
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define DIRECTORY_SIZE (MAX_PATH * sizeof(WCHAR))

typedef NTSTATUS (NTAPI *PFN_CREATE_EX)(PRTL_USER_PROCESS_PARAMETERS *, PUNICODE_STRING, PUNICODE_STRING,
                                        PUNICODE_STRING, PUNICODE_STRING, PWSTR, PUNICODE_STRING, PUNICODE_STRING,
                                        PUNICODE_STRING, PUNICODE_STRING, ULONG);

enum { Image, Dll, Directory, Command, Title, Desktop, Shell, Runtime, StringCount };

static const ULONG Offsets[StringCount] =
{
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, ImagePathName),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, DllPath),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, CurrentDirectory.DosPath),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, CommandLine),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, WindowTitle),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, DesktopInfo),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, ShellInfo),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, RuntimeData)
};

static PFN_CREATE_EX CreateEx;
static WCHAR Environment[] = L"A=1\0BB=22\0";
static WCHAR Text[33000];

static
NTSTATUS
Create(
    PRTL_USER_PROCESS_PARAMETERS *Parameters,
    PUNICODE_STRING *Strings,
    ULONG Flags)
{
    NTSTATUS Status = 0x7777;

    *Parameters = (PVOID)0x55;
    StartSeh()
        Status = CreateEx(Parameters, Strings[Image], Strings[Dll], Strings[Directory], Strings[Command], Environment,
                          Strings[Title], Strings[Desktop], Strings[Shell], Strings[Runtime], Flags);
    EndSeh(STATUS_SUCCESS);

    if (!NT_SUCCESS(Status))
        ok(*Parameters == (PVOID)0x55, "the result was changed to %p\n", *Parameters);
    return Status;
}

static
PUNICODE_STRING
StringOf(
    PRTL_USER_PROCESS_PARAMETERS Parameters,
    ULONG Index)
{
    return (PUNICODE_STRING)((PUCHAR)Parameters + Offsets[Index]);
}

static
VOID
CheckString(
    PRTL_USER_PROCESS_PARAMETERS Parameters,
    ULONG Index,
    USHORT Length,
    USHORT MaximumLength,
    SIZE_T *Offset,
    SIZE_T Space)
{
    PUNICODE_STRING String = StringOf(Parameters, Index);

    ok(String->Length == Length, "string %lu has length 0x%x, expected 0x%x\n", Index, String->Length, Length);
    ok(String->MaximumLength == MaximumLength, "string %lu has room 0x%x, expected 0x%x\n",
       Index, String->MaximumLength, MaximumLength);
    ok((PUCHAR)String->Buffer == (PUCHAR)Parameters + *Offset, "string %lu is at 0x%Ix, expected 0x%Ix\n",
       Index, (size_t)((SIZE_T)((PUCHAR)String->Buffer - (PUCHAR)Parameters)), (size_t)(*Offset));
    *Offset += ALIGN_UP_BY(Space, sizeof(PVOID));
}

static
VOID
TestDefaults(VOID)
{
    PUNICODE_STRING Own = &NtCurrentPeb()->ProcessParameters->CurrentDirectory.DosPath;
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PUNICODE_STRING Strings[StringCount] = { 0 };
    SIZE_T Offset = sizeof(RTL_USER_PROCESS_PARAMETERS);
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, L"\\??\\C:\\x.exe");
    Strings[Image] = &Name;
    ok_ntstatus(Create(&Parameters, Strings, RTL_USER_PROCESS_PARAMETERS_NORMALIZED), STATUS_SUCCESS);
    if (Parameters == (PVOID)0x55) return;

    CheckString(Parameters, Directory, Own->Length, DIRECTORY_SIZE, &Offset, DIRECTORY_SIZE);
    ok(Parameters->DllPath.Buffer == NULL, "the search path is at %p\n", Parameters->DllPath.Buffer);
    ok_int(Parameters->DllPath.Length, 0);
    ok_int(Parameters->DllPath.MaximumLength, 0);
    CheckString(Parameters, Image, Name.Length, Name.Length + 2, &Offset, Name.Length + 2);
    CheckString(Parameters, Command, Name.Length, Name.Length + 2, &Offset, Name.Length + 2);
    CheckString(Parameters, Title, 0, 2, &Offset, 2);
    CheckString(Parameters, Desktop, 0, 2, &Offset, 2);
    CheckString(Parameters, Shell, 0, 2, &Offset, 2);
    ok(Parameters->RuntimeData.Buffer == NULL, "the runtime data is at %p\n", Parameters->RuntimeData.Buffer);
    ok_int(Parameters->RuntimeData.MaximumLength, 0);

    ok_long(Parameters->Flags, RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    ok_long(Parameters->Length, (ULONG)Offset);
    ok_long(Parameters->MaximumLength, (ULONG)Offset);
    ok_ptr(Parameters->Environment, (PUCHAR)Parameters + Offset);
    ok_size_t(Parameters->EnvironmentSize, ALIGN_UP_BY(sizeof(Environment), sizeof(PVOID)));
    ok(RtlEqualMemory(Parameters->Environment, Environment, sizeof(Environment)), "the environment differs\n");
    ok_ptr(Parameters->ConsoleHandle, NULL);
    ok_long(Parameters->ConsoleFlags, 0);
    ok_ptr(Parameters->CurrentDirectory.Handle, NULL);
    ok_ptr(Parameters->StandardOutput, NULL);

    ok_ntstatus(RtlDestroyProcessParameters(Parameters), STATUS_SUCCESS);
}

static
VOID
TestNormalization(VOID)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PUNICODE_STRING Strings[StringCount] = { 0 };
    UNICODE_STRING Name;
    PWSTR EnvironmentBlock;

    RtlInitUnicodeString(&Name, L"image");
    Strings[Image] = &Name;
    ok_ntstatus(Create(&Parameters, Strings, 0), STATUS_SUCCESS);
    if (Parameters == (PVOID)0x55) return;

    EnvironmentBlock = Parameters->Environment;
    ok_long(Parameters->Flags, 0);
    ok_ptr(Parameters->CurrentDirectory.DosPath.Buffer, (PVOID)sizeof(RTL_USER_PROCESS_PARAMETERS));
    ok_ptr(Parameters->ImagePathName.Buffer, (PVOID)(sizeof(RTL_USER_PROCESS_PARAMETERS) + DIRECTORY_SIZE));

    Parameters->RedirectionDllName.Buffer = (PWSTR)0x40;
    ok_ptr(RtlNormalizeProcessParams(Parameters), Parameters);
    ok_long(Parameters->Flags, RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    ok(!memcmp(Parameters->ImagePathName.Buffer, L"image", sizeof(L"image")), "the image name differs\n");
    ok_ptr(Parameters->RedirectionDllName.Buffer, (PUCHAR)Parameters + 0x40);
    ok_ptr(Parameters->DllPath.Buffer, NULL);
    ok_ptr(Parameters->Environment, EnvironmentBlock);
    ok_ptr(RtlNormalizeProcessParams(Parameters), Parameters);
    ok_ptr(Parameters->RedirectionDllName.Buffer, (PUCHAR)Parameters + 0x40);

    ok_ptr(RtlDeNormalizeProcessParams(Parameters), Parameters);
    ok_long(Parameters->Flags, 0);
    ok_ptr(Parameters->RedirectionDllName.Buffer, (PVOID)0x40);
    ok_ptr(RtlDeNormalizeProcessParams(Parameters), Parameters);
    ok_ptr(Parameters->RedirectionDllName.Buffer, (PVOID)0x40);

    ok_ptr(RtlNormalizeProcessParams(NULL), NULL);
    ok_ptr(RtlDeNormalizeProcessParams(NULL), NULL);
    ok_ntstatus(RtlDestroyProcessParameters(Parameters), STATUS_SUCCESS);
    ok_ntstatus(RtlDestroyProcessParameters(NULL), STATUS_SUCCESS);
}

static
VOID
TestRoom(VOID)
{
    static const struct
    {
        USHORT Length, MaximumLength, CommandRoom;
    } Rooms[] =
    {
        { 4, 4, 4 }, { 4, 5, 6 }, { 4, 6, 6 }, { 4, 0x100, 6 }, { 0, 0, 0 }, { 0, 2, 2 }, { 5, 5, 5 }, { 5, 7, 7 },
        { 8, 8, 8 }, { 0xFFFC, 0xFFFE, 0xFFFE }, { 0xFFFE, 0xFFFE, 0xFFFE }
    };
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PUNICODE_STRING Strings[StringCount];
    UNICODE_STRING String;
    SIZE_T Offset, Slack;
    ULONG Index;

    for (Index = 0; Index < _countof(Rooms); Index++)
    {
        USHORT Length = Rooms[Index].Length, Room = Rooms[Index].MaximumLength;

        String.Length = Length;
        String.MaximumLength = Room;
        String.Buffer = Text;
        for (Offset = 0; Offset < StringCount; Offset++)
            Strings[Offset] = &String;
        Strings[Directory] = NULL;

        ok_ntstatus(Create(&Parameters, Strings, RTL_USER_PROCESS_PARAMETERS_NORMALIZED), STATUS_SUCCESS);
        if (Parameters == (PVOID)0x55) continue;

        Offset = sizeof(RTL_USER_PROCESS_PARAMETERS) + DIRECTORY_SIZE;
        CheckString(Parameters, Dll, Length, Room, &Offset, Room);
        CheckString(Parameters, Image, Length, Length + 2, &Offset, (SIZE_T)Length + 2);
        CheckString(Parameters, Command, Length, Rooms[Index].CommandRoom, &Offset, Rooms[Index].CommandRoom);
        CheckString(Parameters, Title, Length, Room, &Offset, Room);
        CheckString(Parameters, Desktop, Length, Room, &Offset, Room);
        CheckString(Parameters, Shell, Length, Room, &Offset, Room);
        if (Length != 0)
            CheckString(Parameters, Runtime, Length, Room, &Offset, Room);
        else
            ok(Parameters->RuntimeData.Buffer == NULL && Parameters->RuntimeData.MaximumLength == 0,
               "empty runtime data is kept\n");

        Slack = ALIGN_UP_BY((SIZE_T)Length + 2, sizeof(PVOID)) -
                ALIGN_UP_BY((SIZE_T)Rooms[Index].CommandRoom, sizeof(PVOID));
        ok_long(Parameters->Length, (ULONG)(Offset + Slack));
        ok(!memcmp(Parameters->CommandLine.Buffer, Text, Length), "the command line of 0x%x differs\n", Length);
        ok(!memcmp(Parameters->ShellInfo.Buffer, Text, Length), "the shell information of 0x%x differs\n", Length);
        ok_ntstatus(RtlDestroyProcessParameters(Parameters), STATUS_SUCCESS);
    }
}

static
VOID
TestDirectory(VOID)
{
    static const struct
    {
        PCWSTR Given, Expected;
    } Names[] =
    {
        { L"C:\\", L"C:\\" }, { L"C:\\Windows", L"C:\\Windows\\" }, { L"/", L"/\\" }, { L"a", L"a\\" },
        { L"C:\\a\\\\", L"C:\\a\\\\" }
    };
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PUNICODE_STRING Strings[StringCount] = { 0 };
    UNICODE_STRING Name, Path;
    WCHAR Long[MAX_PATH + 1];
    ULONG Index;

    RtlInitUnicodeString(&Name, L"image");
    Strings[Image] = &Name;
    Strings[Directory] = &Path;

    for (Index = 0; Index < _countof(Names); Index++)
    {
        RtlInitUnicodeString(&Path, Names[Index].Given);
        Path.MaximumLength = Path.Length;
        ok_ntstatus(Create(&Parameters, Strings, RTL_USER_PROCESS_PARAMETERS_NORMALIZED), STATUS_SUCCESS);
        if (Parameters == (PVOID)0x55) continue;

        ok_wstr(Parameters->CurrentDirectory.DosPath.Buffer, Names[Index].Expected);
        ok_int(Parameters->CurrentDirectory.DosPath.Length, (int)(wcslen(Names[Index].Expected) * sizeof(WCHAR)));
        ok_int(Parameters->CurrentDirectory.DosPath.MaximumLength, DIRECTORY_SIZE);
        RtlDestroyProcessParameters(Parameters);
    }

    for (Index = 0; Index < _countof(Long); Index++)
        Long[Index] = L'd';
    Path.Buffer = Long;

    Path.Length = Path.MaximumLength = (MAX_PATH - 1) * sizeof(WCHAR);
    ok_ntstatus(Create(&Parameters, Strings, RTL_USER_PROCESS_PARAMETERS_NORMALIZED), STATUS_SUCCESS);
    if (Parameters != (PVOID)0x55)
    {
        ok_int(Parameters->CurrentDirectory.DosPath.Length, DIRECTORY_SIZE);
        ok_int(Parameters->CurrentDirectory.DosPath.Buffer[MAX_PATH - 1], L'\\');
        RtlDestroyProcessParameters(Parameters);
    }

    Path.Length = Path.MaximumLength = MAX_PATH * sizeof(WCHAR);
    ok_ntstatus(Create(&Parameters, Strings, 0), STATUS_INVALID_PARAMETER);
    Long[MAX_PATH - 1] = L'\\';
    ok_ntstatus(Create(&Parameters, Strings, 0), STATUS_SUCCESS);
    if (Parameters != (PVOID)0x55) RtlDestroyProcessParameters(Parameters);

    Path.Length = 0;
    ok_ntstatus(Create(&Parameters, Strings, 0), STATUS_INVALID_PARAMETER);
}

static
VOID
TestInvalid(VOID)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PUNICODE_STRING Strings[StringCount] = { 0 };
    UNICODE_STRING Name, Short = { 4, 2, Text };
    ULONG Index;

    ok_ntstatus(Create(&Parameters, Strings, 0), STATUS_INVALID_PARAMETER);

    RtlInitUnicodeString(&Name, L"image");
    for (Index = 0; Index < StringCount; Index++)
    {
        RtlZeroMemory(Strings, sizeof(Strings));
        Strings[Image] = &Name;
        Strings[Index] = &Short;
        ok_ntstatus(Create(&Parameters, Strings, 0), STATUS_INVALID_PARAMETER);
    }

    RtlZeroMemory(Strings, sizeof(Strings));
    Strings[Image] = &Name;
    for (Index = 1; Index < 32; Index++)
        ok_ntstatus(Create(&Parameters, Strings, 1u << Index), STATUS_INVALID_PARAMETER);
}

START_TEST(RtlProcessParameters)
{
    WCHAR Root[MAX_PATH];
    ULONG Index;

    CreateEx = (PFN_CREATE_EX)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlCreateProcessParametersEx");
    if (CreateEx == NULL)
    {
        skip("RtlCreateProcessParametersEx is not available\n");
        return;
    }

    for (Index = 0; Index < _countof(Text); Index++)
        Text[Index] = (WCHAR)(0x4141 + (Index % 26) * 0x101);

    GetWindowsDirectoryW(Root, _countof(Root));
    SetCurrentDirectoryW(Root);

    TestDefaults();
    TestNormalization();
    TestRoom();
    TestDirectory();
    TestInvalid();
}
