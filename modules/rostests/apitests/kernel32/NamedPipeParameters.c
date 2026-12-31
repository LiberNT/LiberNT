/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creation modes, handle state and names of the pipe functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/obfuncs.h>

#define PIPE_NAME L"\\\\.\\pipe\\NamedPipeParameters"

static HANDLE
MakePipe(DWORD OpenMode, DWORD PipeMode, DWORD Instances)
{
    SetLastError(0xdeadbeef);
    return CreateNamedPipeW(PIPE_NAME, OpenMode, PipeMode, Instances, 100, 200, 1000, NULL);
}

static void
TestModeBits(void)
{
    const DWORD OpenValid = PIPE_ACCESS_DUPLEX | WRITE_DAC | WRITE_OWNER | ACCESS_SYSTEM_SECURITY |
                            FILE_FLAG_FIRST_PIPE_INSTANCE | FILE_FLAG_OVERLAPPED | FILE_FLAG_WRITE_THROUGH;
    const DWORD PipeValid = PIPE_NOWAIT | PIPE_TYPE_MESSAGE | PIPE_REJECT_REMOTE_CLIENTS;
    ULONG Bit;
    HANDLE Pipe;
    DWORD Error;

    for (Bit = 0; Bit < 32; Bit++)
    {
        if (1u << Bit != ACCESS_SYSTEM_SECURITY)
        {
            Pipe = MakePipe(PIPE_ACCESS_DUPLEX | (1u << Bit), 0, 1);
            Error = GetLastError();
            if (OpenValid & (1u << Bit))
            {
                ok(Pipe != INVALID_HANDLE_VALUE, "open mode %lx: error %lu\n", 1ul << Bit, Error);
                ok(Error == ERROR_SUCCESS, "open mode %lx: error %lu\n", 1ul << Bit, Error);
            }
            else
            {
                ok(Pipe == INVALID_HANDLE_VALUE, "open mode %lx was accepted\n", 1ul << Bit);
                ok(Error == ERROR_INVALID_PARAMETER, "open mode %lx: error %lu\n", 1ul << Bit, Error);
            }
            if (Pipe != INVALID_HANDLE_VALUE)
                CloseHandle(Pipe);
        }

        Pipe = MakePipe(PIPE_ACCESS_DUPLEX, 1u << Bit, 1);
        Error = GetLastError();
        if (PipeValid & (1u << Bit))
        {
            ok(Pipe != INVALID_HANDLE_VALUE, "pipe mode %lx: error %lu\n", 1ul << Bit, Error);
            ok(Error == ERROR_SUCCESS, "pipe mode %lx: error %lu\n", 1ul << Bit, Error);
        }
        else
        {
            ok(Pipe == INVALID_HANDLE_VALUE, "pipe mode %lx was accepted\n", 1ul << Bit);
            ok(Error == ERROR_INVALID_PARAMETER, "pipe mode %lx: error %lu\n", 1ul << Bit, Error);
        }
        if (Pipe != INVALID_HANDLE_VALUE)
            CloseHandle(Pipe);
    }

    Pipe = MakePipe(0, 0, 1);
    ok(Pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_INVALID_PARAMETER, "no access: %p, error %lu\n", Pipe, GetLastError());
    Pipe = MakePipe(PIPE_ACCESS_DUPLEX, 0, 0);
    ok(Pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_INVALID_PARAMETER, "no instance: %p, error %lu\n", Pipe, GetLastError());
    Pipe = MakePipe(PIPE_ACCESS_DUPLEX, 0, 256);
    ok(Pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_INVALID_PARAMETER, "256 instances: %p, error %lu\n", Pipe, GetLastError());
}

static void
TestSecondInstance(void)
{
    HANDLE First = MakePipe(PIPE_ACCESS_DUPLEX, 0, 2), Second;

    ok(First != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(GetLastError() == ERROR_SUCCESS, "error %lu\n", GetLastError());
    Second = MakePipe(PIPE_ACCESS_DUPLEX, 0, 2);
    ok(Second != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(GetLastError() == ERROR_ALREADY_EXISTS, "error %lu\n", GetLastError());
    if (Second != INVALID_HANDLE_VALUE)
        CloseHandle(Second);
    Second = MakePipe(PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE, 0, 2);
    ok(Second == INVALID_HANDLE_VALUE, "a second first instance was created\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "error %lu\n", GetLastError());
    CloseHandle(First);
}

static void
TestHandleState(void)
{
    HANDLE Server = MakePipe(PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 1), Client;
    DWORD Mode, State, Instances, Count, Timeout, Done, Size;
    WCHAR User[257], Self[257];
    CHAR Data[8];

    ok(Server != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    Client = CreateFileW(PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Client != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());

    for (Mode = 0; Mode < 8; Mode++)
    {
        SetLastError(0xdeadbeef);
        if (Mode & ~(PIPE_NOWAIT | PIPE_READMODE_MESSAGE))
        {
            ok(!SetNamedPipeHandleState(Client, &Mode, NULL, NULL), "mode %lx was accepted\n", Mode);
            ok(GetLastError() == ERROR_INVALID_PARAMETER, "mode %lx: error %lu\n", Mode, GetLastError());
        }
        else
        {
            ok(SetNamedPipeHandleState(Client, &Mode, NULL, NULL), "mode %lx: error %lu\n", Mode, GetLastError());
            ok(GetNamedPipeHandleStateW(Client, &State, &Instances, NULL, NULL, NULL, 0), "error %lu\n", GetLastError());
            ok(State == Mode, "state %lx, expected %lx\n", State, Mode);
            ok(Instances == 1, "%lu instances\n", Instances);
        }
    }

    Count = 5;
    SetLastError(0xdeadbeef);
    ok(!SetNamedPipeHandleState(Client, NULL, &Count, NULL), "a collection count was accepted on a local pipe\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    Count = Timeout = 99;
    SetLastError(0xdeadbeef);
    ok(!GetNamedPipeHandleStateW(Client, NULL, NULL, &Count, &Timeout, NULL, 0), "collection data on a local pipe\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    ok(Count == 99 && Timeout == 99, "count %lu, timeout %lu\n", Count, Timeout);

    SetLastError(0xdeadbeef);
    ok(!GetNamedPipeHandleStateW(Server, NULL, NULL, NULL, NULL, User, RTL_NUMBER_OF(User)), "a client name before any read\n");
    ok(GetLastError() == ERROR_CANNOT_IMPERSONATE, "error %lu\n", GetLastError());
    ok(WriteFile(Client, "ping", 4, &Done, NULL) && Done == 4, "error %lu\n", GetLastError());
    ok(ReadFile(Server, Data, sizeof(Data), &Done, NULL) && Done == 4, "error %lu\n", GetLastError());
    User[0] = UNICODE_NULL;
    ok(GetNamedPipeHandleStateW(Server, NULL, NULL, NULL, NULL, User, RTL_NUMBER_OF(User)), "error %lu\n", GetLastError());
    Size = RTL_NUMBER_OF(Self);
    ok(GetUserNameW(Self, &Size), "error %lu\n", GetLastError());
    ok(!wcscmp(User, Self), "client %S, expected %S\n", User, Self);

    CloseHandle(Client);
    CloseHandle(Server);
}

static void
TestWaitNames(void)
{
    static const struct
    {
        PCWSTR Name;
        DWORD Error;
    } Tests[] =
    {
        { L"\\\\.\\pipe\\NamedPipeParameters", ERROR_SUCCESS },
        { L"//./pipe/namedpipeparameters", ERROR_SUCCESS },
        { L"\\\\.\\pipe\\NamedPipeParametersNone", ERROR_FILE_NOT_FOUND },
        { L"\\\\.\\pipe\\a\\..\\NamedPipeParameters", ERROR_FILE_NOT_FOUND },
        { L"\\\\.\\pipe\\", ERROR_INVALID_PARAMETER },
        { L"NamedPipeParameters", ERROR_BAD_PATHNAME },
        { L"\\\\.\\mailslot\\x", ERROR_BAD_PATHNAME },
        { L"\\\\?\\pipe\\NamedPipeParameters", ERROR_BAD_PATHNAME },
        { L"\\??\\pipe\\NamedPipeParameters", ERROR_BAD_PATHNAME }
    };
    HANDLE Server = MakePipe(PIPE_ACCESS_DUPLEX, 0, 1);
    ULONG Index;
    BOOL Result;

    ok(Server != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        SetLastError(0xdeadbeef);
        Result = WaitNamedPipeW(Tests[Index].Name, NMPWAIT_USE_DEFAULT_WAIT);
        ok(Result == (Tests[Index].Error == ERROR_SUCCESS), "%S: result %d\n", Tests[Index].Name, Result);
        if (!Result)
            ok(GetLastError() == Tests[Index].Error, "%S: error %lu\n", Tests[Index].Name, GetLastError());
    }
    CloseHandle(Server);
}

static void
TestNameLength(void)
{
    WCHAR Name[400];
    CHAR NameA[400];
    ULONG Length, Index;
    HANDLE Pipe;

    for (Length = 255; Length <= 262; Length++)
    {
        wcscpy(Name, L"\\\\.\\pipe\\");
        for (Index = 9; Index < Length; Index++)
            Name[Index] = L'p';
        Name[Length] = UNICODE_NULL;
        for (Index = 0; Index <= Length; Index++)
            NameA[Index] = (CHAR)Name[Index];
        SetLastError(0xdeadbeef);
        Pipe = CreateNamedPipeW(Name, PIPE_ACCESS_DUPLEX, 0, 1, 0, 0, 0, NULL);
        trace("length %lu: %s, error %lu\n", Length, Pipe == INVALID_HANDLE_VALUE ? "failed" : "created", GetLastError());
        if (Length <= 256)
            ok(Pipe != INVALID_HANDLE_VALUE, "length %lu: error %lu\n", Length, GetLastError());
        else if (Length >= 260)
            ok(Pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PATH_NOT_FOUND, "length %lu: %p, error %lu\n", Length, Pipe, GetLastError());
        if (Pipe != INVALID_HANDLE_VALUE)
            CloseHandle(Pipe);
        SetLastError(0xdeadbeef);
        Pipe = CreateNamedPipeA(NameA, PIPE_ACCESS_DUPLEX, 0, 1, 0, 0, 0, NULL);
        if (Length <= 256)
            ok(Pipe != INVALID_HANDLE_VALUE, "length %lu: error %lu\n", Length, GetLastError());
        else if (Length >= 260)
            ok(Pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PATH_NOT_FOUND, "ANSI length %lu: %p, error %lu\n", Length, Pipe, GetLastError());
        if (Pipe != INVALID_HANDLE_VALUE)
            CloseHandle(Pipe);
    }
}

static void
CheckNoName(HANDLE Pipe)
{
    union
    {
        FILE_NAME_INFO File;
        OBJECT_NAME_INFORMATION Object;
        BYTE Space[512];
    } Name;
    NTSTATUS Status;
    ULONG Length;

    FillMemory(&Name, sizeof(Name), 0x55);
    ok(GetFileInformationByHandleEx(Pipe, FileNameInfo, &Name, sizeof(Name)), "error %lu\n", GetLastError());
    ok(Name.File.FileNameLength == 0, "name length %lu\n", Name.File.FileNameLength);
    Status = NtQueryObject(Pipe, ObjectNameInformation, &Name, sizeof(Name), &Length);
    ok(Status == STATUS_OBJECT_PATH_INVALID, "status %lx\n", Status);
}

static void
TestAnonymousPipe(void)
{
    SECURITY_DESCRIPTOR Descriptor;
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), &Descriptor, TRUE };
    HANDLE Read = (HANDLE)5, Write = (HANDLE)6;
    WIN32_FIND_DATAW Find;
    WCHAR Prefix[64];
    HANDLE Search;
    DWORD Flags;
    BOOL Named = FALSE;

    FillMemory(&Descriptor, sizeof(Descriptor), 0x55);
    SetLastError(0xdeadbeef);
    ok(!CreatePipe(&Read, &Write, &Attributes, 0), "an invalid security descriptor was accepted\n");
    ok(GetLastError() == ERROR_UNKNOWN_REVISION, "error %lu\n", GetLastError());
    ok(Read == (HANDLE)5 && Write == (HANDLE)6, "handles %p %p\n", Read, Write);

    ok(CreatePipe(&Read, &Write, NULL, 0), "error %lu\n", GetLastError());
    ok(GetNamedPipeInfo(Read, &Flags, NULL, NULL, NULL) && Flags == PIPE_SERVER_END, "flags %lx, error %lu\n", Flags, GetLastError());
    ok(GetNamedPipeInfo(Write, &Flags, NULL, NULL, NULL) && Flags == PIPE_CLIENT_END, "flags %lx, error %lu\n", Flags, GetLastError());
    CheckNoName(Read);
    CheckNoName(Write);

    StringCchPrintfW(Prefix, RTL_NUMBER_OF(Prefix), L"%016I64X.", (ULONGLONG)GetCurrentProcessId());
    Search = FindFirstFileW(L"\\\\.\\pipe\\*", &Find);
    ok(Search != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Search != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (wcsstr(Find.cFileName, Prefix))
                Named = TRUE;
        } while (FindNextFileW(Search, &Find));
        FindClose(Search);
    }
    ok(!Named, "the anonymous pipe is listed by name\n");
    CloseHandle(Read);
    CloseHandle(Write);
}

static void
TestForeignNames(void)
{
    static const struct
    {
        PCWSTR Name;
        DWORD Error;
    } Tests[] =
    {
        { L"foo", ERROR_INVALID_NAME },
        { L"nodir\\foo", ERROR_INVALID_NAME },
        { L"NUL", ERROR_INVALID_NAME },
        { L"\\\\.\\mailslot\\x", ERROR_INVALID_NAME },
        { L"\\\\.\\pipe", ERROR_INVALID_NAME },
        { L"\\\\.\\pipe\\", ERROR_INVALID_NAME },
        { L"\\\\.\\foo\\bar", ERROR_PATH_NOT_FOUND },
        { L"", ERROR_PATH_NOT_FOUND },
        { NULL, ERROR_PATH_NOT_FOUND }
    };
    HANDLE Pipe;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        SetLastError(0xdeadbeef);
        Pipe = CreateNamedPipeW(Tests[Index].Name, PIPE_ACCESS_DUPLEX, 0, 1, 0, 0, 0, NULL);
        ok(Pipe == INVALID_HANDLE_VALUE, "%S was created\n", Tests[Index].Name);
        ok(GetLastError() == Tests[Index].Error, "%S: error %lu\n", Tests[Index].Name, GetLastError());
        if (Pipe != INVALID_HANDLE_VALUE)
            CloseHandle(Pipe);
    }
}

START_TEST(NamedPipeParameters)
{
    TestForeignNames();
    TestModeBits();
    TestSecondInstance();
    TestHandleState();
    TestWaitNames();
    TestNameLength();
    TestAnonymousPipe();
}
