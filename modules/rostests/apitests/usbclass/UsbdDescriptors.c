/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Walk USB descriptors that are cut off or have no length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>

#define NOT_FOUND (-1)

/* These routines of usbd.sys only compute, so the driver is mapped into the test and called from here */
typedef PVOID (NTAPI *PPARSE_DESCRIPTORS)(PVOID, ULONG, PVOID, LONG);
typedef PVOID (NTAPI *PPARSE_CONFIGURATION)(PVOID, PVOID, LONG, LONG, LONG, LONG, LONG);
typedef ULONG (NTAPI *PGET_INTERFACE_LENGTH)(PVOID, PUCHAR);

static PPARSE_DESCRIPTORS ParseDescriptors;
static PPARSE_CONFIGURATION ParseConfiguration;
static PGET_INTERFACE_LENGTH GetInterfaceLength;

typedef enum { Descriptors, Configuration, InterfaceLength } ROUTINE;

static struct
{
    ROUTINE Routine;
    const UCHAR *Bytes;
    ULONG Length;
    LONG Wanted[5];
    LONG Result;
    DWORD Exception;
} Call;

static PUCHAR BufferEnd;

static LONG CALLBACK
OnException(PEXCEPTION_POINTERS Pointers)
{
    Call.Exception = Pointers->ExceptionRecord->ExceptionCode;
    ExitThread(0);
    return EXCEPTION_CONTINUE_SEARCH;
}

static DWORD CALLBACK
Caller(PVOID Parameter)
{
    PUCHAR Buffer = BufferEnd - Call.Length, Found = NULL;

    CopyMemory(Buffer, Call.Bytes, Call.Length);
    switch (Call.Routine)
    {
        case Descriptors:
            Found = ParseDescriptors(Buffer, Call.Length, Buffer, Call.Wanted[0]);
            break;
        case Configuration:
            Found = ParseConfiguration(Buffer, Buffer, Call.Wanted[0], Call.Wanted[1], Call.Wanted[2], Call.Wanted[3], Call.Wanted[4]);
            break;
        case InterfaceLength:
            Call.Result = (LONG)GetInterfaceLength(Buffer, BufferEnd);
            return 0;
    }
    Call.Result = Found ? (LONG)(Found - Buffer) : NOT_FOUND;
    return 0;
}

static void
Run(PCSTR Name, LONG Expected)
{
    PVOID Handler = AddVectoredExceptionHandler(1, OnException);
    HANDLE Thread;
    BOOL Ends;

    Call.Exception = 0;
    Call.Result = NOT_FOUND - 1;
    Thread = CreateThread(NULL, 0, Caller, NULL, 0, NULL);
    Ends = WaitForSingleObject(Thread, 3000) == WAIT_OBJECT_0;
    if (!Ends)
        TerminateThread(Thread, 0);
    CloseHandle(Thread);
    RemoveVectoredExceptionHandler(Handler);

    ok(Ends, "%s: does not end\n", Name);
    ok(!Call.Exception, "%s: exception %08lx\n", Name, Call.Exception);
    if (Ends && !Call.Exception)
        ok(Call.Result == Expected, "%s: result %ld instead of %ld\n", Name, Call.Result, Expected);
}

static void
Find(PCSTR Name, ROUTINE Routine, const UCHAR *Bytes, ULONG Length, LONG Wanted, LONG Expected)
{
    ULONG i;

    Call.Routine = Routine;
    Call.Bytes = Bytes;
    Call.Length = Length;
    Call.Wanted[0] = Wanted;
    for (i = 1; i < _countof(Call.Wanted); i++)
        Call.Wanted[i] = -1;
    Run(Name, Expected);
}

#define CONFIGURATION(n) 9, 2, n, 0, 2, 1, 0, 0, 0
#define FIND(Name, Routine, Wanted, Expected, ...) \
    do { static const UCHAR Bytes[] = { __VA_ARGS__ }; Find(Name, Routine, Bytes, sizeof(Bytes), Wanted, Expected); } while (0)

static void
TestParseDescriptors(void)
{
    FIND("whole", Descriptors, 4, 9, CONFIGURATION(18), 9, 4, 0, 0, 0, 3, 0, 0, 0);
    FIND("missing", Descriptors, 5, NOT_FOUND, CONFIGURATION(18), 9, 4, 0, 0, 0, 3, 0, 0, 0);
    FIND("two bytes", Descriptors, 4, 9, CONFIGURATION(11), 9, 4);
    FIND("one byte", Descriptors, 4, NOT_FOUND, CONFIGURATION(10), 9);
    FIND("behind one without a length", Descriptors, 4, NOT_FOUND, CONFIGURATION(20), 0, 36, 9, 4, 0, 0, 0, 3, 0, 0, 0);
    FIND("without a length", Descriptors, 4, 9, CONFIGURATION(18), 0, 4, 0, 0, 0, 3, 0, 0, 0);
    FIND("longer than the rest", Descriptors, 5, NOT_FOUND, CONFIGURATION(18), 200, 4, 0, 0, 0, 3, 0, 0, 0);
}

static void
TestParseConfiguration(void)
{
    static const UCHAR Values[] = { 1, 2, 3, 4, 5 }, Needed[] = { 3, 4, 6, 7, 8 };
    UCHAR Bytes[18] = { CONFIGURATION(18), 9, 4, 1, 2, 0, 3, 4, 5, 0 };
    ULONG Length, Field, i;

    FIND("second interface", Configuration, 1, 18, CONFIGURATION(27), 9, 4, 0, 0, 0, 3, 0, 0, 0, 9, 4, 1, 0, 0, 3, 0, 0, 0);
    FIND("no such interface", Configuration, 2, NOT_FOUND, CONFIGURATION(27), 9, 4, 0, 0, 0, 3, 0, 0, 0, 9, 4, 1, 0, 0, 3, 0, 0, 0);
    FIND("interface behind one without a length", Configuration, 1, NOT_FOUND, CONFIGURATION(27), 0, 4, 0, 0, 0, 3, 0, 0, 0, 9, 4, 1, 0, 0, 3, 0, 0, 0);
    FIND("any interface without a length", Configuration, -1, 9, CONFIGURATION(18), 0, 4, 0, 0, 0, 3, 0, 0, 0);

    /* A member that is cut off does not match */
    for (Field = 0; Field < _countof(Values); Field++)
    {
        for (Length = 1; Length <= 9; Length++)
        {
            CHAR Name[64];

            sprintf(Name, "member %lu in %lu bytes", Field, Length);
            Bytes[2] = (UCHAR)(9 + Length);
            Call.Routine = Configuration;
            Call.Bytes = Bytes;
            Call.Length = 9 + Length;
            for (i = 0; i < _countof(Call.Wanted); i++)
                Call.Wanted[i] = i == Field ? Values[i] : -1;
            Run(Name, Length >= Needed[Field] ? 9 : NOT_FOUND);
        }
    }
}

static void
TestInterfaceLength(void)
{
    FIND("length of an interface", InterfaceLength, 0, 16, 9, 4, 0, 0, 1, 3, 0, 0, 0, 7, 5, 0x81, 3, 8, 0, 10, 9, 4, 1, 0, 0, 3, 0, 0, 0);
    FIND("length of the last interface", InterfaceLength, 0, 16, 9, 4, 0, 0, 1, 3, 0, 0, 0, 7, 5, 0x81, 3, 8, 0, 10);
    FIND("length with a descriptor without one", InterfaceLength, 0, 0, 9, 4, 0, 0, 1, 3, 0, 0, 0, 0, 5, 0x81, 3, 8, 0, 10);
    FIND("length with one byte left", InterfaceLength, 0, 0, 9, 4, 0, 0, 1, 3, 0, 0, 0, 7);
    FIND("length with a descriptor that is cut off", InterfaceLength, 0, 16, 9, 4, 0, 0, 1, 3, 0, 0, 0, 7, 5);
}

START_TEST(UsbdDescriptors)
{
    WCHAR Path[MAX_PATH];
    SYSTEM_INFO System;
    HMODULE Driver;
    PUCHAR Pages;
    DWORD Old;

    GetSystemDirectoryW(Path, _countof(Path));
    wcscat(Path, L"\\drivers\\usbd.sys");
    Driver = LoadLibraryExW(Path, NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!Driver)
    {
        skip("usbd.sys cannot be mapped: %lu\n", GetLastError());
        return;
    }
    ParseDescriptors = (PPARSE_DESCRIPTORS)GetProcAddress(Driver, "USBD_ParseDescriptors");
    ParseConfiguration = (PPARSE_CONFIGURATION)GetProcAddress(Driver, "USBD_ParseConfigurationDescriptorEx");
    GetInterfaceLength = (PGET_INTERFACE_LENGTH)GetProcAddress(Driver, "USBD_GetInterfaceLength");
    ok(ParseDescriptors && ParseConfiguration && GetInterfaceLength, "Missing exports\n");
    if (!ParseDescriptors || !ParseConfiguration || !GetInterfaceLength)
        return;

    /* The descriptors end where the memory ends */
    GetSystemInfo(&System);
    Pages = VirtualAlloc(NULL, 2 * System.dwPageSize, MEM_COMMIT, PAGE_READWRITE);
    VirtualProtect(Pages + System.dwPageSize, System.dwPageSize, PAGE_NOACCESS, &Old);
    BufferEnd = Pages + System.dwPageSize;

    TestParseDescriptors();
    TestParseConfiguration();
    TestInterfaceLength();

    VirtualFree(Pages, 0, MEM_RELEASE);
    FreeLibrary(Driver);
}
